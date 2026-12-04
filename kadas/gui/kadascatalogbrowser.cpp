/***************************************************************************
    kadascatalogbrowser.cpp
    -----------------------
    copyright            : (C) 2019 by Sandro Mani
    email                : smani at sourcepole dot ch
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include <memory>

#include <QHBoxLayout>
#include <QIcon>
#include <QItemSelectionModel>
#include <QSortFilterProxyModel>
#include <QStandardItem>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QVBoxLayout>

#include <qgis/qgsfilterlineedit.h>
#include <qgis/qgsrasterlayer.h>
#include <qgis/qgssettingsentryimpl.h>

#include "kadas/core/kadaslogger.h"
#include "kadas/gui/kadascatalogbrowser.h"
#include "kadas/gui/kadascatalogprovider.h"


static const QgsSettingsEntryBool sSettingAutoPreview(
  QStringLiteral( "catalog-auto-preview" ), KadasSettingsTree::sTreeKadas, false, QStringLiteral( "Whether selecting a catalog entry previews it on the map." )
);

//! Delay between the selection settling and the preview request, in milliseconds.
static const int sPreviewDelay = 350;


class KadasCatalogBrowser::CatalogItem : public QStandardItem
{
  public:
    CatalogItem()
      : QStandardItem()
    {}
    CatalogItem( const QString &text )
      : QStandardItem( text )
    {}
    CatalogItem( const QIcon &icon, const QString &text )
      : QStandardItem( icon, text )
    {}
    explicit CatalogItem( int rows, int columns = 1 )
      : QStandardItem( rows, columns )
    {}

    bool operator<( const QStandardItem &other ) const
    {
      int i1 = data( s_sortIndexRole ).toInt();
      int i2 = other.data( s_sortIndexRole ).toInt();
      return i1 >= 0 && i2 >= 0 ? i1 < i2 : QStandardItem::operator<( other );
    }

    static const int s_uriRole;
    static const int s_metadataUrlRole;
    static const int s_sublayersRole;
    static const int s_sortIndexRole;
};


const int KadasCatalogBrowser::CatalogItem::s_uriRole = Qt::UserRole + 1;
const int KadasCatalogBrowser::CatalogItem::s_metadataUrlRole = Qt::UserRole + 2;
const int KadasCatalogBrowser::CatalogItem::s_sublayersRole = Qt::UserRole + 3;
const int KadasCatalogBrowser::CatalogItem::s_sortIndexRole = Qt::UserRole + 4;


class KadasCatalogBrowser::CatalogModel : public QStandardItemModel
{
  public:
    CatalogModel( QObject *parent = 0 )
      : QStandardItemModel( parent )
    {}

    QStandardItem *addItem( QStandardItem *parent, const QString &value, int sortIndex, bool isLeaf, QMimeData *mimeData )
    {
      if ( !parent )
      {
        parent = invisibleRootItem();
      }
      // Create category group item if necessary
      if ( !isLeaf )
      {
        QStandardItem *groupItem = 0;
        for ( int i = 0, n = parent->rowCount(); i < n; ++i )
        {
          if ( parent->child( i )->text() == value )
          {
            groupItem = parent->child( i );
            break;
          }
        }
        if ( !groupItem )
        {
          groupItem = new CatalogItem( value );
          groupItem->setData( sortIndex, CatalogItem::s_sortIndexRole );
          groupItem->setDragEnabled( false );
          groupItem->setToolTip( value );
          parent->setChild( parent->rowCount(), groupItem );
        }
        return groupItem;
      }
      else
      {
        QStandardItem *item = new CatalogItem( value );
        parent->setChild( parent->rowCount(), item );
        item->setData( sortIndex, CatalogItem::s_sortIndexRole );
        item->setToolTip( value );
        item->setData( QgsMimeDataUtils::decodeUriList( mimeData ).front().data(), CatalogItem::s_uriRole );
        item->setData( mimeData->property( "metadataUrl" ), CatalogItem::s_metadataUrlRole );
        item->setData( mimeData->property( "sublayers" ), CatalogItem::s_sublayersRole );
        return item;
      }
    }

    QMimeData *mimeData( const QModelIndexList &indexes ) const override
    {
      QList<QModelIndex> indexStack;
      QModelIndex index = indexes.front();
      indexStack.prepend( index );
      while ( index.parent().isValid() )
      {
        index = index.parent();
        indexStack.prepend( index );
      }

      QStandardItem *item = itemFromIndex( indexStack.front() );
      if ( item )
      {
        for ( int i = 1, n = indexStack.size(); i < n; ++i )
        {
          item = item->child( indexStack[i].row() );
        }
        QgsMimeDataUtils::Uri uri( item->data( CatalogItem::s_uriRole ).toString() );

        QMimeData *data = QgsMimeDataUtils::encodeUriList( QgsMimeDataUtils::UriList() << uri );
        data->setProperty( "metadataUrl", item->data( CatalogItem::s_metadataUrlRole ) );
        data->setProperty( "sublayers", item->data( CatalogItem::s_sublayersRole ) );
        return data;
      }
      return 0;
    }

    QStringList mimeTypes() const override { return QStringList() << "text/uri-list" << "application/x-vnd.qgis.qgis.uri"; }
};

class KadasCatalogBrowser::TreeFilterProxyModel : public QSortFilterProxyModel
{
  public:
    TreeFilterProxyModel( QObject *parent = 0 )
      : QSortFilterProxyModel( parent )
    {}

    bool filterAcceptsRow( int source_row, const QModelIndex &source_parent ) const override
    {
      if ( QSortFilterProxyModel::filterAcceptsRow( source_row, source_parent ) )
      {
        return true;
      }
      QModelIndex parent = source_parent;
      while ( parent.isValid() )
      {
        if ( QSortFilterProxyModel::filterAcceptsRow( parent.row(), parent.parent() ) )
        {
          return true;
        }
        parent = parent.parent();
      }
      return acceptsAnyChildren( source_row, source_parent );
    }

  private:
    bool acceptsAnyChildren( int source_row, const QModelIndex &source_parent ) const
    {
      QModelIndex item = sourceModel()->index( source_row, 0, source_parent );
      if ( item.isValid() )
      {
        for ( int i = 0, n = item.model()->rowCount( item ); i < n; ++i )
        {
          if ( QSortFilterProxyModel::filterAcceptsRow( i, item ) || acceptsAnyChildren( i, item ) )
          {
            return true;
          }
        }
      }
      return false;
    }
};

KadasCatalogBrowser::KadasCatalogBrowser( QWidget *parent )
  : QWidget( parent )
{
  setLayout( new QVBoxLayout() );
  layout()->setContentsMargins( 0, 0, 0, 0 );
  layout()->setSpacing( 0 );

  mFilterLineEdit = new QgsFilterLineEdit( this );
  mFilterLineEdit->setPlaceholderText( tr( "Filter catalog..." ) );
  mFilterLineEdit->setObjectName( "mCatalogBrowserLineEdit" );
  mFilterLineEdit->setFixedHeight( 40 );
  mFilterLineEdit->setStyleSheet( "QLineEdit { border: 1px solid #b0b0b0; border-right: 0; border-top-left-radius: 4px; border-bottom-left-radius: 4px; padding-left: 4px; background: white; }" );
  connect( mFilterLineEdit, &QgsFilterLineEdit::textChanged, this, &KadasCatalogBrowser::filterChanged );

  mRefreshButton = new QToolButton( this );
  mRefreshButton->setObjectName( "mCatalogBrowserRefreshButton" );
  mRefreshButton->setIcon( QIcon( ":/kadas/icons/refresh" ) );
  mRefreshButton->setToolTip( tr( "Refresh catalog" ) );
  mRefreshButton->setFixedSize( 40, 40 );
  mRefreshButton->setStyleSheet(
    "QToolButton { border: 1px solid #263B4E; border-top-right-radius: 4px; border-bottom-right-radius: 4px; background: #263B4E; } QToolButton:pressed { background: #16232f; }"
  );
  connect( mRefreshButton, &QToolButton::clicked, this, &KadasCatalogBrowser::reload );

  mPreviewButton = new QToolButton( this );
  mPreviewButton->setObjectName( "mCatalogBrowserPreviewButton" );
  mPreviewButton->setIcon( QIcon( ":/kadas/icons/preview" ) );
  mPreviewButton->setToolTip( tr( "Preview the selected entry on the map, without adding it" ) );
  mPreviewButton->setCheckable( true );
  mPreviewButton->setChecked( sSettingAutoPreview.value() );
  mPreviewButton->setFixedSize( 40, 40 );
  mPreviewButton->setStyleSheet(
    "QToolButton { border: 1px solid #263B4E; border-radius: 4px; background: #263B4E; } QToolButton:checked { border-color: #3daee9; background: #3daee9; } QToolButton:pressed { background: "
    "#16232f; }"
  );
  connect( mPreviewButton, &QToolButton::toggled, this, [this]( bool checked ) {
    sSettingAutoPreview.setValue( checked );
    // Enabling picks up whatever is already selected; disabling drops the preview.
    updatePreview();
  } );

  QWidget *filterRow = new QWidget( this );
  QHBoxLayout *filterRowLayout = new QHBoxLayout( filterRow );
  filterRowLayout->setContentsMargins( 6, 6, 6, 6 );
  filterRowLayout->setSpacing( 0 );
  filterRowLayout->addWidget( mFilterLineEdit );
  filterRowLayout->addWidget( mRefreshButton );
  // The filter field and the refresh button read as one control, so keep the
  // preview toggle clear of them.
  filterRowLayout->addSpacing( 6 );
  filterRowLayout->addWidget( mPreviewButton );
  layout()->addWidget( filterRow );

  mPreviewTimer = new QTimer( this );
  mPreviewTimer->setSingleShot( true );
  mPreviewTimer->setInterval( sPreviewDelay );
  connect( mPreviewTimer, &QTimer::timeout, this, &KadasCatalogBrowser::updatePreview );

  mTreeView = new QTreeView( this );
  mTreeView->setFrameShape( QTreeView::NoFrame );
  mTreeView->setEditTriggers( QTreeView::NoEditTriggers );
  mTreeView->setDragEnabled( true );
  mTreeView->setIndentation( 10 );
  layout()->addWidget( mTreeView );
  connect( mTreeView, &QTreeView::doubleClicked, this, &KadasCatalogBrowser::itemDoubleClicked );
  mCatalogModel = new CatalogModel( this );
  mTreeView->setHeaderHidden( true );

  mFilterProxyModel = new TreeFilterProxyModel( this );

  mLoadingModel = new QStandardItemModel( this );
  QStandardItem *loadingItem = new QStandardItem( tr( "Loading..." ) );
  loadingItem->setEnabled( false );
  mLoadingModel->appendRow( loadingItem );

  mOfflineModel = new QStandardItemModel( this );
  QStandardItem *offlineItem = new QStandardItem( tr( "Offline" ) );
  offlineItem->setEnabled( false );
  mOfflineModel->appendRow( offlineItem );
}

void KadasCatalogBrowser::reload()
{
  if ( mProviders.isEmpty() )
  {
    KadasDebugMsgLevel( QStringLiteral( "No catalog configured in the kadas/geodatacatalogs setting, nothing to load" ), 1 );
    return;
  }
  if ( mTreeView->model() == mLoadingModel )
  {
    // i.e. a login finished during the startup load, the catalog must be loaded again with the new credentials
    KadasDebugMsgLevel( QStringLiteral( "Catalog is already loading, reloading once the current load finished" ), 1 );
    mReloadPending = true;
    return;
  }

  setTreeModel( mLoadingModel );
  loadProviders();
}

void KadasCatalogBrowser::loadProviders()
{
  KadasDebugMsgLevel( QStringLiteral( "Loading catalog from %1 provider(s)" ).arg( mProviders.size() ), 1 );
  mReloadPending = false;
  mCatalogModel->setRowCount( 0 );

  mFinishedProviders = 0;
  mLoadedEntryCount = 0;
  mLoadErrorCount = 0;
  mUnreachableErrorCount = 0;
  mFirstLoadError.clear();
  mFirstUnreachableError.clear();
  for ( KadasCatalogProvider *provider : std::as_const( mProviders ) )
  {
    // Unique, as reload can be called several times and each finished signal must be counted once
    connect( provider, &KadasCatalogProvider::finished, this, &KadasCatalogBrowser::providerFinished, Qt::UniqueConnection );
    provider->load();
  }
}

void KadasCatalogBrowser::providerFinished()
{
  mFinishedProviders += 1;
  KadasDebugMsgLevel( QStringLiteral( "Catalog provider %1 finished (%2 of %3)" ).arg( sender() ? sender()->metaObject()->className() : QString() ).arg( mFinishedProviders ).arg( mProviders.size() ), 1 );
  if ( mFinishedProviders == mProviders.size() )
  {
    if ( mReloadPending )
    {
      // Discard the outdated result. Queued, as the provider which just finished is still emitting its finished signal
      QMetaObject::invokeMethod( this, &KadasCatalogBrowser::loadProviders, Qt::QueuedConnection );
      return;
    }

    // Count the leaves, providers may have added category items before their entries failed to load
    const bool empty = mLoadedEntryCount == 0;
    // Without network every request fails as unreachable, that is no failure of the catalog
    const bool offline = empty && mUnreachableErrorCount > 0 && mLoadErrorCount == mUnreachableErrorCount;
    const int errorCount = offline ? 0 : mLoadErrorCount;
    const QString firstError = mFirstLoadError.isEmpty() ? mFirstUnreachableError : mFirstLoadError;
    if ( !empty )
    {
      if ( mLoadErrorCount > 0 )
      {
        KadasDebugError( QStringLiteral( "Catalog loaded incompletely with %1 entries, %2 request(s) failed" ).arg( mLoadedEntryCount ).arg( mLoadErrorCount ) );
      }
      else
      {
        KadasDebugMsgLevel( QStringLiteral( "Catalog loaded with %1 entries" ).arg( mLoadedEntryCount ), 1 );
      }
      mFilterProxyModel->setSourceModel( mCatalogModel );
      mFilterProxyModel->setSortRole( CatalogItem::s_sortIndexRole );
      mFilterProxyModel->sort( 0 );
      setTreeModel( mFilterProxyModel );
    }
    else if ( offline )
    {
      KadasDebugMsgLevel( QStringLiteral( "Catalog is empty, %1 request(s) could not reach their server. Showing the catalog as offline" ).arg( mUnreachableErrorCount ), 1 );
      QStandardItem *offlineItem = mOfflineModel->item( 0 );
      offlineItem->setText( tr( "Offline" ) );
      offlineItem->setToolTip( firstError );
      setTreeModel( mOfflineModel );
    }
    else if ( mLoadErrorCount == 0 )
    {
      // Every server answered without any entry, i.e. a portal search without results for the user
      KadasDebugError( QStringLiteral( "Catalog is empty, no provider returned any entry" ) );
      QStandardItem *offlineItem = mOfflineModel->item( 0 );
      offlineItem->setText( tr( "Catalog is empty" ) );
      offlineItem->setToolTip( QString() );
      setTreeModel( mOfflineModel );
    }
    else
    {
      KadasDebugError( QStringLiteral( "Catalog is empty, no provider returned any entry (%1 request(s) failed)" ).arg( mLoadErrorCount ) );
      QStandardItem *offlineItem = mOfflineModel->item( 0 );
      offlineItem->setText( tr( "Catalog could not be loaded" ) );
      offlineItem->setToolTip( firstError );
      setTreeModel( mOfflineModel );
    }
    emit loadFinished( empty, errorCount, firstError );
  }
}

void KadasCatalogBrowser::reportLoadError( const QString &message, bool hostUnreachable )
{
  QString &firstError = hostUnreachable ? mFirstUnreachableError : mFirstLoadError;
  if ( firstError.isEmpty() )
  {
    firstError = message;
  }
  mLoadErrorCount += 1;
  if ( hostUnreachable )
  {
    mUnreachableErrorCount += 1;
  }
}

void KadasCatalogBrowser::filterChanged( const QString &text )
{
  mTreeView->clearSelection();
  mFilterProxyModel->setFilterFixedString( text );
  mFilterProxyModel->setFilterCaseSensitivity( Qt::CaseInsensitive );
  if ( text.length() >= 3 )
  {
    mTreeView->expandAll();
  }
}

void KadasCatalogBrowser::itemDoubleClicked( const QModelIndex &index )
{
  QMimeData *data = mCatalogModel->mimeData( QModelIndexList() << mFilterProxyModel->mapToSource( index ) );
  if ( data )
  {
    QgsMimeDataUtils::UriList uriList = QgsMimeDataUtils::decodeUriList( data );
    if ( !uriList.isEmpty() && !uriList[0].uri.isEmpty() )
    {
      emit layerSelected( uriList[0], data->property( "metadataUrl" ).toString(), data->property( "sublayers" ).toList() );
    }
    delete data;
  }
}

void KadasCatalogBrowser::showEvent( QShowEvent *event )
{
  QWidget::showEvent( event );
  // Bring back the preview of whatever is still selected.
  updatePreview();
}

void KadasCatalogBrowser::hideEvent( QHideEvent *event )
{
  QWidget::hideEvent( event );
  updatePreview();
}

bool KadasCatalogBrowser::autoPreviewEnabled() const
{
  return mPreviewButton->isChecked();
}

void KadasCatalogBrowser::setTreeModel( QAbstractItemModel *model )
{
  mTreeView->setModel( model );
  // Changing the model gives the view a fresh selection model, so the
  // connection has to be made again every time.
  connect( mTreeView->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] { mPreviewTimer->start(); } );
  updatePreview();
}

void KadasCatalogBrowser::updatePreview()
{
  mPreviewTimer->stop();

  // Only leaf entries of a loaded, visible catalog carry a uri to preview.
  if ( !isVisible() || !mPreviewButton->isChecked() || mTreeView->model() != mFilterProxyModel || !mTreeView->selectionModel() )
  {
    emit previewCleared();
    return;
  }

  const QModelIndexList selection = mTreeView->selectionModel()->selectedIndexes();
  if ( selection.isEmpty() )
  {
    emit previewCleared();
    return;
  }

  std::unique_ptr<QMimeData> data( mCatalogModel->mimeData( QModelIndexList() << mFilterProxyModel->mapToSource( selection.front() ) ) );
  const QgsMimeDataUtils::UriList uriList = data ? QgsMimeDataUtils::decodeUriList( data.get() ) : QgsMimeDataUtils::UriList();
  if ( uriList.isEmpty() || uriList[0].uri.isEmpty() )
  {
    emit previewCleared();
    return;
  }

  emit previewRequested( uriList[0], data->property( "sublayers" ).toList() );
}

QStandardItem *KadasCatalogBrowser::addItem( QStandardItem *parent, QString text, int sortIndex, bool isLeaf, QMimeData *mimeData )
{
  if ( isLeaf )
  {
    mLoadedEntryCount += 1;
  }
  return mCatalogModel->addItem( parent, text, sortIndex, isLeaf, mimeData );
}

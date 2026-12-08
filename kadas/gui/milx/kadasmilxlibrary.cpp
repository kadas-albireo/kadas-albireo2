/***************************************************************************
    kadasmilxlibrary.cpp
    --------------------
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

#include <QApplication>
#include <QDir>
#include <QDomDocument>
#include <QFileInfo>
#include <QPainter>
#include <QRegularExpression>
#include <QSortFilterProxyModel>
#include <QStandardItemModel>
#include <QTreeView>
#include <QVBoxLayout>
#include <QtConcurrentRun>

#include <qgis/qgsapplication.h>
#include <qgis/qgsfilterlineedit.h>
#include <qgis/qgssettingsentryimpl.h>

#include "kadas/core/kadassettingstree.h"
#include "kadas/gui/milx/kadasmilxlibrary.h"

const QgsSettingsEntryString *KadasMilxLibrary::settingsGalleryPath
  = new QgsSettingsEntryString( QStringLiteral( "milx_gallery_path" ), KadasSettingsTree::sTreeMilx, QString(), QStringLiteral( "Directory of the MilX symbol gallery, the bundled one is used when empty." ) );

const int KadasMilxLibrary::SymbolXmlRole = Qt::UserRole + 1;
const int KadasMilxLibrary::SymbolMilitaryNameRole = Qt::UserRole + 2;
const int KadasMilxLibrary::SymbolPointCountRole = Qt::UserRole + 3;
const int KadasMilxLibrary::SymbolVariablePointsRole = Qt::UserRole + 4;
const int KadasMilxLibrary::SymbolTypeRole = Qt::UserRole + 5;


class KadasMilxLibrary::TreeFilterProxyModel : public QSortFilterProxyModel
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
            return true;
        }
      }
      return false;
    }
};


KadasMilxLibrary::KadasMilxLibrary( WId winId, QWidget *parent )
  : QFrame( parent )
  , mWinId( winId )
{
  setWindowFlags( Qt::Popup );
  setFrameShape( QFrame::Panel );
  setFrameStyle( QFrame::Plain );
  setLineWidth( 1 );

  QVBoxLayout *layout = new QVBoxLayout( this );
  layout->setContentsMargins( 2, 2, 2, 2 );
  layout->setSpacing( 2 );
  setLayout( layout );

  mFilterLineEdit = new QgsFilterLineEdit( this );
  mFilterLineEdit->setPlaceholderText( tr( "Filter..." ) );
  mFilterLineEdit->setEnabled( false );
  layout->addWidget( mFilterLineEdit );
  connect( mFilterLineEdit, &QLineEdit::textChanged, this, &KadasMilxLibrary::filterChanged );

  mTreeView = new QTreeView( this );
  mTreeView->setFrameShape( QTreeView::NoFrame );
  mTreeView->setEditTriggers( QTreeView::NoEditTriggers );
  mTreeView->setHeaderHidden( true );
  mTreeView->setIconSize( QSize( 32, 32 ) );
  layout->addWidget( mTreeView );
  connect( mTreeView, &QTreeView::clicked, this, &KadasMilxLibrary::itemClicked );

  mLoadingModel = new QStandardItemModel( this );
  QStandardItem *loadingItem = new QStandardItem( tr( "Loading..." ) );
  loadingItem->setEnabled( false );
  mLoadingModel->appendRow( loadingItem );

  setCursor( Qt::WaitCursor );
  mTreeView->setModel( mLoadingModel );

  mLibraryFuture.setFuture( QtConcurrent::run( [this] { return loadLibrary( mTreeView->iconSize() ); } ) );
  connect( &mLibraryFuture, &QFutureWatcher<QStandardItemModel *>::finished, this, &KadasMilxLibrary::loaderFinished );
}

KadasMilxLibrary::~KadasMilxLibrary()
{
  mLoaderAborted = 1;
  mLibraryFuture.cancel();
  mLibraryFuture.waitForFinished();
}

void KadasMilxLibrary::focusFilter()
{
  mFilterLineEdit->setFocus();
  mFilterLineEdit->selectAll();
}

void KadasMilxLibrary::loaderFinished()
{
  mGalleryModel = mLibraryFuture.result();
  mGalleryModel->setParent( this );
  mFilterProxyModel = new TreeFilterProxyModel( this );
  mFilterProxyModel->setSourceModel( mGalleryModel );
  mTreeView->setModel( mFilterProxyModel );
  mFilterLineEdit->setEnabled( true );
  delete mLoadingModel;
  unsetCursor();
}

void KadasMilxLibrary::filterChanged( const QString &text )
{
  mTreeView->clearSelection();
  mFilterProxyModel->setFilterFixedString( text );
  mFilterProxyModel->setFilterCaseSensitivity( Qt::CaseInsensitive );
  if ( text.length() >= 3 )
  {
    mTreeView->expandAll();
  }
}

void KadasMilxLibrary::itemClicked( const QModelIndex &index )
{
  QModelIndex sourceIndex = mFilterProxyModel->mapToSource( index );
  QList<QModelIndex> indexStack;
  indexStack.prepend( sourceIndex );
  while ( sourceIndex.parent().isValid() )
  {
    sourceIndex = sourceIndex.parent();
    indexStack.prepend( sourceIndex );
  }

  QStandardItem *item = mGalleryModel->itemFromIndex( indexStack.front() );
  if ( item )
  {
    for ( int i = 1, n = indexStack.size(); i < n; ++i )
    {
      item = item->child( indexStack[i].row() );
    }

    KadasMilxSymbolDesc symbolDesc;
    symbolDesc.symbolXml = item->data( SymbolXmlRole ).toString();
    if ( symbolDesc.symbolXml.isEmpty() )
    {
      return;
    }
    hide();
    if ( symbolDesc.symbolXml == "<custom>" )
    {
      if ( !KadasMilxClient::createSymbol( symbolDesc.symbolXml, symbolDesc, mWinId ) )
      {
        return;
      }
    }
    else
    {
      symbolDesc.militaryName = item->data( SymbolMilitaryNameRole ).toString();
      symbolDesc.minNumPoints = item->data( SymbolPointCountRole ).toInt();
      symbolDesc.hasVariablePoints = item->data( SymbolVariablePointsRole ).toInt();
      symbolDesc.symbolType = item->data( SymbolTypeRole ).toString();
      symbolDesc.icon = item->icon().pixmap( item->icon().actualSize( QSize( 32, 32 ) ) ).toImage();
    }
    emit symbolSelected( symbolDesc );
  }
}

QString KadasMilxLibrary::localizedName( const QDomElement &element, const QString &lang )
{
  // MSS gallery files carry the names of the gallery, its sections and its
  // subsections as <TranslDesc LangId="DE" Desc="..."/> children; galleries
  // predating the 2026 MSS library used <Name_DE>...</Name_DE> elements
  // instead. A name that resolves to nothing collapses the group into its
  // parent (see addItem()), which flattens the whole library into one long
  // list of symbols.
  // A translation that is present but blank is no translation: the shipped
  // galleries carry a few (e.g. the empty <Name_DE/> on one Units subsection),
  // and honouring those verbatim would label the group with nothing at all.
  QString english;
  QString languageVariant;
  for ( QDomElement el = element.firstChildElement( QStringLiteral( "TranslDesc" ) ); !el.isNull(); el = el.nextSiblingElement( QStringLiteral( "TranslDesc" ) ) )
  {
    const QString desc = el.attribute( QStringLiteral( "Desc" ) );
    if ( desc.isEmpty() )
      continue;
    const QString langId = el.attribute( QStringLiteral( "LangId" ) );
    if ( langId.compare( lang, Qt::CaseInsensitive ) == 0 )
      return desc;
    // Regional variant of the wanted language, e.g. PT_BR for a PT locale.
    if ( languageVariant.isEmpty() && langId.startsWith( lang + '_', Qt::CaseInsensitive ) )
      languageVariant = desc;
    if ( english.isEmpty() && langId.compare( QLatin1String( "EN" ), Qt::CaseInsensitive ) == 0 )
      english = desc;
  }
  if ( !languageVariant.isEmpty() )
    return languageVariant;

  const QString name = element.firstChildElement( QStringLiteral( "Name_%1" ).arg( lang ) ).text();
  if ( !name.isEmpty() )
    return name;
  const QString englishName = element.firstChildElement( QStringLiteral( "Name_EN" ) ).text();
  if ( !englishName.isEmpty() )
    return englishName;

  return english;
}

QStandardItemModel *KadasMilxLibrary::loadLibrary( const QSize &viewIconSize )
{
  QStandardItemModel *model = new QStandardItemModel();

#ifdef __MINGW32__
  QString galleryPath = QDir( QString( "%1/../opt/mss/MilXGalleryFiles" ).arg( QApplication::applicationDirPath() ) ).absolutePath();
#else
  QString galleryPath = QDir( QApplication::applicationDirPath() ).absoluteFilePath( "MilXGalleryFiles" );
#endif
  if ( !QDir( galleryPath ).exists() )
  {
    galleryPath = settingsGalleryPath->value();
  }
  QString lang = QgsApplication::settingsLocaleUserLocale->valueWithDefaultOverride( QStringLiteral( "en" ) ).left( 2 ).toUpper();

  QDir galleryDir( galleryPath );
  if ( galleryDir.exists() )
  {
    for ( const QString &galleryFileName : galleryDir.entryList( QStringList() << "*.xml", QDir::Files ) )
    {
      QString galleryFilePath = galleryDir.absoluteFilePath( galleryFileName );
      QFile galleryFile( galleryFilePath );
      if ( !galleryFilePath.endsWith( "_international.xml", Qt::CaseInsensitive ) && galleryFile.open( QIODevice::ReadOnly ) )
      {
        QImage galleryIcon( QString( galleryFilePath ).replace( QRegularExpression( ".xml$" ), ".png" ) );
        QDomDocument doc;
        doc.setContent( &galleryFile );
        QDomElement mssGalleryEl = doc.firstChildElement( "MssGallery" );
        QString galleryName = localizedName( mssGalleryEl, lang );
        if ( galleryName.isEmpty() )
        {
          galleryName = QFileInfo( galleryFileName ).completeBaseName();
        }
        QStandardItem *galleryItem = addItem( model->invisibleRootItem(), galleryName, galleryIcon );

        QDomNodeList sectionNodes = mssGalleryEl.elementsByTagName( "Section" );
        for ( int iSection = 0, nSections = sectionNodes.size(); iSection < nSections; ++iSection )
        {
          QDomElement sectionEl = sectionNodes.at( iSection ).toElement();
          QStandardItem *sectionItem = addItem( galleryItem, localizedName( sectionEl, lang ) );

          QDomNodeList subSectionNodes = sectionEl.elementsByTagName( "SubSection" );
          for ( int iSubSection = 0, nSubSections = subSectionNodes.size(); iSubSection < nSubSections; ++iSubSection )
          {
            QDomElement subSectionEl = subSectionNodes.at( iSubSection ).toElement();
            QStandardItem *subSectionItem = addItem( sectionItem, localizedName( subSectionEl, lang ) );

            QDomNodeList memberNodes = subSectionEl.elementsByTagName( "Member" );
            QStringList symbolXmls;
            for ( int iMember = 0, nMembers = memberNodes.size(); iMember < nMembers; ++iMember )
            {
              symbolXmls.append( memberNodes.at( iMember ).toElement().attribute( "MssStringXML" ) );
            }
            QList<KadasMilxSymbolDesc> symbolDescs;
            KadasMilxClient::getSymbolsMetadata( symbolXmls, symbolDescs );
            for ( const KadasMilxSymbolDesc &symbolDesc : symbolDescs )
            {
              if ( mLoaderAborted )
                return model;
              addItem(
                subSectionItem, symbolDesc.name, symbolDesc.icon, viewIconSize, true, symbolDesc.symbolXml, symbolDesc.militaryName, symbolDesc.minNumPoints, symbolDesc.hasVariablePoints, symbolDesc.symbolType
              );
            }
          }
        }
      }
    }
  }
  addItem( model->invisibleRootItem(), tr( "More Symbols..." ), QImage( ":/images/themes/default/mActionAdd.svg" ), viewIconSize, true, "<custom>", tr( "More Symbols..." ) );
  return model;
}

QStandardItem *KadasMilxLibrary::addItem(
  QStandardItem *parent,
  const QString &value,
  const QImage &image,
  const QSize &viewIconSize,
  bool isLeaf,
  const QString &symbolXml,
  const QString &symbolMilitaryName,
  int symbolPointCount,
  bool symbolHasVariablePoints,
  const QString &symbolType
)
{
  QIcon icon;
  QSize iconSize = isLeaf ? viewIconSize : !image.isNull() ? QSize( 32, 32 ) : QSize( 1, 32 );
  QImage iconImage( iconSize, QImage::Format_ARGB32 );
  iconImage.fill( Qt::transparent );
  if ( !image.isNull() )
  {
    double scale = std::min( 1., image.width() > image.height() ? iconImage.width() / double( image.width() ) : iconImage.height() / double( image.height() ) );
    QPainter painter( &iconImage );
    painter.setRenderHint( QPainter::SmoothPixmapTransform );
    painter.drawImage( QRectF( 0.5 * ( iconSize.width() - scale * image.width() ), 0.5 * ( iconSize.height() - scale * image.height() ), scale * image.width(), scale * image.height() ), image );
  }
  icon = QIcon( QPixmap::fromImage( iconImage ) );
  // Create category group item if necessary
  if ( !isLeaf )
  {
    // Don't create subgroups with same text as parent
    if ( parent->text() == value )
    {
      return parent;
    }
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
      groupItem = new QStandardItem( value );
      groupItem->setDragEnabled( false );
      parent->setChild( parent->rowCount(), groupItem );
      groupItem->setIcon( icon );
    }
    return groupItem;
  }
  else
  {
    QStandardItem *item = new QStandardItem( QString( "%1" ).arg( symbolMilitaryName ) );
    parent->setChild( parent->rowCount(), item );
    item->setData( symbolXml, SymbolXmlRole );
    item->setData( symbolMilitaryName, SymbolMilitaryNameRole );
    item->setData( symbolPointCount, SymbolPointCountRole );
    item->setData( symbolHasVariablePoints, SymbolVariablePointsRole );
    item->setData( symbolType, SymbolTypeRole );
    item->setToolTip( item->text() );
    item->setIcon( icon );
    return item;
  }
}

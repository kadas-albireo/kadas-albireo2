/***************************************************************************
    kadascatalogbrowser.h
    ---------------------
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

#ifndef KADASCATALOGBROWSER_H
#define KADASCATALOGBROWSER_H

#include <QStandardItemModel>
#include <QWidget>

#include <qgis/qgsmimedatautils.h>
#include <qgis/qgssettingsentryimpl.h>

#include "kadas/gui/kadas_gui.h"
#include "kadas/core/kadassettingstree.h"


class KadasCatalogProvider;
class QgsFilterLineEdit;
class QTreeView;


class KADAS_GUI_EXPORT KadasCatalogBrowser : public QWidget
{
    Q_OBJECT
  public:
    static const inline QgsSettingsEntryBool *sSettingLoadArcgiseatureserverLayersAsRaster = new QgsSettingsEntryBool( QStringLiteral( "load-arcgisfeatureserver-layers-as-raster" ), KadasSettingsTree::sTreePortal, true ) SIP_SKIP;

    KadasCatalogBrowser( QWidget *parent = 0 );
    void addProvider( KadasCatalogProvider *provider ) { mProviders.append( provider ); }
    QStandardItem *addItem( QStandardItem *parent, QString text, int sortIndex, bool isLeaf = false, QMimeData *mimeData = nullptr );

    /**
     * Called by the providers when a request needed to load the catalog failed.
     * The failures are summarized to the user once all providers finished loading.
     * \param message description of the failure
     * \param hostUnreachable TRUE if the server could not be reached (i.e. no network). If all failures are of this kind
     *                        and nothing was loaded, the catalog is shown as offline instead of failed.
     */
    void reportLoadError( const QString &message, bool hostUnreachable = false );

  public slots:
    void reload();

  signals:
    void layerSelected( const QgsMimeDataUtils::Uri &uri, const QString &metadataUrl, const QVariantList &sublayers );

    /**
     * Emitted when all providers finished loading the catalog.
     * \param empty TRUE if no catalog entry could be loaded
     * \param errorCount number of failed requests, the catalog is incomplete if not zero.
     *                   Zero if the catalog is empty because no server could be reached, i.e. without network.
     * \param firstError description of the first failure, failures of reachable servers first
     */
    void loadFinished( bool empty, int errorCount, const QString &firstError );

  private:
    class CatalogModel;
    class CatalogItem;
    class TreeFilterProxyModel;

    //! Loads the catalog from all providers, the loading model must already be shown
    void loadProviders();

    QgsFilterLineEdit *mFilterLineEdit;
    QTreeView *mTreeView;
    CatalogModel *mCatalogModel;
    QStandardItemModel *mLoadingModel;
    QStandardItemModel *mOfflineModel;
    TreeFilterProxyModel *mFilterProxyModel;
    QList<KadasCatalogProvider *> mProviders;
    int mFinishedProviders;
    //! TRUE if a reload was requested while loading, it is done once the current load finished
    bool mReloadPending = false;
    int mLoadedEntryCount = 0;
    int mLoadErrorCount = 0;
    //! Number of the failures in mLoadErrorCount where the server could not be reached
    int mUnreachableErrorCount = 0;
    //! First failure where the server answered, which is more telling than an unreachable one
    QString mFirstLoadError;
    QString mFirstUnreachableError;

  private slots:
    void filterChanged( const QString &text );
    void itemDoubleClicked( const QModelIndex &index );
    void providerFinished();
};

#endif // KADASCATALOGBROWSER_H

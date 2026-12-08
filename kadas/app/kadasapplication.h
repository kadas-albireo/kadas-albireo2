/***************************************************************************
    kadasapplication.cpp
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

#ifndef KADASAPPLICATION_H
#define KADASAPPLICATION_H

#include <QDateTime>
#include <QTimer>

#include <qgis/qgis.h>
#include <qgis/qgsapplication.h>
#include <qgis/qgslayertreeregistrybridge.h>
#include <qgis/qgspluginlayer.h>
#include <qgis/qgspluginlayerregistry.h>

#include "kadas/gui/kadasfeaturepicker.h"

class QNetworkRequest;
class QTemporaryDir;

class QStackedWidget;
class QgsAnnotationLayer;
class QgsLayerTreeGroup;
class QgsMapLayer;
class QgsMapLayerConfigWidgetFactory;
class QgsMapTool;
class QgsMessageOutput;
class QgsNetworkLogger;
class QgsSettingsEntryBool;
class QgsPointCloudLayer;
class QgsPrintLayout;
class QgsTiledSceneLayer;
class QgsRasterLayer;
class QgsVectorLayer;
class QgsVectorTileLayer;

class KadasClipboard;
class KadasGpxIntegration;
class KadasLayerRefreshManager;
class KadasMainWindow;
class KadasMapToolPan;
class KadasMessageLogDockWidget;
class KadasDeveloperToolsDockWidget;
class KadasPluginInterface;
class KadasPortalAuth;
class KadasPythonIntegration;
class KadasAnnotationIntegration;
class KadasAnnotationProjectIntegration;
class QgsSettingsEntryString;

#define kApp KadasApplication::instance()

class KadasApplication : public QgsApplication
{
    Q_OBJECT

  public:
    static KadasApplication *instance();
    static bool isRunningFromBuildDir();

    KadasApplication( int &argc, char **argv );
    ~KadasApplication();

    void init();

    KadasMainWindow *mainWindow() const { return mMainWindow; }
    KadasPythonIntegration *pythonIntegration() const { return mPythonIntegration; }
    KadasPortalAuth *portalAuth() const { return mPortalAuth; }
    KadasLayerRefreshManager *layerRefreshManager() const { return mLayerRefreshManager; }

    QgsRasterLayer *addRasterLayer( const QString &uri, const QString &baseName, const QString &providerKey, bool quiet = false, int insOffset = 0, bool adjustInsertionPoint = true ) const;
    QgsVectorLayer *addVectorLayer( const QString &uri, const QString &layerName, const QString &providerKey, bool quiet = false, int insOffset = 0, bool adjustInsertionPoint = true ) const;
    void addVectorLayers( const QStringList &layerUris, const QString &enc, const QString &dataSourceType, bool quiet = false ) const;
    void addRasterLayers( const QStringList &layerUris, bool quiet = false ) const;
    QgsVectorTileLayer *addVectorTileLayer( const QString &url, const QString &baseName, bool quiet = false, bool forceUpdateUriSources = true, int insOffset = 0, bool adjustInsertionPoint = true );
    QgsPointCloudLayer *addPointCloudLayer( const QString &uri, const QString &baseName, const QString &providerKey, bool quiet = false );
    QgsTiledSceneLayer *addTiledSceneLayer( const QString &uri, const QString &baseName, const QString &providerKey, bool quiet = false );
    QPair<QString, QgsAnnotationLayer *> addImageItem( const QString &filename ) const;
    bool askUserForDatumTransform( const QgsCoordinateReferenceSystem &sourceCrs, const QgsCoordinateReferenceSystem &destinationCrs, const QgsMapLayer *layer );
    bool checkTasksDependOnProject();

    bool projectNew( bool askToSave );
    bool projectCreateFromTemplate( const QString &templateFile, const QUrl &templateUrl );
    bool projectOpen( const QString &projectFile = QString() );
    void projectClose();
    bool projectSave( const QString &fileName = QString(), bool promptFileName = false );
    bool projectSaveDirty();

    void addDefaultPrintTemplates();

    void saveMapAsImage();
    void saveMapToClipboard();

    void showLayerAttributeTable( QgsMapLayer *layer );
    void showLayerFilter( QgsMapLayer *layer );
    void showLayerProperties( QgsMapLayer *layer );
    void showLayerInfo( const QgsMapLayer *layer );
    void showMessageLog();

    QgsMapLayer *currentLayer() const;

    void registerMapLayerPropertiesFactory( QgsMapLayerConfigWidgetFactory *factory );
    void unregisterMapLayerPropertiesFactory( QgsMapLayerConfigWidgetFactory *factory );

    QgsPrintLayout *createNewPrintLayout( const QString &title = QString() );
    bool deletePrintLayout( QgsPrintLayout *layout );
    QList<QgsPrintLayout *> printLayouts() const;
    void showLayoutDesigner( QgsPrintLayout *layout );

    QgsMapTool *paste( QgsPointXY *mapPos = nullptr );

    /**
     * Activates the dedicated config tool (bullseye / guide grid widget)
     * for the parametric annotation \a layer. No-op if \a layer is not a
     * known parametric layer type.
     */
    void editParametricAnnotationLayer( QgsAnnotationLayer *layer );

    int computeLayerGroupInsertionOffset( QgsLayerTreeGroup *group ) const;

    QgsLayerTreeRegistryBridge::InsertionPoint layerTreeInsertionPoint() const;

  public slots:
    void displayMessage( const QString &message, Qgis::MessageLevel level = Qgis::Info );
    void showPythonConsole();
    void showNetworkLogger();
    void setNetworkLoggingEnabled( bool enabled );
    void unsetMapTool();

    void initAfterExec();

  signals:
    void projectWillBeClosed();
    void projectRead();
    void activeLayerChanged( QgsMapLayer *layer );
    void printLayoutAdded( QgsPrintLayout *layout );
    void printLayoutWillBeRemoved( QgsPrintLayout *layout );

  private:
    struct DataSourceMigrations
    {
        QMap<QString, QString> files;
        QMap<QString, QMap<QString, QPair<QString, QString>>> wms;
        QMap<QString, QString> ams;
        QList<QPair<QString, QString>> strings;
    };

    KadasPluginInterface *mPythonInterface = nullptr;
    KadasPythonIntegration *mPythonIntegration = nullptr;
    KadasMainWindow *mMainWindow = nullptr;
    KadasLayerRefreshManager *mLayerRefreshManager = nullptr;
    KadasMessageLogDockWidget *mMessageLogDockWidget = nullptr;
    bool mBlockActiveLayerChanged = false;
    KadasMapToolPan *mMapToolPan = nullptr;
    QList<QgsMapLayerConfigWidgetFactory *> mMapLayerPanelFactories;
    QTimer mAutosaveTimer;
    bool mAutosaving = false;
    QList<QgsPluginLayerType *> mKadasPluginLayerTypes;
    QTemporaryDir *mProjectTempDir = nullptr;
    QgsNetworkLogger *mNetworkLogger = nullptr;
    KadasPortalAuth *mPortalAuth = nullptr;
    KadasDeveloperToolsDockWidget *mNetworkLoggerDockWidget = nullptr;
    KadasAnnotationProjectIntegration *mAnnotationProjectIntegration = nullptr;

    void loadPythonSupport();
    QString migrateDatasource( const QString &path ) const;
    DataSourceMigrations dataSourceMigrationMap() const;
    void cleanupAutosave();
    int dialogPanelIndex( const QString &name, QStackedWidget *stackedWidget );
    void mergeChildSettingsGroups( QgsSettings &settings, QgsSettings &newSettings );

    static QgsMessageOutput *messageOutputViewer();

    //! Applies app-wide tweaks to outgoing network requests (HTTP/2 disable, ESRI token injection, ...).
    static void preprocessNetworkRequest( QNetworkRequest *request );

    //! When true, force HTTP/1.1 on all outgoing requests (workaround for QTBUG-143926).
    static const QgsSettingsEntryBool *settingsDisableHttp2;
    //! When true, inject the ESRI portal token (extracted from the agstoken cookie) into outgoing requests.
    static const QgsSettingsEntryBool *settingsInjectAuthToken;

  private:
    static const QgsSettingsEntryString *settingsOnlineTestUrl;
    static const QgsSettingsEntryString *settingsOnlineDefaultProject;
    static const QgsSettingsEntryString *settingsOnlineDefaultProjectUrl;
    static const QgsSettingsEntryString *settingsOfflineDefaultProject;
    static const QgsSettingsEntryString *settingsLastProjectDir;

  private slots:
    void loadStartupProject();
    void autosave();
    void onActiveLayerChanged( QgsMapLayer *layer );
    void onFocusChanged( QWidget * /*old*/, QWidget *now );
    void onMapToolChanged( QgsMapTool *newTool, QgsMapTool *oldTool );
    void handleItemPicked( const KadasFeaturePicker::PickResult &result );
    void projectDirtySet();
    void showCanvasContextMenu( const QPoint &screenPos, const QgsPointXY &mapPos );
    void updateWindowTitle();
    void cleanup();
    void unsetMapToolOnSave();
    void extentChanged();
    void saveAttributeTableDocks( QDomDocument &doc );
    void restoreAttributeTables( const QDomDocument &doc );
    /// After load, scan plain QgsAnnotationLayer instances for the
    /// `kadas/annotation-type` marker customProperty and replace them
    /// with the matching Kadas subclass (KadasBullseyeLayer,
    /// KadasGuideGridLayer) so the right-click "Edit" hook and the
    /// custom QPainter renderers work post-reload.
    void promoteAnnotationLayers();
};

#endif // KADASAPPLICATION_H

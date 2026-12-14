/***************************************************************************
    kadasapplication.h
    ------------------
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

#include <QBuffer>
#include <QClipboard>
#include <QDesktopServices>
#include <QJsonArray>
#include <QFile>
#include <QFileDialog>
#include <QIcon>
#include <QImageReader>
#include <QMessageBox>
#include <QSplashScreen>
#include <QStatusBar>
#include <QStyleFactory>
#include <QStyleHints>
#include <QRegularExpression>
#include <QUrlQuery>
#include <quazip/quazipfile.h>

#include <qgis/qgsannotationlineitem.h>
#include <qgis/qgsannotationpointtextitem.h>
#include <qgis/qgsannotationpolygonitem.h>
#include <qgis/qgsauthguiutils.h>
#include <qgis/qgsauthmanager.h>
#include <qgis/qgscurve.h>
#include <qgis/qgscurvepolygon.h>
#include <qgis/qgsdataitem.h>
#include <qgis/qgsdatumtransformdialog.h>
#include <qgis/qgsgdalutils.h>
#include <qgis/qgsgui.h>
#include <qgis/qgsguiutils.h>
#include <qgis/qgslayertree.h>
#include <qgis/qgslayertreemapcanvasbridge.h>
#include <qgis/qgslayertreemodel.h>
#include <qgis/qgslayertreeutils.h>
#include <qgis/qgslayoutundostack.h>
#include <qgis/qgsmessagebar.h>
#include <qgis/qgsmessageoutput.h>
#include <qgis/qgsmessageviewer.h>
#include <qgis/qgsnetworkaccessmanager.h>
#include <qgis/qgsnetworklogger.h>
#include <qgis/qgspointcloudlayer.h>
#include <qgis/qgsprintlayout.h>
#include <qgis/qgslayeritem.h>
#include <qgis/qgslayoutguiutils.h>
#include <qgis/qgslayoutmanager.h>
#include <qgis/qgspluginlayerregistry.h>
#include <qgis/qgsproject.h>
#include <qgis/qgsproviderregistry.h>
#include <qgis/qgsproviderutils.h>
#include <qgis/qgsrasterlayer.h>
#include <qgis/qgsrasterlayerproperties.h>
#include <qgis/qgssettingsentryimpl.h>
#include <qgis/qgssettingstreenode.h>
#include <qgis/qgssublayersdialog.h>
#include <memory>
#include <qgis/qgssubsetstringeditorinterface.h>
#include <qgis/qgssubsetstringeditorproviderregistry.h>
#include <qgis/qgstaskmanager.h>
#include <qgis/qgsvectorlayer.h>
#include <qgis/qgsvectortilelayer.h>
#include <qgis/qgsvectortilelayerproperties.h>
#include <qgis/qgsvectorlayerproperties.h>
#include <qgis/qgszipitem.h>
#include <qgis/qgsziputils.h>
#include <qgis/qgsdockablewidgethelper.h>

#include "kadas/core/kadaslogger.h"
#include "kadas/app/devtools/kadasdevelopertoolsdockwidget.h"
#include "kadas/app/auth/kadasportalauth.h"
#include "kadas/core/kadas.h"
#include "kadas/core/kadaslayerutils.h"
#include "kadas/core/kadassettingstree.h"
#include "kadas/gui/kadascatalogprovider.h"
#include "kadas/gui/kadasattributetabledialog.h"
#include "kadas/gui/kadasclipboard.h"
#include "kadas/gui/annotationitems/kadasannotationitemcontrollers.h"
#include "kadas/gui/annotationitems/kadasannotationlayerregistry.h"
#include "kadas/gui/annotationitems/kadasannotationprojectintegration.h"
#include "kadas/gui/annotationitems/kadaspictureannotationcontroller.h"
#include <qgis/qgsannotationlayer.h>
#include <qgis/qgsannotationpictureitem.h>
#include <qgis/qgssettingsregistrygui.h>
#include "kadas/gui/kadaslayerselectionwidget.h"
#include "kadas/gui/kadasprojectmigration.h"
#include "kadas/gui/maptools/kadasmaptooleditannotationitem.h"
#include "kadas/gui/maptools/kadasmaptoolpan.h"
#include "kadasapplication.h"
#include "kadasapplayerhandling.h"
#include "kadascanvascontextmenu.h"
#ifdef WITH_CRASHREPORT
#include "kadascrashrpt.h"
#endif
#include "kadashandlebadlayers.h"
#include "kadaspluginlayerproperties.h"
#include "kadaslayoutdesignermanager.h"
#include "kadaslayerrefreshmanager.h"
#include "kadasmainwindow.h"
#include "kadasmapwidgetmanager.h"
#include "kadasmessagelogdockwidget.h"
#include "kadasnewspopup.h"
#include "kadasplugininterfaceimpl.h"
#include "kadaspluginmanager.h"
#include "kadaspythonintegration.h"
#include "kadasbullseyelayer.h"
#include "kadasguidegridlayer.h"
#include "kadasannotationlayer.h"
#include "kadasmapgridlayer.h"
#include "bullseye/kadasmaptoolbullseye.h"
#include "guidegrid/kadasmaptoolguidegrid.h"


#ifdef Q_OS_MAC
#include "kadas/gui/kadasclipboardutils.h"
#endif

static QStringList splitSubLayerDef( const QString &subLayerDef )
{
  return subLayerDef.split( QgsDataProvider::sublayerSeparator() );
}

static void setupVectorLayer( const QString &vectorLayerPath, const QStringList &sublayers, QgsVectorLayer *&layer, const QString &providerKey, QgsVectorLayer::LayerOptions options )
{
  //set friendly name for datasources with only one layer
  QStringList elements = splitSubLayerDef( sublayers.at( 0 ) );
  QString rawLayerName = elements.size() >= 2 ? elements.at( 1 ) : QString();
  QString subLayerNameFormatted = rawLayerName;
  if ( QgsSettingsRegistryGui::settingsFormatLayerName->value() )
  {
    subLayerNameFormatted = QgsMapLayer::formatLayerName( subLayerNameFormatted );
  }

  if ( elements.size() >= 4 && layer->name().compare( rawLayerName, Qt::CaseInsensitive ) != 0 && layer->name().compare( subLayerNameFormatted, Qt::CaseInsensitive ) != 0 )
  {
    layer->setName( QStringLiteral( "%1 %2" ).arg( layer->name(), rawLayerName ) );
  }

  // Systematically add a layername= option to OGR datasets in case
  // the current single layer dataset becomes layer a multi-layer one.
  // Except for a few select extensions, known to be always single layer dataset.
  QFileInfo fi( vectorLayerPath );
  QString ext = fi.suffix().toLower();
  if (
    providerKey == QLatin1String( "ogr" )
    && ext != QLatin1String( "shp" )
    && ext != QLatin1String( "mif" )
    && ext != QLatin1String( "tab" )
    && ext != QLatin1String( "csv" )
    && ext != QLatin1String( "geojson" )
    && !vectorLayerPath.contains( QStringLiteral( "layerid=" ) )
    && !vectorLayerPath.contains( QStringLiteral( "layername=" ) )
  )
  {
    auto uriParts = QgsProviderRegistry::instance()->decodeUri( layer->providerType(), layer->dataProvider()->dataSourceUri() );
    QString composedURI( uriParts.value( QStringLiteral( "path" ) ).toString() );
    composedURI += "|layername=" + rawLayerName;

    auto newLayer = std::make_unique<QgsVectorLayer>( composedURI, layer->name(), QStringLiteral( "ogr" ), options );
    if ( newLayer && newLayer->isValid() )
    {
      delete layer;
      layer = newLayer.release();
    }
  }
}


const QgsSettingsEntryBool *KadasApplication::settingsDisableHttp2 = new QgsSettingsEntryBool(
  QStringLiteral( "disable-http2" ),
  KadasSettingsTree::sTreeKadas,
  true,
  QStringLiteral(
    "Force HTTP/1.1 on all outgoing requests (workaround for QTBUG-146829: QNAM does not fall back from HTTP/2 to HTTP/1.1 to perform the Negotiate/NTLM handshake, so requests to IWA-protected "
    "endpoints hang). Drop the default once that bug is fixed in our Qt build."
  )
);

const QgsSettingsEntryBool *KadasApplication::settingsInjectAuthToken
  = new QgsSettingsEntryBool( QStringLiteral( "inject-auth-token" ), KadasSettingsTree::sTreeKadas, false, QStringLiteral( "Inject the ESRI portal token (extracted from the agstoken cookie) into outgoing requests." ) );

const QgsSettingsEntryString *KadasApplication::settingsOnlineTestUrl
  = new QgsSettingsEntryString( QStringLiteral( "onlineTestUrl" ), KadasSettingsTree::sTreeKadas, QString(), QStringLiteral( "URL requested at startup to find out whether Kadas is online." ) );
const QgsSettingsEntryString *KadasApplication::settingsOnlineDefaultProject
  = new QgsSettingsEntryString( QStringLiteral( "onlineDefaultProject" ), KadasSettingsTree::sTreeKadas, QString(), QStringLiteral( "Project template opened at startup when online." ) );
const QgsSettingsEntryString *KadasApplication::settingsOnlineDefaultProjectUrl
  = new QgsSettingsEntryString( QStringLiteral( "onlineDefaultProjectUrl" ), KadasSettingsTree::sTreeKadas, QString(), QStringLiteral( "URL the online startup project template is downloaded from." ) );
const QgsSettingsEntryString *KadasApplication::settingsOfflineDefaultProject
  = new QgsSettingsEntryString( QStringLiteral( "offlineDefaultProject" ), KadasSettingsTree::sTreeKadas, QString(), QStringLiteral( "Project template opened at startup when offline." ) );
const QgsSettingsEntryString *KadasApplication::settingsLastProjectDir
  = new QgsSettingsEntryString( QStringLiteral( "lastProjectDir" ), KadasSettingsTree::sTreeUi, QDir::homePath(), QStringLiteral( "Last directory a project was opened from or saved to." ) );


KadasApplication *KadasApplication::instance()
{
  return qobject_cast<KadasApplication *>( QCoreApplication::instance() );
}

bool KadasApplication::isRunningFromBuildDir()
{
  QDir appDir( applicationDirPath() );
#if MULTI_CONFIG_LAYOUT
  appDir.cdUp();
#endif
  return QFile::exists( appDir.absoluteFilePath( ".kadasbuilddir" ) );
}

KadasApplication::KadasApplication( int &argc, char **argv )
  : QgsApplication( argc, argv, true )
{}

KadasApplication::~KadasApplication()
{
  delete mMainWindow;
  delete mProjectTempDir;

  for ( QgsPluginLayerType *layerType : std::as_const( mKadasPluginLayerTypes ) )
  {
    pluginLayerRegistry()->removePluginLayerType( layerType->name() );
  }
}

void KadasApplication::init()
{
  QgsApplication::init();

#ifdef Q_OS_MACOS
  // In the macOS app bundle (see platform/macos), the QGIS plugins and data are not
  // where the QGIS libraries expect them relative to the executable.
  const QDir bundleContentsDir( QDir::cleanPath( applicationDirPath() + QStringLiteral( "/.." ) ) );
  if ( bundleContentsDir.exists( QStringLiteral( "Resources/qgis" ) ) )
  {
    QgsApplication::setPluginPath( bundleContentsDir.absoluteFilePath( QStringLiteral( "PlugIns/qgis" ) ) );
    QgsApplication::setPkgDataPath( bundleContentsDir.absoluteFilePath( QStringLiteral( "Resources/qgis" ) ) );
  }
#endif

  const QStringList args = QCoreApplication::arguments();

  const bool showMessageLog = args.contains( QStringLiteral( "--message-log" ) );

  if ( args.contains( QStringLiteral( "--clearsettings" ) ) )
  {
    QDir settingsDir( QgsApplication::qgisSettingsDirPath() );
    if ( settingsDir.exists() )
    {
      settingsDir.removeRecursively();
    }
  }

  QgsSettings settings;

  // Translations
  QString locale = QLocale::system().name();
  if ( QgsApplication::settingsLocaleOverrideFlag->value() )
  {
    locale = QgsApplication::settingsLocaleUserLocale->valueWithDefaultOverride( locale );
  }
  else
  {
    QgsApplication::settingsLocaleUserLocale->setValue( locale );
  }
  KadasApplication::setTranslation( locale );

  QTranslator *translator = new QTranslator( this );
  QString qm_file = QString( "kadas_%1" ).arg( translation() );
  if ( !translator->load( qm_file, QStringLiteral( ":/i18n/" ) ) )
    qWarning() << QString( "Could not load translation %1" ).arg( qm_file );
  QApplication::instance()->installTranslator( translator );

  mProjectTempDir = new QTemporaryDir();
  mProjectTempDir->setAutoRemove( true );


#ifdef WITH_CRASHREPORT
  // Install crash reporter
  KadasCrashRpt::install();
#endif

  // Create the message log early (without parent, it is docked once the main window exists)
  // so that messages logged during startup are captured
  mMessageLogDockWidget = new KadasMessageLogDockWidget();

  QgsApplication::initQgis();

  QgsCoordinateTransform::setCustomMissingRequiredGridHandler(
    [=, this]( const QgsCoordinateReferenceSystem &sourceCrs, const QgsCoordinateReferenceSystem &destinationCrs, const QgsDatumTransform::GridDetails &grid ) {
      mMainWindow->messageBar()->pushWarning( tr( "Transform unavailable" ), tr( "Transform between %1 and %2 requires missing grid %3." ).arg( sourceCrs.authid(), destinationCrs.authid(), grid.shortName ) );
    }
  );

  QgsCoordinateTransform::setCustomMissingPreferredGridHandler(
    [=,
     this]( const QgsCoordinateReferenceSystem &sourceCrs, const QgsCoordinateReferenceSystem &destinationCrs, const QgsDatumTransform::TransformDetails & /*preferredOperation*/, const QgsDatumTransform::TransformDetails & /*availableOperation*/ ) {
      mMainWindow->messageBar()->pushWarning( tr( "Preferred transform unavailable" ), tr( "Preferred transform between %1 and %2 unavailable." ).arg( sourceCrs.authid(), destinationCrs.authid() ) );
    }
  );

  QgsCoordinateTransform::setCustomCoordinateOperationCreationErrorHandler(
    [=, this]( const QgsCoordinateReferenceSystem &sourceCrs, const QgsCoordinateReferenceSystem &destinationCrs, const QString &error ) {
      mMainWindow->messageBar()->pushWarning( tr( "Transform unavailable" ), tr( "Transform between %1 and %2 unavailable: %3." ).arg( sourceCrs.authid(), destinationCrs.authid(), error ) );
    }
  );

  QgsCoordinateTransform::setCustomMissingGridUsedByContextHandler(
    [=, this]( const QgsCoordinateReferenceSystem &sourceCrs, const QgsCoordinateReferenceSystem &destinationCrs, const QgsDatumTransform::TransformDetails & /*desired*/ ) {
      mMainWindow->messageBar()->pushWarning( tr( "Transform unavailable" ), tr( "Transform between %1 and %2 unavailable." ).arg( sourceCrs.authid(), destinationCrs.authid() ) );
    }
  );

  // Setup application style
  setWindowIcon( QIcon( ":/kadas/logo" ) );
  setStyle( QStyleFactory::create( "Fusion" ) );
  QFile styleSheet( ":/stylesheet" );
  if ( styleSheet.open( QIODevice::ReadOnly ) )
  {
    setStyleSheet( QString::fromLocal8Bit( styleSheet.readAll() ) );
    styleHints()->setColorScheme( Qt::ColorScheme::Light ); // Force kadas to use light theme regardless of OS system theme
  }

  // Create / migrate settings
  QFile srcSettings;
  bool settingsEmpty = false;
  if ( settings.value( "timestamp", 0 ).toInt() > 0 )
  {
    KadasDebugMsgLevel( "Patching settings", 1 );
    srcSettings.setFileName( QDir( Kadas::pkgDataPath() ).absoluteFilePath( "settings_patch.ini" ) );
  }
  else
  {
    KadasDebugMsgLevel( "Copying full settings", 1 );
    settingsEmpty = true;
    srcSettings.setFileName( QDir( Kadas::pkgDataPath() ).absoluteFilePath( "settings_full.ini" ) );
  }
  if ( srcSettings.exists() )
  {
    KadasDebugMsgLevel( QString( "Reading settings from %1" ).arg( srcSettings.fileName() ), 1 );
    QgsSettings newSettings( srcSettings.fileName(), QSettings::IniFormat );
    QString timestamp = settings.value( "timestamp", "0" ).toString();
    QString newtimestamp = newSettings.value( "timestamp" ).toString();
    if ( settingsEmpty || newtimestamp > timestamp )
    {
      settings.setValue( "timestamp", newtimestamp );
      // Merge new settings to old settings
      mergeChildSettingsGroups( settings, newSettings );
    }
    settings.sync();
  }
  else
  {
    KadasDebugMsgLevel( QString( "Could not find settings settings file %1" ).arg( srcSettings.fileName() ), 1 );
  }

  // Set help path
  // See qgis/CMakeLists.txt QGIS_VERSION_INT
  int QGIS_VERSION_MAJOR = Qgis::versionInt() / 10000;
  int QGIS_VERSION_MINOR = ( Qgis::versionInt() - QGIS_VERSION_MAJOR * 10000 ) / 100;
  settings.setValue( QStringLiteral( "help/helpSearchPath" ), QString( "https://docs.qgis.org/%1.%2/en/docs/user_manual" ).arg( QGIS_VERSION_MAJOR ).arg( QGIS_VERSION_MINOR ) );

  // Ensure network access manager uses the correct proxy settings
  QgsNetworkAccessManager::instance()->setupDefaultProxyAndCache();

  Kadas::importSslCertificates();

  QgsNetworkAccessManager::setRequestPreprocessor( []( QNetworkRequest *req ) {
    KadasDebugMsgLevel( QString( "Network request: %1" ).arg( req->url().toString() ), 2 );
    preprocessNetworkRequest( req );
  } );

  // Start the network logger early, we want all requests logged!
  mNetworkLogger = new QgsNetworkLogger( QgsNetworkAccessManager::instance(), this );

  QSplashScreen splash( QPixmap( ":/kadas/splash" ) );
  splash.show();
  processEvents();

  // Setup authentication before loading catalog
  mPortalAuth = new KadasPortalAuth();
  mPortalAuth->setupAuthentication();
  mPortalAuth->login();

  // Create main window
  mMainWindow = new KadasMainWindow();
  mMainWindow->init();

  mAnnotationProjectIntegration = new KadasAnnotationProjectIntegration( this );

  KadasAnnotationLayer::registerType( QStringLiteral( "bullseye" ), []( const QString &name ) { return new KadasBullseyeLayer( name ); } );
  KadasAnnotationLayer::registerType( QStringLiteral( "guidegrid" ), []( const QString &name ) { return new KadasGuideGridLayer( name ); } );

  connect( mMainWindow->layerTreeView(), &QgsLayerTreeView::currentLayerChanged, this, &KadasApplication::onActiveLayerChanged );
  connect( mMainWindow->mapCanvas(), &QgsMapCanvas::mapToolSet, this, &KadasApplication::onMapToolChanged );
  connect( mMainWindow->mapCanvas(), &QgsMapCanvas::destinationCrsChanged, this, &KadasApplication::unsetMapTool );
  connect( mMainWindow->mapCanvas(), &QgsMapCanvas::extentsChanged, this, &KadasApplication::extentChanged );
  connect( QgsProject::instance(), &QgsProject::dirtySet, this, &KadasApplication::projectDirtySet );
  connect( QgsProject::instance(), &QgsProject::readProject, this, &KadasApplication::updateWindowTitle );
  connect( QgsProject::instance(), &QgsProject::readProject, this, &KadasApplication::restoreAttributeTables );
  connect( QgsProject::instance(), &QgsProject::readProject, this, &KadasApplication::promoteAnnotationLayers );
  connect( QgsProject::instance(), &QgsProject::projectSaved, this, &KadasApplication::updateWindowTitle );
  // Unset any active tool before writing project to ensure that any pending edits are committed
  connect( QgsProject::instance(), &QgsProject::writeProject, this, &KadasApplication::unsetMapToolOnSave );
  connect( QgsProject::instance(), &QgsProject::writeProject, this, &KadasApplication::saveAttributeTableDocks );
  connect( this, &KadasApplication::focusChanged, this, &KadasApplication::onFocusChanged );
  connect( this, &QApplication::aboutToQuit, this, &KadasApplication::cleanup );

  QgsLayerTreeModel *layerTreeModel = mMainWindow->layerTreeView()->layerTreeModel();
  connect( layerTreeModel->rootGroup(), &QgsLayerTreeNode::addedChildren, QgsProject::instance(), &QgsProject::setDirty );
  connect( layerTreeModel->rootGroup(), &QgsLayerTreeNode::removedChildren, QgsProject::instance(), &QgsProject::setDirty );
  connect( layerTreeModel->rootGroup(), &QgsLayerTreeNode::visibilityChanged, QgsProject::instance(), &QgsProject::setDirty );

  mMapToolPan = new KadasMapToolPan( mMainWindow->mapCanvas() );
  mMainWindow->mapCanvas()->setMapTool( mMapToolPan );

  QgsMessageOutput::setMessageOutputCreator( messageOutputViewer );
  mMainWindow->addDockWidget( Qt::BottomDockWidgetArea, mMessageLogDockWidget );
  mMainWindow->addAction( mMessageLogDockWidget->toggleViewAction() );
  mMessageLogDockWidget->setVisible( showMessageLog );

  QgsProject::instance()->setBadLayerHandler( new KadasHandleBadLayersHandler );
  QgsPathResolver::setPathPreprocessor( [this]( const QString &path ) { return migrateDatasource( path ); } );

  QgsGui::instance()->setApplicationStyleSheet( QApplication::styleSheet() );
  QgsDockableWidgetHelper::sOwnerWindow = mMainWindow;


  // Register plugin layers
  // KadasBullseyeLayer and KadasGuideGridLayer are now QgsAnnotationLayer
  // subclasses, not plugin layers, so they do not need to be registered
  // here.
  mKadasPluginLayerTypes.append( new KadasMapGridLayerType( mMainWindow->actionMapGrid() ) );

  for ( QgsPluginLayerType *layerType : std::as_const( mKadasPluginLayerTypes ) )
  {
    pluginLayerRegistry()->addPluginLayerType( layerType );
  }

  // Load python support
#ifdef WITH_BINDINGS
  mPythonInterface = new KadasPluginInterfaceImpl( this );
  loadPythonSupport();
#endif

  // Layer refresh manager
  mLayerRefreshManager = new KadasLayerRefreshManager( this );

  mMainWindow->show();
  splash.finish( mMainWindow );
  processEvents();

  // Setup layout item widgets
  QgsLayoutGuiUtils::registerGuiForKnownItemTypes( mMainWindow->mapCanvas() );

  // Init annotation-item controllers and the parallel annotation-layer registry
  KadasAnnotationItemControllers::registerBuiltins();
  KadasAnnotationLayerRegistry::init();

  loadStartupProject();

  // Show news popup
  KadasNewsPopup::showIfNewsAvailable();

  // Continue loading application after exec()
  QTimer::singleShot( 1, this, &KadasApplication::initAfterExec );
}

void KadasApplication::mergeChildSettingsGroups( QgsSettings &settings, QgsSettings &newSettings )
{
  for ( const QString &group : newSettings.childGroups() )
  {
    newSettings.beginGroup( group );
    settings.beginGroup( group );
    for ( const QString &key : newSettings.childKeys() )
    {
      settings.setValue( key, newSettings.value( key ) );
    }
    mergeChildSettingsGroups( settings, newSettings );
    newSettings.endGroup();
    settings.endGroup();
  }
}

void KadasApplication::loadStartupProject()
{
  mMainWindow->catalogBrowser()->reload();

  // Open startup project
  QgsProject::instance()->setDirty( false );
  const QStringList args = arguments();
  if ( args.size() >= 2 && QFile::exists( args.at( 1 ) ) )
  {
    projectOpen( args.at( 1 ) );
    QgsProject::instance()->setDirty( false );
  }
  else
  {
    // Perform online/offline check to select default template
    QString onlineTestUrl = settingsOnlineTestUrl->value();
    if ( !onlineTestUrl.isEmpty() )
    {
      QEventLoop eventLoop;
      QTimer timeout;
      QNetworkReply *reply = QgsNetworkAccessManager::instance()->head( QNetworkRequest( onlineTestUrl ) );
      QObject::connect( reply, &QNetworkReply::finished, &eventLoop, &QEventLoop::quit );
      QObject::connect( &timeout, &QTimer::timeout, &eventLoop, &QEventLoop::quit );
      timeout.start( 10000 );
      eventLoop.exec();

      if ( reply->error() == QNetworkReply::NoError && timeout.isActive() && reply->isFinished() )
      {
        KadasSettingsTree::settingsIsOffline->setValue( false );

        QString projectTemplate = settingsOnlineDefaultProject->value();
        QString projectTemplateUrl = settingsOnlineDefaultProjectUrl->value();
        if ( !projectTemplate.isEmpty() )
        {
          projectTemplate = QDir( Kadas::projectTemplatesPath() ).absoluteFilePath( projectTemplate );
          projectCreateFromTemplate( projectTemplate, QString() );
        }
        else if ( !projectTemplateUrl.isEmpty() )
        {
          QEventLoop eventLoop;
          QTimer timeout;
          QNetworkReply *reply = QgsNetworkAccessManager::instance()->get( QNetworkRequest( projectTemplateUrl ) );
          QObject::connect( reply, &QNetworkReply::finished, &eventLoop, &QEventLoop::quit );
          QObject::connect( &timeout, &QTimer::timeout, &eventLoop, &QEventLoop::quit );
          timeout.start( 10000 );
          eventLoop.exec();
          QByteArray response = reply->readAll();
          QJsonDocument doc = QJsonDocument::fromJson( response );
          if ( doc.isObject() )
          {
            QJsonArray results = doc.object().value( "results" ).toArray();
            if ( !results.isEmpty() )
            {
              QJsonObject result = results[0].toObject();
              QString baseUrl = projectTemplateUrl.replace( QRegularExpression( "/rest/search/?\?.*$" ), "/rest/content/items/" );
              QUrl url( baseUrl + result["id"].toString() + "/data" );
              url.setFragment( result["title"].toString() + ".qgz" );
              projectCreateFromTemplate( QString(), url );
            }
          }
        }
      }
      else
      {
        KadasSettingsTree::settingsIsOffline->setValue( true );

        QString projectTemplate = settingsOfflineDefaultProject->value();
        if ( !projectTemplate.isEmpty() )
        {
          projectTemplate = QDir( Kadas::projectTemplatesPath() ).absoluteFilePath( projectTemplate );
          projectCreateFromTemplate( projectTemplate, QString() );
        }
      }
      delete reply;
    }
  }

  updateWindowTitle();

  QObject::connect( this, &QApplication::lastWindowClosed, this, &QApplication::quit );
  mAutosaveTimer.setSingleShot( true );
  connect( &mAutosaveTimer, &QTimer::timeout, this, &KadasApplication::autosave );
}

QgsRasterLayer *KadasApplication::addRasterLayer( const QString &uri, const QString &layerName, const QString &providerKey, bool quiet, int insOffset, bool adjustInsertionPoint ) const
{
  if ( adjustInsertionPoint )
  {
    QgsLayerTreeGroup *rootGroup = mMainWindow->layerTreeView()->layerTreeModel()->rootGroup();
    insOffset += computeLayerGroupInsertionOffset( rootGroup );
    QgsProject::instance()->layerTreeRegistryBridge()->setLayerInsertionPoint( QgsLayerTreeRegistryBridge::InsertionPoint( rootGroup, insOffset ) );
  }

  QgsRasterLayer *layer = KadasAppLayerHandling::addRasterLayer( uri, layerName, providerKey, !quiet );

  QgsProject::instance()->addMapLayer( layer );
  if ( adjustInsertionPoint )
  {
    QgsProject::instance()->layerTreeRegistryBridge()->setLayerInsertionPoint( QgsLayerTreeRegistryBridge::InsertionPoint( mMainWindow->layerTreeView()->layerTreeModel()->rootGroup(), 0 ) );
  }
  return layer;
}

QgsVectorLayer *KadasApplication::addVectorLayer( const QString &uri, const QString &layerName, const QString &providerKey, bool quiet, int insOffset, bool adjustInsertionPoint ) const
{
  if ( adjustInsertionPoint )
  {
    QgsLayerTreeGroup *rootGroup = mMainWindow->layerTreeView()->layerTreeModel()->rootGroup();
    insOffset += computeLayerGroupInsertionOffset( rootGroup );
    QgsProject::instance()->layerTreeRegistryBridge()->setLayerInsertionPoint( QgsLayerTreeRegistryBridge::InsertionPoint( rootGroup, insOffset ) );
  }

  QgsVectorLayer *layer = KadasAppLayerHandling::addVectorLayer( uri, layerName, providerKey, !quiet );

  QgsProject::instance()->addMapLayer( layer );
  if ( adjustInsertionPoint )
  {
    QgsProject::instance()->layerTreeRegistryBridge()->setLayerInsertionPoint( QgsLayerTreeRegistryBridge::InsertionPoint( mMainWindow->layerTreeView()->layerTreeModel()->rootGroup(), 0 ) );
  }
  return layer;
}

void KadasApplication::addVectorLayers( const QStringList &layerUris, const QString &enc, const QString &dataSourceType, bool quiet ) const
{
  bool ok = false;
  KadasAppLayerHandling::addOgrVectorLayers( layerUris, enc, dataSourceType, ok, !quiet );
}

void KadasApplication::addRasterLayers( const QStringList &layerUris, bool quiet ) const
{
  bool ok = false;
  KadasAppLayerHandling::addGdalRasterLayers( layerUris, ok, !quiet );
}

QgsVectorTileLayer *KadasApplication::addVectorTileLayer( const QString &url, const QString &baseName, bool quiet, bool forceUpdateUriSources, int insOffset, bool adjustInsertionPoint )
{
  if ( adjustInsertionPoint )
  {
    QgsLayerTreeGroup *rootGroup = mMainWindow->layerTreeView()->layerTreeModel()->rootGroup();
    insOffset += computeLayerGroupInsertionOffset( rootGroup );
    QgsProject::instance()->layerTreeRegistryBridge()->setLayerInsertionPoint( QgsLayerTreeRegistryBridge::InsertionPoint( rootGroup, insOffset ) );
  }

  QgsVectorTileLayer *layer = KadasAppLayerHandling::addVectorTileLayer( url, baseName, !quiet, forceUpdateUriSources );

  if ( adjustInsertionPoint )
  {
    QgsProject::instance()->layerTreeRegistryBridge()->setLayerInsertionPoint( QgsLayerTreeRegistryBridge::InsertionPoint( mMainWindow->layerTreeView()->layerTreeModel()->rootGroup(), 0 ) );
  }
  return layer;
}

QgsPointCloudLayer *KadasApplication::addPointCloudLayer( const QString &uri, const QString &baseName, const QString &providerKey, bool quiet )
{
  return KadasAppLayerHandling::addPointCloudLayer( uri, baseName, providerKey, !quiet );
}

QgsTiledSceneLayer *KadasApplication::addTiledSceneLayer( const QString &uri, const QString &baseName, const QString &providerKey, bool quiet )
{
  return KadasAppLayerHandling::addTiledSceneLayer( uri, baseName, providerKey, !quiet );
}

QPair<QString, QgsAnnotationLayer *> KadasApplication::addImageItem( const QString &filename ) const
{
  const bool isSvg = filename.endsWith( QLatin1String( ".svg" ), Qt::CaseInsensitive );
  const Qgis::PictureFormat format = isSvg ? Qgis::PictureFormat::SVG : Qgis::PictureFormat::Raster;
  const KadasAnnotationLayerRegistry::StandardLayer standardLayer = isSvg ? KadasAnnotationLayerRegistry::StandardLayer::SymbolsLayer : KadasAnnotationLayerRegistry::StandardLayer::PicturesLayer;
  QgsAnnotationLayer *layer = KadasAnnotationLayerRegistry::getOrCreateAnnotationLayer( standardLayer );
  if ( KadasLayerUtils::isLocked( layer ) )
  {
    mMainWindow->messageBar()->pushMessage( KadasLayerUtils::lockedMessage( layer ), Qgis::Info, mMainWindow->messageTimeout() );
    return {};
  }

  const QString attachedPath = QgsProject::instance()->createAttachedFile( QFileInfo( filename ).fileName() );
  QFile( attachedPath ).remove();
  QFile( filename ).copy( attachedPath );
  KadasSettingsTree::settingsLastImportExportDir->setValue( QFileInfo( filename ).absolutePath() );

  const QgsCoordinateTransform canvasToLayer( mMainWindow->mapCanvas()->mapSettings().destinationCrs(), layer->crs(), QgsProject::instance()->transformContext() );
  const QgsPointXY center = canvasToLayer.transform( mMainWindow->mapCanvas()->extent().center() );
  const QgsRectangle bounds( center.x(), center.y(), center.x(), center.y() );

  auto *item = new QgsAnnotationPictureItem( format, attachedPath, bounds );
  // Stack new pictures above any existing ones in the layer so the most
  // recently added image is visually on top and is the one that gets
  // hit by a click in the same area.
  item->setZIndex( KadasPictureAnnotationController::nextPictureZIndex( layer ) );
  item->setPlacementMode( Qgis::AnnotationPlacementMode::FixedSize );
  if ( isSvg )
  {
    item->setFixedSize( QSizeF( 64, 64 ) );
    item->setFixedSizeUnit( Qgis::RenderUnit::Pixels );
  }
  else
  {
    item->setFixedSize( QSizeF( 100, 100 ) );
    item->setFixedSizeUnit( Qgis::RenderUnit::Millimeters );
  }
  // Auto-install the balloon callout (centered-on-anchor by default,
  // wedge invisible until the user drags the body) so the picture
  // behaves identically whether created via the toolbar, the controller,
  // paste, or migration. See KadasPictureAnnotationController::ensureBalloon.
  KadasPictureAnnotationController::ensureBalloon( item );
  const QString itemId = layer->addItem( item );
  return qMakePair( itemId, layer );
}

bool KadasApplication::projectNew( bool askToSave )
{
  if ( askToSave && !projectSaveDirty() )
  {
    return false;
  }

  projectClose();
  return true;
}

bool KadasApplication::projectCreateFromTemplate( const QString &templateFile, const QUrl &templateUrl )
{
  if ( !templateUrl.isEmpty() )
  {
    QNetworkRequest request = QNetworkRequest( templateUrl );
    QNetworkReply *reply = QgsNetworkAccessManager::instance()->get( request );
    QEventLoop loop;
    connect( reply, &QNetworkReply::finished, &loop, &QEventLoop::quit );
    loop.exec( QEventLoop::ExcludeUserInputEvents );
    if ( reply->error() != QNetworkReply::NoError )
    {
      KadasDebugMsgLevel( QString( "Could not read %1" ).arg( templateUrl.toString() ), 2 );
      QMessageBox::critical( mMainWindow, tr( "Error" ), tr( "Failed to read the project template." ) );
      return false;
    }
    QString projectFileName = templateUrl.fragment();

    QByteArray data = reply->readAll();
    QBuffer buf( &data );
    QuaZip zip( &buf );
    zip.open( QuaZip::mdUnzip );
    if ( !zip.setCurrentFile( projectFileName, QuaZip::csInsensitive ) )
    {
      KadasDebugMsgLevel( QString( "Could not find file %1 in archive %2" ).arg( projectFileName, templateUrl.toString() ), 2 );
      QMessageBox::critical( mMainWindow, tr( "Error" ), tr( "Failed to read the project template." ) );
      return false;
    }
    QuaZipFile zipFile( &zip );

    QFile unzipFile( mProjectTempDir->filePath( projectFileName ) );
    if ( zipFile.open( QIODevice::ReadOnly ) && unzipFile.open( QIODevice::WriteOnly ) )
    {
      unzipFile.write( zipFile.readAll() );
    }
    else
    {
      KadasDebugMsgLevel( QString( "Could not extract file %1 from archive %2 to dir %3" ).arg( projectFileName, templateUrl.toString(), mProjectTempDir->path() ), 2 );
      QMessageBox::critical( mMainWindow, tr( "Error" ), tr( "Failed to read the project template." ) );
      return false;
    }
    unzipFile.close();
    if ( projectOpen( unzipFile.fileName() ) )
    {
      QgsProject::instance()->setFileName( QString() );
      return true;
    }
  }
  else if ( !templateFile.isEmpty() && projectOpen( templateFile ) )
  {
    QgsProject::instance()->setFileName( QString() );
    return true;
  }
  return false;
}

bool KadasApplication::projectOpen( const QString &projectFile )
{
  if ( !projectSaveDirty() )
  {
    return false;
  }
  QString fileName = projectFile;
  if ( fileName.isEmpty() )
  {
    QString lastUsedDir = settingsLastProjectDir->value();
    fileName = QFileDialog::getOpenFileName( mMainWindow, tr( "Choose a KADAS Project" ), lastUsedDir, tr( "KADAS project files" ) + " (*.qgs *.qgz)" );
    if ( fileName.isEmpty() )
    {
      return false;
    }
    settingsLastProjectDir->setValue( QFileInfo( fileName ).absolutePath() );
  }

  projectClose();

  QString openFileName = fileName;
  QFileInfo finfo( fileName );
  QString autosaveFile( finfo.dir().absoluteFilePath( QString( "~%1" ).arg( finfo.fileName() ) ) );
  if ( QFile::exists( autosaveFile ) && QFileInfo( autosaveFile ).lastModified() > finfo.lastModified() )
  {
    QMessageBox::StandardButton response = QMessageBox::question( mMainWindow, tr( "Project recovery" ), tr( "A more recent automatic backup of the project exists. Open the backup instead?" ) );
    if ( response == QMessageBox::Yes )
    {
      openFileName = autosaveFile;
    }
  }

  QApplication::setOverrideCursor( Qt::WaitCursor );
  mMainWindow->mapCanvas()->freeze( true );
  bool autoSetupOnFirstLayer = mMainWindow->layerTreeMapCanvasBridge()->autoSetupOnFirstLayer();
  mMainWindow->layerTreeMapCanvasBridge()->setAutoSetupOnFirstLayer( false );

  QgsProjectDirtyBlocker dirtyBlocker( QgsProject::instance() );

  QStringList filesToAttach;
  QString migratedFileName = KadasProjectMigration::migrateProject( openFileName, filesToAttach );

  QString attachResolverId = QgsPathResolver::setPathPreprocessor( [filesToAttach]( const QString &path ) {
    if ( filesToAttach.contains( path ) )
    {
      QString attachedFile = QgsProject::instance()->createAttachedFile( QFileInfo( path ).fileName() );
      QFile( attachedFile ).remove();
      QFile( path ).copy( attachedFile );
      return attachedFile;
    }
    return path;
  } );
  bool success = QgsProject::instance()->read( migratedFileName );
  QgsPathResolver::removePathPreprocessor( attachResolverId );

  if ( success )
  {
    emit projectRead();

    if ( migratedFileName != openFileName )
    {
      mMainWindow->messageBar()->pushMessage( tr( "Project migrated" ), tr( "The project was created with an older version of KADAS and automatically migrated." ) );
      QFileInfo finfo( fileName );
      QgsProject::instance()->setFileName( QDir( finfo.path() ).absoluteFilePath( finfo.baseName() + ".qgz" ) );
      QgsProject::instance()->setDirty( true );
      updateWindowTitle();
      QFile( migratedFileName ).remove();
    }
    else if ( openFileName != fileName )
    {
      QgsProject::instance()->setFileName( fileName );
      QgsProject::instance()->setDirty( true );
      updateWindowTitle();
    }
  }

  mMainWindow->layerTreeMapCanvasBridge()->setCanvasLayers();
  mMainWindow->layerTreeMapCanvasBridge()->setAutoSetupOnFirstLayer( autoSetupOnFirstLayer );
  mMainWindow->setElevationControllerRangeFromHeightmap();
  mMainWindow->mapCanvas()->freeze( false );
  mMainWindow->mapCanvas()->refresh();
  QApplication::restoreOverrideCursor();

  if ( !success )
  {
    QMessageBox::critical( mMainWindow, tr( "Unable to open project" ), QgsProject::instance()->error() );
  }

  // Add default print templates if none are loaded
  bool haveLayouts = false;
  const QStringList attachedFileds = QgsProject::instance()->attachedFiles();
  for ( const QString &file : attachedFileds )
  {
    if ( file.endsWith( ".qpt" ) )
    {
      haveLayouts = true;
      break;
    }
  }
  if ( !haveLayouts )
  {
    addDefaultPrintTemplates();
  }

  // Ensure WGS84 ellipsoid
  QgsProject::instance()->setEllipsoid( "WGS84" );

  // Adjust current zoom to an optimal zoom resolution
  if ( !mMainWindow->mapCanvas()->zoomResolutions().isEmpty() )
  {
    double mapRes = mMainWindow->mapCanvas()->mapSettings().mapUnitsPerPixel();
    const QList<double> zoomResolutions = mMainWindow->mapCanvas()->zoomResolutions();
    for ( int i = 0, n = zoomResolutions.size() - 1; i < n; ++i )
    {
      if ( qgsDoubleNear( zoomResolutions[i], mapRes, 0.0001 ) )
      {
        // Already at optimal resolution
        break;
      }
      if ( mapRes >= zoomResolutions[i] && mapRes < zoomResolutions[i + 1] )
      {
        // Zoom in or out, whichever is closer
        if ( mapRes - zoomResolutions[i] < zoomResolutions[i + 1] - mapRes )
        {
          mMainWindow->mapCanvas()->zoomIn();
        }
        else
        {
          mMainWindow->mapCanvas()->zoomOut();
        }
        break;
      }
    }
  }

  return success;
}

void KadasApplication::projectClose()
{
  cleanupAutosave();

  emit projectWillBeClosed();

  mMainWindow->mapCanvas()->freeze( true );

  unsetMapTool();


  KadasLayoutDesignerManager::instance()->closeAllDesigners();

  // clear out any stuff from project
  mMainWindow->mapCanvas()->cancelJobs();
  mMainWindow->mapCanvas()->setLayers( QList<QgsMapLayer *>() );
  mMainWindow->mapCanvas()->clearCache();
  mMainWindow->mapCanvas()->clearExtentHistory();
  mMainWindow->mapCanvas()->freeze( false );

  onActiveLayerChanged( currentLayer() );

  mMainWindow->mapWidgetManager()->clearMapWidgets();
  mMainWindow->resetMagnification();

  QgsProject::instance()->clear();
}

bool KadasApplication::projectSaveDirty()
{
  if ( QgsProject::instance()->isDirty() )
  {
    QMessageBox::StandardButton response
      = QMessageBox::question( mMainWindow, tr( "Save Project" ), tr( "Do you want to save the current project?" ), QMessageBox::Yes | QMessageBox::Cancel | QMessageBox::No );
    if ( response == QMessageBox::Yes )
    {
      return projectSave();
    }
    else if ( response == QMessageBox::No )
    {
      cleanupAutosave();
    }
    else if ( response == QMessageBox::Cancel )
    {
      return false;
    }
  }
  return true;
}

bool KadasApplication::projectSave( const QString &fileName, bool promptFileName )
{
  if ( ( QgsProject::instance()->fileName().isNull() && fileName.isEmpty() ) || promptFileName )
  {
    QString lastUsedDir = settingsLastProjectDir->value();

    QString path = QFileDialog::getSaveFileName( mMainWindow, tr( "Choose a KADAS Project" ), lastUsedDir, tr( "Kadas project files" ) + " (*.qgz)" );
    if ( path.isEmpty() )
    {
      return false;
    }
    settingsLastProjectDir->setValue( QFileInfo( path ).absolutePath() );
    if ( !path.endsWith( ".qgz", Qt::CaseInsensitive ) )
    {
      path += ".qgz";
    }

    QgsProject::instance()->setFileName( path );
  }
  else if ( !fileName.isEmpty() )
  {
    QgsProject::instance()->setFileName( fileName );
  }

  mMainWindow->mapCanvas()->freeze( true );

  // Extract print layouts and save then as attached files
  const QList<QgsPrintLayout *> layouts = QgsProject::instance()->layoutManager()->printLayouts();
  QgsReadWriteContext context;
  context.setPathResolver( QgsProject::instance()->pathResolver() );
  for ( QgsPrintLayout *layout : layouts )
  {
    QString templateName = QgsProject::instance()->createAttachedFile( layout->name().replace( " ", "_" ) + ".qpt" );
    if ( layout->saveAsTemplate( templateName, context ) )
    {
      QgsProject::instance()->layoutManager()->removeLayout( layout );
    }
  }
  // Inject save-time QGIS-compat shadows into annotation layers (so vanilla
  // QGIS can render Kadas annotations), write, then strip them so the
  // running session keeps a pristine in-memory state.
  if ( mAnnotationProjectIntegration )
    mAnnotationProjectIntegration->prepareForSave();
  bool success = QgsProject::instance()->write();
  if ( mAnnotationProjectIntegration )
    mAnnotationProjectIntegration->stripAfterSave();

  mMainWindow->mapCanvas()->freeze( false );
  mMainWindow->mapCanvas()->refresh();

  if ( success )
  {
    mMainWindow->messageBar()->pushMessage( tr( "Project saved" ), "", Qgis::Info, mMainWindow->messageTimeout() );
    cleanupAutosave();
  }
  else
  {
    QMessageBox::critical( mMainWindow, tr( "Unable to save project %1" ).arg( QDir::toNativeSeparators( QgsProject::instance()->fileName() ) ), QgsProject::instance()->error() );
  }
  return success;
}

void KadasApplication::saveAttributeTableDocks( QDomDocument &doc )
{
  QDomElement qgisNode = doc.firstChildElement( QStringLiteral( "qgis" ) );

  // save attribute tables
  QDomElement attributeTablesElement = doc.createElement( QStringLiteral( "attributeTables" ) );

  QSet<KadasAttributeTableDialog *> storedDialogs;
  auto saveDialog = [&storedDialogs, &attributeTablesElement, &doc]( KadasAttributeTableDialog *attributeTableDialog ) {
    if ( storedDialogs.contains( attributeTableDialog ) )
      return;

    KadasDebugMsgLevel( attributeTableDialog->windowTitle(), 2 );
    const QDomElement tableElement = attributeTableDialog->writeXml( doc );
    attributeTablesElement.appendChild( tableElement );
    storedDialogs.insert( attributeTableDialog );
  };

  const QList<QWidget *> topLevelWidgets = QgsApplication::topLevelWidgets();
  for ( QWidget *widget : topLevelWidgets )
  {
    const QList<KadasAttributeTableDialog *> dialogChildren = widget->findChildren<KadasAttributeTableDialog *>();
    for ( KadasAttributeTableDialog *attributeTableDialog : dialogChildren )
    {
      saveDialog( attributeTableDialog );
    }
  }

  qgisNode.appendChild( attributeTablesElement );
}

void KadasApplication::restoreAttributeTables( const QDomDocument &doc )
{
  const QDomElement attributeTablesElement = doc.documentElement().firstChildElement( QStringLiteral( "attributeTables" ) );
  const QDomNodeList attributeTableNodes = attributeTablesElement.elementsByTagName( QStringLiteral( "attributeTable" ) );
  for ( int i = 0; i < attributeTableNodes.size(); ++i )
  {
    const QDomElement attributeTableElement = attributeTableNodes.at( i ).toElement();
    KadasAttributeTableDialog::createFromXml( attributeTableElement, mMainWindow->mapCanvas(), mMainWindow->messageBar(), mMainWindow );
  }
}

void KadasApplication::promoteAnnotationLayers()
{
  KadasAnnotationLayer::promoteAll( QgsProject::instance() );
}

void KadasApplication::addDefaultPrintTemplates()
{
  QDir printTemplatesDir( QDir( Kadas::pkgDataPath() ).absoluteFilePath( "print_templates" ) );
  for ( const QString &entry : printTemplatesDir.entryList( QStringList( "*.qpt" ), QDir::Files | QDir::NoDotAndDotDot ) )
  {
    QString attachedFile = QgsProject::instance()->createAttachedFile( entry );
    QFile( attachedFile ).remove();
    QFile( printTemplatesDir.absoluteFilePath( entry ) ).copy( attachedFile );
  }
}

void KadasApplication::saveMapAsImage()
{
  QPair<QString, QString> fileAndFilter = QgsGuiUtils::getSaveAsImageName( mMainWindow, tr( "Choose an Image File" ) );
  if ( fileAndFilter.first.isEmpty() )
  {
    return;
  }
  mMainWindow->mapCanvas()->saveAsImage( fileAndFilter.first, nullptr, fileAndFilter.second );
  mMainWindow->messageBar()->pushMessage( tr( "Map image saved to %1" ).arg( QFileInfo( fileAndFilter.first ).fileName() ), QString(), Qgis::Info, mMainWindow->messageTimeout() );
}

void KadasApplication::saveMapToClipboard()
{
  QImage image( mMainWindow->mapCanvas()->size(), QImage::Format_ARGB32 );
  image.fill( QColor( 255, 255, 255, 1 ) );
  QPainter painter( &image );
  mMainWindow->mapCanvas()->render( &painter );
  QApplication::clipboard()->setImage( image );
  mMainWindow->messageBar()->pushMessage( tr( "Map image saved to clipboard" ), QString(), Qgis::Info, mMainWindow->messageTimeout() );
}

void KadasApplication::showLayerAttributeTable( QgsMapLayer *layer )
{
  QgsVectorLayer *vlayer = qobject_cast<QgsVectorLayer *>( layer );
  if ( vlayer )
  {
    // Deletes on close
    KadasAttributeTableDialog *table
      = new KadasAttributeTableDialog( vlayer, mMainWindow->mapCanvas(), mMainWindow->messageBar(), mMainWindow, KadasAttributeTableDialog::settingsAttributeTableLocation->value() );
    table->show();
  }
}

void KadasApplication::showLayerFilter( QgsMapLayer *layer )
{
  QgsVectorLayer *vlayer = qobject_cast<QgsVectorLayer *>( layer );
  if ( !vlayer )
    return;

  // opens specific dialog for filtering layer if available, otherwise shows generic query builder
  QgsSubsetStringEditorInterface *dialog = QgsGui::subsetStringEditorProviderRegistry()->createDialog( vlayer, mMainWindow );
  if ( !dialog )
    return;

  dialog->setSubsetString( vlayer->subsetString() );
  dialog->exec();
  delete dialog;
}

void KadasApplication::showLayerProperties( QgsMapLayer *layer )
{
  if ( !layer )
    return;

  if ( layer->type() == Qgis::LayerType::Raster )
  {
    QgsRasterLayerProperties dialog( layer, mainWindow()->mapCanvas(), mMainWindow );
    // Omit some panels
    QStackedWidget *stackedWidget = dialog.findChild<QStackedWidget *>( "mOptionsStackedWidget" );
    QListWidget *optionsWidget = dialog.findChild<QListWidget *>( "mOptionsListWidget" );
    dialog.findChild<QLineEdit *>( "mSearchLineEdit" )->setHidden( true );
    QList<int> panelIndices;
    panelIndices << dialogPanelIndex( "mOptsPage_Server", stackedWidget );
    std::sort( panelIndices.begin(), panelIndices.end() );
    for ( int i = panelIndices.length() - 1; i >= 0; --i )
    {
      optionsWidget->item( panelIndices[i] )->setHidden( true );
    }

    dialog.exec();
  }
  else if ( layer->type() == Qgis::LayerType::Vector )
  {
    QgsVectorLayerProperties dialog( mainWindow()->mapCanvas(), mainWindow()->messageBar(), static_cast<QgsVectorLayer *>( layer ), mMainWindow );
    // Omit some panels
    QStackedWidget *stackedWidget = dialog.findChild<QStackedWidget *>( "mOptionsStackedWidget" );
    QListWidget *optionsWidget = dialog.findChild<QListWidget *>( "mOptionsListWidget" );
    dialog.findChild<QLineEdit *>( "mSearchLineEdit" )->setHidden( true );
    QList<int> panelIndices;
    panelIndices << dialogPanelIndex( "mOptsPage_AttributesForm", stackedWidget );
    panelIndices << dialogPanelIndex( "mOptsPage_AuxiliaryStorage", stackedWidget );
    panelIndices << dialogPanelIndex( "mOptsPage_Variables", stackedWidget );
    panelIndices << dialogPanelIndex( "mOptsPage_DataDependencies", stackedWidget );
    panelIndices << dialogPanelIndex( "mOptsPage_Server", stackedWidget );
    std::sort( panelIndices.begin(), panelIndices.end() );
    for ( int i = panelIndices.length() - 1; i >= 0; --i )
    {
      optionsWidget->item( panelIndices[i] )->setHidden( true );
    }

    for ( QgsMapLayerConfigWidgetFactory *factory : std::as_const( mMapLayerPanelFactories ) )
    {
      dialog.addPropertiesPageFactory( factory );
    }
    dialog.exec();
  }
  else if ( layer->type() == Qgis::LayerType::VectorTile )
  {
    QgsVectorTileLayerProperties dialog( static_cast<QgsVectorTileLayer *>( layer ), mainWindow()->mapCanvas(), mainWindow()->messageBar(), mMainWindow );
    dialog.exec();
  }
  else if ( qobject_cast<KadasPluginLayer *>( layer ) )
  {
    KadasPluginLayerProperties dialog( static_cast<KadasPluginLayer *>( layer ), mainWindow()->mapCanvas(), mainWindow() );
    for ( QgsMapLayerConfigWidgetFactory *factory : std::as_const( mMapLayerPanelFactories ) )
    {
      dialog.addPropertiesPageFactory( factory );
    }
    dialog.exec();
  }
}

int KadasApplication::dialogPanelIndex( const QString &name, QStackedWidget *stackedWidget )
{
  QWidget *widget = stackedWidget->findChild<QWidget *>( name );
  return stackedWidget->indexOf( widget );
}

void KadasApplication::showLayerInfo( const QgsMapLayer *layer )
{
  QString layerUrl;
  if ( layer->providerType() == "arcgismapserver" )
  {
    layerUrl = QgsDataSourceUri( layer->source() ).param( "url" );
  }
  else if ( layer->providerType() == "arcgisfeatureserver" )
  {
    layerUrl = QgsDataSourceUri( layer->source() ).param( "url" );
    int lastIndex = layerUrl.lastIndexOf( QRegularExpression( "\\/\\d+\\/{0,1}$" ) ); // Chop the layer index ../MapServer/4
    if ( lastIndex >= 0 )
    {
      layerUrl = layerUrl.left( lastIndex );
    }
  }
  else if ( layer->providerType() == "wms" )
  {
    layerUrl = QUrlQuery( layer->source() ).queryItemValue( "url" );
  }
  KadasDebugMsgLevel( QString( "GDI layer url is %1" ).arg( layerUrl ), 2 );
  if ( layerUrl.isEmpty() )
  {
    return;
  }
  QString gdiBaseUrl = KadasSettingsTree::settingsGdiBaseUrl->value();
  if ( !gdiBaseUrl.endsWith( "/" ) )
  {
    gdiBaseUrl += "/";
  }
  QUrl searchUrl( gdiBaseUrl + "sharing/rest/search?f=pjson&q=" + QUrl::toPercentEncoding( "url:" + layerUrl ) );
  KadasDebugMsgLevel( QString( "The GDI item search url is %1" ).arg( searchUrl.toString() ), 2 );
  QNetworkReply *reply = QgsNetworkAccessManager::instance()->get( QNetworkRequest( searchUrl ) );
  connect( reply, &QNetworkReply::finished, [this, gdiBaseUrl, reply] {
    QVariantMap rootMap = QJsonDocument::fromJson( reply->readAll() ).object().toVariantMap();
    QVariantList results = rootMap["results"].toList();
    if ( results.length() == 1 )
    {
      QVariantMap result = results.at( 0 ).toMap();
      QString id = result["id"].toString();
      QString metadataUrl = gdiBaseUrl + "home/item.html?id=" + id;
      KadasDebugMsgLevel( QString( "The GDI item metadata URL is %1" ).arg( metadataUrl ), 2 );
      QDesktopServices::openUrl( metadataUrl );
    }
    else
    {
      QMessageBox::information( mMainWindow, tr( "No layer info" ), tr( "No info available for this layer" ) );
    }
    reply->deleteLater();
  } );
}

void KadasApplication::showMessageLog()
{
  mMessageLogDockWidget->show();
  mMessageLogDockWidget->raise();
}

QgsMapLayer *KadasApplication::currentLayer() const
{
  return mMainWindow->layerTreeView()->currentLayer();
}

void KadasApplication::registerMapLayerPropertiesFactory( QgsMapLayerConfigWidgetFactory *factory )
{
  mMapLayerPanelFactories << factory;
}

void KadasApplication::unregisterMapLayerPropertiesFactory( QgsMapLayerConfigWidgetFactory *factory )
{
  mMapLayerPanelFactories.removeAll( factory );
}

QgsPrintLayout *KadasApplication::createNewPrintLayout( const QString &title )
{
  QString t = title;
  if ( t.isEmpty() )
  {
    t = QgsProject::instance()->layoutManager()->generateUniqueTitle( QgsMasterLayoutInterface::PrintLayout );
  }
  //create new layout object
  QgsPrintLayout *layout = new QgsPrintLayout( QgsProject::instance() );
  layout->setName( t );
  layout->initializeDefaults();
  if ( QgsProject::instance()->layoutManager()->addLayout( layout ) )
  {
    emit printLayoutAdded( layout );
    return layout;
  }
  else
  {
    return nullptr;
  }
}

bool KadasApplication::deletePrintLayout( QgsPrintLayout *layout )
{
  emit printLayoutWillBeRemoved( layout );
  return QgsProject::instance()->layoutManager()->removeLayout( layout );
}

QList<QgsPrintLayout *> KadasApplication::printLayouts() const
{
  return QgsProject::instance()->layoutManager()->printLayouts();
}

void KadasApplication::showLayoutDesigner( QgsPrintLayout *layout )
{
  KadasLayoutDesignerManager::instance()->openDesigner( layout );
}

void KadasApplication::displayMessage( const QString &message, Qgis::MessageLevel level )
{
  mMainWindow->messageBar()->pushMessage( message, level, mMainWindow->messageTimeout() );
}

void KadasApplication::projectDirtySet()
{
  updateWindowTitle();
  mAutosaveTimer.start( 5000 );
}

void KadasApplication::autosave()
{
  if ( QgsProject::instance()->isDirty() )
  {
    if ( !QgsProject::instance()->fileName().isEmpty() )
    {
      mAutosaving = true;
      mMainWindow->statusBar()->showMessage( tr( "Autosaving project..." ), 3000 );
      QString prevFilename = QgsProject::instance()->fileName();
      QFileInfo finfo( prevFilename );
      QgsProject::instance()->setFileName( finfo.dir().absoluteFilePath( QString( "~%1" ).arg( finfo.fileName() ) ) );
      QgsProject::instance()->write();
      // Immediately remove the backup created by QgsProject::write
      QFile( QgsProject::instance()->fileName() + "~" ).remove();
      QgsProject::instance()->setFileName( prevFilename );
      QgsProject::instance()->setDirty();
      mAutosaveTimer.stop(); // Stop timer triggered by projectDirtyChanged()
      mAutosaving = false;
    }
    else
    {
      mMainWindow->statusBar()->showMessage( tr( "Unsaved project from template, autosave disabled" ), 3000 );
    }
  }
}

void KadasApplication::cleanupAutosave()
{
  mAutosaveTimer.stop();
  QFileInfo finfo( QgsProject::instance()->fileName() );
  if ( finfo.exists() )
  {
    QFile( finfo.dir().absoluteFilePath( QString( "~%1" ).arg( finfo.fileName() ) ) ).remove();
  }
}

void KadasApplication::onActiveLayerChanged( QgsMapLayer *layer )
{
  if ( mBlockActiveLayerChanged )
  {
    return;
  }
  mMainWindow->mapCanvas()->setCurrentLayer( layer );
  emit activeLayerChanged( layer );
}

void KadasApplication::onFocusChanged( QWidget * /*old*/, QWidget *now )
{
  // If nothing has focus, ensure map canvas receives it
  if ( !now )
  {
    mMainWindow->mapCanvas()->setFocus();
  }
}

void KadasApplication::onMapToolChanged( QgsMapTool *newTool, QgsMapTool *oldTool )
{
  if ( oldTool )
  {
    disconnect( oldTool, &QgsMapTool::messageEmitted, this, &KadasApplication::displayMessage );
    //    disconnect( oldTool, SIGNAL( messageDiscarded() ), this, SLOT( removeMapToolMessage() ) );
    if ( dynamic_cast<KadasMapToolPan *>( oldTool ) )
    {
      disconnect( static_cast<KadasMapToolPan *>( oldTool ), &KadasMapToolPan::itemPicked, this, &KadasApplication::handleItemPicked );
      disconnect( static_cast<KadasMapToolPan *>( oldTool ), &KadasMapToolPan::contextMenuRequested, this, &KadasApplication::showCanvasContextMenu );
    }
    if ( oldTool != mMapToolPan )
    {
      // Always delete unset tool, except for pan tool
      oldTool->deleteLater();
    }
  }
  // Automatically return to pan tool if no tool is active
  if ( !newTool )
  {
    mMainWindow->mapCanvas()->setMapTool( mMapToolPan );
    return;
  }

  if ( newTool )
  {
    connect( newTool, &QgsMapTool::messageEmitted, this, &KadasApplication::displayMessage );
    if ( dynamic_cast<KadasMapToolPan *>( newTool ) )
    {
      connect( static_cast<KadasMapToolPan *>( newTool ), &KadasMapToolPan::itemPicked, this, &KadasApplication::handleItemPicked );
      connect( static_cast<KadasMapToolPan *>( newTool ), &KadasMapToolPan::contextMenuRequested, this, &KadasApplication::showCanvasContextMenu );
    }
  }
}

void KadasApplication::unsetMapToolOnSave()
{
  if ( !mAutosaving )
  {
    unsetMapTool();
  }
}

QgsMapTool *KadasApplication::paste( QgsPointXY *mapPos )
{
  QgsMapCanvas *canvas = mMainWindow->mapCanvas();
  QgsPointXY pastePos = mapPos ? *mapPos : mMainWindow->mapCanvas()->center();
  QgsCoordinateReferenceSystem mapCrs = canvas->mapSettings().destinationCrs();
  if ( KadasClipboard::instance()->hasFormat( "image/svg+xml" ) )
  {
    QgsAnnotationLayer *layer = KadasAnnotationLayerRegistry::getOrCreateAnnotationLayer( KadasAnnotationLayerRegistry::StandardLayer::SymbolsLayer );
    if ( KadasLayerUtils::isLocked( layer ) )
    {
      displayMessage( KadasLayerUtils::lockedMessage( layer ) );
      return nullptr;
    }
    const QMimeData *mimeData = QApplication::clipboard()->mimeData();
    QString filename = QgsProject::instance()->createAttachedFile( "pasted_image.svg" );
    QFile file( filename );
    if ( file.open( QIODevice::WriteOnly ) )
    {
      file.write( mimeData->data( "image/svg+xml" ) );
      file.close();
      const QgsCoordinateTransform mapToLayer( mapCrs, layer->crs(), QgsProject::instance()->transformContext() );
      const QgsPointXY layerPos = mapToLayer.transform( pastePos );
      auto *item = new QgsAnnotationPictureItem( Qgis::PictureFormat::SVG, filename, QgsRectangle( layerPos.x(), layerPos.y(), layerPos.x(), layerPos.y() ) );
      item->setZIndex( KadasPictureAnnotationController::nextPictureZIndex( layer ) );
      item->setPlacementMode( Qgis::AnnotationPlacementMode::FixedSize );
      item->setFixedSize( QSizeF( 64, 64 ) );
      item->setFixedSizeUnit( Qgis::RenderUnit::Pixels );
      KadasPictureAnnotationController::ensureBalloon( item );
      const QString itemId = layer->addItem( item );
      return new KadasMapToolEditAnnotationItem( canvas, layer, itemId );
    }
  }
  else
  {
    const QMimeData *mimeData = KadasClipboard::instance()->mimeData();
    if ( mimeData && mimeData->hasImage() )
    {
      QImage image;
#ifdef Q_OS_MAC
      // Read the clipboard image natively (see KadasClipboardUtils). Qt's
      // QMimeData::imageData() makes the Cocoa pasteboard transcode the image
      // via Apple's ImageIO, which crashes (SIGBUS) on some screenshots.
      image = KadasClipboardUtils::imageFromClipboard();
      if ( image.isNull() )
#endif
        image = qvariant_cast<QImage>( mimeData->imageData() );
      if ( image.isNull() )
        return nullptr;
      QgsAnnotationLayer *layer = KadasAnnotationLayerRegistry::getOrCreateAnnotationLayer( KadasAnnotationLayerRegistry::StandardLayer::PicturesLayer );
      if ( KadasLayerUtils::isLocked( layer ) )
      {
        displayMessage( KadasLayerUtils::lockedMessage( layer ) );
        return nullptr;
      }
      QString filename = QgsProject::instance()->createAttachedFile( "pasted_image.png" );
      image.save( filename );
      const QgsCoordinateTransform mapToLayer( mapCrs, layer->crs(), QgsProject::instance()->transformContext() );
      const QgsPointXY layerPos = mapToLayer.transform( pastePos );
      auto *item = new QgsAnnotationPictureItem( Qgis::PictureFormat::Raster, filename, QgsRectangle( layerPos.x(), layerPos.y(), layerPos.x(), layerPos.y() ) );
      item->setZIndex( KadasPictureAnnotationController::nextPictureZIndex( layer ) );
      item->setPlacementMode( Qgis::AnnotationPlacementMode::FixedSize );
      item->setFixedSize( QSizeF( 100, 100 ) );
      item->setFixedSizeUnit( Qgis::RenderUnit::Millimeters );
      KadasPictureAnnotationController::ensureBalloon( item );
      const QString itemId = layer->addItem( item );
      return new KadasMapToolEditAnnotationItem( canvas, layer, itemId );
    }
  }
  return nullptr;
}

void KadasApplication::unsetMapTool()
{
  if ( mMainWindow->mapCanvas()->mapTool() != mMapToolPan )
  {
    mMainWindow->mapCanvas()->unsetMapTool( mMainWindow->mapCanvas()->mapTool() );
  }
}

void KadasApplication::initAfterExec()
{
  // Update plugins
  mainWindow()->pluginManager()->loadPlugins();
  mainWindow()->pluginManager()->installMandatoryPlugins();
  mainWindow()->pluginManager()->updateAllPlugins();
}

void KadasApplication::extentChanged()
{
  // allow symbols in the legend update their preview if they use map units
  const QgsMapCanvas *mapCanvas = mMainWindow->mapCanvas();
  mMainWindow->layerTreeView()->layerTreeModel()->setLegendMapViewData( mapCanvas->mapUnitsPerPixel(), static_cast<int>( std::round( mapCanvas->mapSettings().outputDpi() ) ), mapCanvas->scale() );
}

void KadasApplication::editParametricAnnotationLayer( QgsAnnotationLayer *layer )
{
  QgsMapTool *tool = nullptr;
  if ( dynamic_cast<KadasBullseyeLayer *>( layer ) )
  {
    tool = new KadasMapToolBullseye( mMainWindow->mapCanvas(), mMainWindow->layerTreeView(), layer );
  }
  else if ( dynamic_cast<KadasGuideGridLayer *>( layer ) )
  {
    tool = new KadasMapToolGuideGrid( mMainWindow->mapCanvas(), mMainWindow->layerTreeView(), layer );
  }
  if ( tool )
  {
    mMainWindow->mapCanvas()->setMapTool( tool );
  }
}

void KadasApplication::handleItemPicked( const KadasFeaturePicker::PickResult &result )
{
  if ( !result.annotationLayer )
  {
    return;
  }
  if ( KadasLayerUtils::isLocked( result.annotationLayer ) )
  {
    displayMessage( KadasLayerUtils::lockedMessage( result.annotationLayer ) );
    return;
  }
  if ( result.annotationItemId.isEmpty() )
  {
    // Layer-level pick: parametric layer (bullseye / guide grid), edited
    // atomically via its dedicated config tool.
    editParametricAnnotationLayer( result.annotationLayer );
  }
  else
  {
    QgsMapTool *tool = new KadasMapToolEditAnnotationItem( mMainWindow->mapCanvas(), result.annotationLayer, result.annotationItemId );
    mMainWindow->mapCanvas()->setMapTool( tool );
  }
}

void KadasApplication::showCanvasContextMenu( const QPoint &screenPos, const QgsPointXY &mapPos )
{
  KadasCanvasContextMenu( mMainWindow->mapCanvas(), mapPos ).exec( mMainWindow->mapCanvas()->mapToGlobal( screenPos ) );
}

void KadasApplication::updateWindowTitle()
{
  QString fileName = QFileInfo( QgsProject::instance()->fileName() ).baseName();
  if ( fileName.isEmpty() )
  {
    fileName = tr( "<New Project>" );
  }
  QString modified;
  if ( QgsProject::instance()->isDirty() )
  {
    modified = " *";
  }
  QString online = KadasSettingsTree::settingsIsOffline->value() ? tr( "Offline" ) : tr( "Online" );
  QString title = QString( "%1%2 - %3 [%4]" ).arg( fileName, modified, Kadas::KADAS_FULL_RELEASE_NAME, online );
  mMainWindow->setWindowTitle( title );
}

void KadasApplication::cleanup()
{
  if ( mPythonIntegration )
  {
    mPythonIntegration->unloadAllPlugins();
  }
}

QString KadasApplication::migrateDatasource( const QString &path ) const
{
  if ( path.isEmpty() )
  {
    return path;
  }

  static DataSourceMigrations dataSourceMap = dataSourceMigrationMap();

  // Try as file
  QString normPath = path.toLower().replace( "\\", "/" );
  auto it = dataSourceMap.files.find( normPath );
  if ( it != dataSourceMap.files.end() )
  {
    return it.value();
  }

  // Try as wms/wmts
  QUrlQuery query( path );
  if ( !query.isEmpty() )
  {
    QString url = query.queryItemValue( "url" );
    QString layers = query.queryItemValue( "layers" );
    auto itUrl = dataSourceMap.wms.find( url );
    if ( itUrl != dataSourceMap.wms.end() )
    {
      auto itId = itUrl.value().find( layers );
      if ( itId != itUrl.value().end() )
      {
        QUrlQuery newParams( itId.value().first );
        const auto wmsKeyVals = newParams.queryItems();
        for ( const auto &keyVal : wmsKeyVals )
        {
          query.removeAllQueryItems( keyVal.first );
          query.addQueryItem( keyVal.first, keyVal.second );
        }
        for ( const QString &delParam : itId.value().second.split( "," ) )
        {
          query.removeAllQueryItems( delParam );
        }
        return query.toString();
      }
    }
  }

  // Try as ams
  QgsDataSourceUri uri( path );
  if ( uri.hasParam( "url" ) )
  {
    auto it = dataSourceMap.ams.find( uri.param( "url" ) );
    if ( it != dataSourceMap.ams.end() )
    {
      QUrlQuery newParams( it.value() );
      const auto amsKeyVals = newParams.queryItems();
      for ( const auto &keyVal : amsKeyVals )
      {
        uri.removeParam( keyVal.first );
        uri.setParam( keyVal.first, keyVal.second );
      }
      return uri.uri();
    }
  }

  // Perform string replacements
  QString newPath = path;
  for ( const QPair<QString, QString> &entry : std::as_const( dataSourceMap.strings ) )
  {
    newPath.replace( entry.first, entry.second, Qt::CaseInsensitive );
  }

  // Return unchanged
  return newPath;
}

KadasApplication::DataSourceMigrations KadasApplication::dataSourceMigrationMap() const
{
  DataSourceMigrations dataSourceMigrations;
  QString migrationsFilename = qgetenv( "KADAS_DATASOURCE_MIGRATIONS" );
  if ( migrationsFilename.isEmpty() )
  {
    migrationsFilename = "datasource_migrations.json";
  }
  QFile migrationsFile( QDir( Kadas::pkgDataPath() ).absoluteFilePath( migrationsFilename ) );
  if ( migrationsFile.open( QIODevice::ReadOnly ) )
  {
    QJsonDocument doc = QJsonDocument::fromJson( migrationsFile.readAll() );
    const QJsonObject root = doc.object();

    QJsonArray fileEntries = root.value( "files" ).toArray();
    for ( int i = 0, n = fileEntries.size(); i < n; ++i )
    {
      QJsonObject entry = fileEntries.at( i ).toObject();
      dataSourceMigrations.files.insert( entry.value( "old" ).toString(), entry.value( "new" ).toString() );
    }

    QJsonArray wmsEntries = root.value( "wms" ).toArray();
    for ( int i = 0, n = wmsEntries.size(); i < n; ++i )
    {
      QJsonObject entry = wmsEntries.at( i ).toObject();
      QString old_url = entry.value( "old_url" ).toString();
      QString old_ident = entry.value( "old_ident" ).toString();
      QString new_params = entry.value( "new_params" ).toString();
      QString del_params = entry.value( "del_params" ).toString();
      auto it = dataSourceMigrations.wms.find( old_url );
      if ( it == dataSourceMigrations.wms.end() )
      {
        it = dataSourceMigrations.wms.insert( old_url, QMap<QString, QPair<QString, QString>>() );
      }
      it.value()[old_ident] = qMakePair( new_params, del_params );
    }

    QJsonArray amsEntries = root.value( "ams" ).toArray();
    for ( int i = 0, n = amsEntries.size(); i < n; ++i )
    {
      QJsonObject entry = amsEntries.at( i ).toObject();
      dataSourceMigrations.ams.insert( entry.value( "old_url" ).toString(), entry.value( "new_params" ).toString() );
    }

    QJsonArray stringEntries = root.value( "strings" ).toArray();
    for ( int i = 0, n = stringEntries.size(); i < n; ++i )
    {
      QJsonObject entry = stringEntries.at( i ).toObject();
      dataSourceMigrations.strings.append( qMakePair( entry.value( "old" ).toString(), entry.value( "new" ).toString() ) );
    }
  }
  return dataSourceMigrations;
}

void KadasApplication::loadPythonSupport()
{
  //KadasDebugMsgLevel("Python support library's instance() symbol resolved.", 2 );
  mPythonIntegration = new KadasPythonIntegration( this );
  mPythonIntegration->initPython( mPythonInterface, true );
  if ( !mPythonIntegration->isEnabled() )
  {
    mMainWindow->messageBar()->pushCritical( tr( "Python unavailable" ), tr( "Failed to load python support" ) );
  }
  else
  {
    QgsPythonRunner::setInstance( new KadasPythonRunner( mPythonIntegration ) );
    mPythonIntegration->restorePlugins();
  }
}

void KadasApplication::showPythonConsole()
{
  mPythonIntegration->showConsole();
}

void KadasApplication::showNetworkLogger()
{
  if ( mNetworkLoggerDockWidget == nullptr )
  {
    mNetworkLoggerDockWidget = new KadasDeveloperToolsDockWidget( mNetworkLogger, mMainWindow );
    mMainWindow->addDockWidget( Qt::RightDockWidgetArea, mNetworkLoggerDockWidget );
  }

  if ( mNetworkLoggerDockWidget->isVisible() )
  {
    mNetworkLoggerDockWidget->close();
  }
  else
  {
    mNetworkLoggerDockWidget->show();
  }
}

void KadasApplication::setNetworkLoggingEnabled( bool enabled )
{
  mNetworkLogger->enableLogging( enabled );
}

QgsMessageOutput *KadasApplication::messageOutputViewer()
{
  if ( QThread::currentThread() == kApp->thread() )
  {
    return new QgsMessageViewer( kApp->mainWindow() );
  }
  else
  {
    return new QgsMessageOutputConsole();
  }
}


void KadasApplication::preprocessNetworkRequest( QNetworkRequest *request )
{
  // HTTP/2 workaround for QTBUG-146829 ("QNAM must fall back to HTTP/1 (from
  // HTTP/2) to perform NTLM handshake", split off from QTBUG-143926): QNAM
  // hangs on IWA/Negotiate-protected endpoints when the server negotiates
  // HTTP/2 via ALPN — the 401 challenge is received but the
  // authenticationRequired retry loop never fires and the reply never emits
  // finished. Forcing HTTP/1.1 restores the Qt 5 behaviour (transparent
  // SSPI/SSO on Windows). Drop this once QTBUG-146829 is fixed in our Qt build.
  // https://qt-project.atlassian.net/browse/QTBUG-146829
  if ( settingsDisableHttp2->value() )
  {
    request->setAttribute( QNetworkRequest::Http2AllowedAttribute, false );
  }

  if ( !settingsInjectAuthToken->value() )
  {
    return;
  }
  QgsNetworkAccessManager *nam = QgsNetworkAccessManager::instance();

  QUrl url = request->url();
  QUrlQuery query( url );
  if ( query.hasQueryItem( "token" ) )
  {
    return;
  }
  // Extract the token from the esri_auth cookie, if such cookie exists in the pool
  const QList<QNetworkCookie> cookies = nam->cookieJar()->cookiesForUrl( request->url() );
  for ( const QNetworkCookie &cookie : cookies )
  {
    QByteArray data = QUrl::fromPercentEncoding( cookie.toRawForm() ).toLocal8Bit();
    if ( data.startsWith( "agstoken=" ) )
    {
      QRegularExpression tokenRe( "\"token\":\\s*\"([A-Za-z0-9-_\\.]+)\"" );
      QRegularExpressionMatch tokenMatch = tokenRe.match( QString( data ) );
      if ( tokenMatch.hasMatch() )
      {
        query.addQueryItem( "token", tokenMatch.captured( 1 ) );
        url.setQuery( query );
        request->setUrl( url );
        KadasDebugMsgLevel( QString( "preprocessNetworkRequest: url altered to %1" ).arg( KadasCatalogProvider::redactedUrl( url ) ), 2 );
        break;
      }
    }
  }
}

int KadasApplication::computeLayerGroupInsertionOffset( QgsLayerTreeGroup *group ) const
{
  // Insert above the topmost data layer or group, i.e. below the item,
  // annotation and grid layers drawn over the data. Without any, append at
  // the bottom so that these overlays stay on top.
  const QList<QgsLayerTreeNode *> children = group->children();
  for ( int i = 0, n = children.size(); i < n; ++i )
  {
    QgsLayerTreeNode *node = children[i];
    if ( QgsLayerTree::isGroup( node ) )
    {
      return i;
    }
    if ( QgsLayerTree::isLayer( node ) )
    {
      const QgsMapLayer *layer = QgsLayerTree::toLayer( node )->layer();
      if ( layer && layer->type() != Qgis::LayerType::Plugin && layer->type() != Qgis::LayerType::Annotation )
      {
        return i;
      }
    }
  }
  return children.size();
}

QgsLayerTreeRegistryBridge::InsertionPoint KadasApplication::layerTreeInsertionPoint() const
{
  // defaults
  QgsLayerTreeGroup *insertGroup = mMainWindow->layerTreeView()->layerTreeModel()->rootGroup();
  QModelIndex current = mMainWindow->layerTreeView()->currentIndex();

  int index = 0;

  if ( current.isValid() )
  {
    index = current.row();

    QgsLayerTreeNode *currentNode = mMainWindow->layerTreeView()->currentNode();
    if ( currentNode )
    {
      // if the insertion point is actually a group, insert new layers into the group
      if ( QgsLayerTree::isGroup( currentNode ) )
      {
        // if the group is embedded go to the first non-embedded group, at worst the top level item
        QgsLayerTreeGroup *insertGroup = QgsLayerTreeUtils::firstGroupWithoutCustomProperty( QgsLayerTree::toGroup( currentNode ), QStringLiteral( "embedded" ) );

        return QgsLayerTreeRegistryBridge::InsertionPoint( insertGroup, 0 );
      }

      // otherwise just set the insertion point in front of the current node
      QgsLayerTreeNode *parentNode = currentNode->parent();
      if ( QgsLayerTree::isGroup( parentNode ) )
      {
        // if the group is embedded go to the first non-embedded group, at worst the top level item
        QgsLayerTreeGroup *parentGroup = QgsLayerTree::toGroup( parentNode );
        insertGroup = QgsLayerTreeUtils::firstGroupWithoutCustomProperty( parentGroup, QStringLiteral( "embedded" ) );
        if ( parentGroup != insertGroup )
          index = 0;
      }
    }
  }
  return QgsLayerTreeRegistryBridge::InsertionPoint( insertGroup, index );
}

bool KadasApplication::askUserForDatumTransform( const QgsCoordinateReferenceSystem &sourceCrs, const QgsCoordinateReferenceSystem &destinationCrs, const QgsMapLayer *layer )
{
  Q_ASSERT( qApp->thread() == QThread::currentThread() );

  QString title;
  if ( layer )
  {
    // try to make a user-friendly (short!) identifier for the layer
    QString layerIdentifier;
    if ( !layer->name().isEmpty() )
    {
      layerIdentifier = layer->name();
    }
    else
    {
      const QVariantMap parts = QgsProviderRegistry::instance()->decodeUri( layer->providerType(), layer->source() );
      if ( parts.contains( QStringLiteral( "path" ) ) )
      {
        const QFileInfo fi( parts.value( QStringLiteral( "path" ) ).toString() );
        layerIdentifier = fi.fileName();
      }
      else if ( layer->dataProvider() )
      {
        const QgsDataSourceUri uri( layer->source() );
        layerIdentifier = uri.table();
      }
    }
    if ( !layerIdentifier.isEmpty() )
      title = tr( "Select Transformation for %1" ).arg( layerIdentifier );
  }

  return QgsDatumTransformDialog::run( sourceCrs, destinationCrs, mMainWindow, mMainWindow->mapCanvas(), title );
}

bool KadasApplication::checkTasksDependOnProject()
{
  QSet<QString> activeTaskDescriptions;
  QMap<QString, QgsMapLayer *> layers = QgsProject::instance()->mapLayers();
  QMap<QString, QgsMapLayer *>::const_iterator layerIt = layers.constBegin();

  for ( ; layerIt != layers.constEnd(); ++layerIt )
  {
    QList<QgsTask *> tasks = QgsApplication::taskManager()->tasksDependentOnLayer( layerIt.value() );
    if ( !tasks.isEmpty() )
    {
      const auto constTasks = tasks;
      for ( QgsTask *task : constTasks )
      {
        activeTaskDescriptions.insert( tr( " • %1" ).arg( task->description() ) );
      }
    }
  }

  if ( !activeTaskDescriptions.isEmpty() )
  {
    QMessageBox::warning(
      mMainWindow,
      tr( "Active Tasks" ),
      tr( "The following tasks are currently running which depend on layers in this project:\n\n%1\n\nPlease cancel these tasks and retry." )
        .arg( qgis::setToList( activeTaskDescriptions ).join( QLatin1Char( '\n' ) ) )
    );
    return true;
  }
  return false;
}

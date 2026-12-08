/***************************************************************************
    kadasmainwindow.cpp
    -------------------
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

#include <QDrag>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QImageReader>
#include <QActionGroup>
#include <QMenu>
#include <QMessageBox>
#include <QMimeData>
#include <QRegularExpression>
#include <QShortcut>
#include <QSplitter>
#include <QToolButton>
#include <QUrlQuery>

#include <gdal.h>

#include <qgis/qgsgui.h>
#include <qgis/qgsblockingnetworkrequest.h>
#include <qgis/qgsdoublespinbox.h>
#include <qgis/qgsfloatingwidget.h>
#include <qgis/qgslayertree.h>
#include <qgis/qgslayertreemodel.h>
#include <qgis/qgslayertreemapcanvasbridge.h>
#include <qgis/qgslayertreeregistrybridge.h>
#include <qgis/qgslayertreeviewdefaultactions.h>
#include <qgis/qgslocator.h>
#include <qgis/qgslocatorwidget.h>
#include <qgis/qgsmaptool.h>
#include <qgis/qgsmaplayertemporalproperties.h>
#include <qgis/qgsmessagebar.h>
#include <qgis/qgsmimedatautils.h>
#include <qgis/qgsnetworkaccessmanager.h>
#include <qgis/qgsproject.h>
#include <qgis/qgsrasterlayer.h>
#include <qgis/qgsscalecombobox.h>
#include <qgis/qgssourceselectproviderregistry.h>
#include <qgis/qgssourceselectprovider.h>
#include <qgis/qgsvectortilelayer.h>
#include <qgis/qgselevationcontrollerwidget.h>
#include <qgis/qgselevationutils.h>
#include <qgis/qgsmathutils.h>
#include <qgis/qgsrasterlayerelevationproperties.h>

#include "external/qgis/app/qgslayertreeviewnonremovableindicator.h"

#include "kadas/core/kadas.h"
#include "kadas/core/kadassettingstree.h"
#include "kadas/core/kadaslogger.h"
#include "kadas/gui/kadascataloglayersource.h"
#include "kadas/gui/kadascatalogpreview.h"
#include "kadas/gui/kadasclipboard.h"
#include "kadas/gui/kadascoordinatedisplayer.h"
#include "kadas/gui/kadascrsselection.h"
#include "kadas/gui/kadassnapping.h"
#include "kadas/gui/kadassidepanelhost.h"
#include "kadas/gui/annotationitems/kadasannotationcontrollerregistry.h"
#include "kadas/gui/annotationitems/kadasannotationitemcontroller.h"
#include "kadas/gui/annotationitems/kadasannotationlayerregistry.h"
#include "kadas/gui/annotationitems/kadaspinannotationitem.h"
#include "kadas/gui/maptools/kadasmaptooleditannotationitem.h"
#include "kadas/gui/kadasprojecttemplateselectiondialog.h"
#include "kadas/gui/kadasmapwidget.h"

#include "kadas/gui/catalog/kadasarcgisrestcatalogprovider.h"
#include "kadas/gui/catalog/kadasgeoadminrestcatalogprovider.h"
#include "kadas/gui/catalog/kadasvbscatalogprovider.h"
#include "kadas/gui/catalog/kadasarcgisportalcatalogprovider.h"

#include "kadas/gui/maptools/kadasmaptooldeleteitems.h"
#include "kadas/gui/maptools/kadasmaptoolheightprofile.h"
#include "kadas/gui/maptools/kadasmaptoolhillshade.h"
#include "kadas/gui/maptools/kadasmaptoolmeasure.h"
#include "kadas/gui/maptools/kadasmaptoolslope.h"
#include "kadas/gui/maptools/kadasmaptoolviewshed.h"
#include "kadas/gui/maptools/kadasmaptoolminmax.h"

#include "kadas/gui/search/kadasalternategotolocatorfilter.h"
#include "kadas/gui/search/kadaslocaldatasearchprovider.h"
#include "kadas/gui/search/kadaslocationsearchprovider.h"
#include "kadas/gui/search/kadasmapserverfindsearchprovider.h"
#include "kadas/gui/search/kadaspinsearchprovider.h"
#include "kadas/gui/search/kadasremotedatasearchprovider.h"
#include "kadas/gui/search/kadasworldlocationsearchprovider.h"

#include "kadasapplayerhandling.h"
#include "kadasapplication.h"
#include "kadasbookmarksmenu.h"
#include "kadashelpviewer.h"
#include "kadasgpsintegration.h"
#include "kadasgpxintegration.h"
#include "kadaslayertreeviewmenuprovider.h"
#include "kadaslayertreeviewtemporalindicator.h"
#include "kadasmainwindow.h"
#include "kadasmapwidgetmanager.h"
#include "kadasnewspopup.h"
#include "kadasfeedback.h"
#include "kadastemporalcontroller.h"
#include "kadaspluginmanager.h"
#include "kadaspythonintegration.h"
#include "kadas3dintegration.h"
#include "kadasannotationintegration.h"
#include "kadasribbonsplitbutton.h"
#include "kadasstatusbar.h"
#include "auth/kadasportalauth.h"
#include "bullseye/kadasmaptoolbullseye.h"
#include "guidegrid/kadasmaptoolguidegrid.h"
#include "iamauth/kadasiamauth.h"
#include "kml/kadaskmlintegration.h"
#include "mapgrid/kadasmaptoolmapgrid.h"
#include "milx/kadasmilxintegration.h"


// The panel has two remembered widths, one per catalog state, so that showing
// the catalog widens the panel instead of squeezing the layer tree.
static const QgsSettingsEntryInteger sSettingsLayersWidgetWidth(
  QStringLiteral( "layers-widget-width" ), KadasSettingsTree::sTreeKadas, 200, QStringLiteral( "Width of the layers side panel with the catalog hidden." )
);
static const QgsSettingsEntryInteger sSettingsLayersWidgetWidthWithCatalog(
  QStringLiteral( "layers-widget-width-with-catalog" ), KadasSettingsTree::sTreeKadas, 560, QStringLiteral( "Width of the layers side panel with the catalog shown." )
);
static const QgsSettingsEntryInteger sSettingsCatalogColumnWidth(
  QStringLiteral( "layers-widget-catalog-width" ), KadasSettingsTree::sTreeKadas, 280, QStringLiteral( "Width of the catalog column within the layers side panel." )
);
static const QgsSettingsEntryBool sSettingsShowCatalog(
  QStringLiteral( "layers-widget-show-catalog" ), KadasSettingsTree::sTreeKadas, false, QStringLiteral( "Whether the catalog is shown next to the layer tree." )
);

//! How far from the layers panel border a press still starts a resize, in pixels.
static const int sLayersResizeGrabTolerance = 6;

//! Absolute bounds for the layers panel width, wide enough for both trees side by side.
static const int sLayersWidgetMinWidth = 10;
static const int sLayersWidgetMaxWidth = 1200;

//! Map canvas width kept free when the panel width is chosen interactively.
static const int sMapCanvasMinWidth = 320;

//! Minimum width of either column of the layers panel, matching the .ui minimums.
static const int sLayersColumnMinWidth = 120;

static bool clipboardHasPastableContent()
{
  // Paste only handles raster images and SVG (see KadasApplication::paste),
  // so enable the action solely for those - not for plain text or other data.
  const QMimeData *mimeData = KadasClipboard::instance()->mimeData();
  return mimeData && ( mimeData->hasImage() || mimeData->hasFormat( "image/svg+xml" ) );
}

KadasMainWindow::KadasMainWindow()
{
  KadasWindowBase::setupUi( this );

  // Wrap the map canvas in a horizontal layout so that reflow side panels
  // (which push the canvas rather than overlay it) can be docked beside it.
  verticalLayoutCentralWidget->removeWidget( mMapCanvas );
  QHBoxLayout *canvasRow = new QHBoxLayout();
  canvasRow->setContentsMargins( 0, 0, 0, 0 );
  canvasRow->setSpacing( 0 );
  mLeftPanelHost = new KadasSidePanelHost( KadasSidePanelHost::Edge::Left );
  mLeftPanelHost->setMapCanvas( mMapCanvas );
  canvasRow->addWidget( mLeftPanelHost, 0 );
  canvasRow->addWidget( mMapCanvas, 1 );
  mRightPanelHost = new KadasSidePanelHost( KadasSidePanelHost::Edge::Right );
  mRightPanelHost->setMapCanvas( mMapCanvas );
  canvasRow->addWidget( mRightPanelHost, 0 );
  verticalLayoutCentralWidget->insertLayout( 0, canvasRow );
}

KadasMainWindow::~KadasMainWindow()
{
  // Delete these explicitly since they access kApp->mainWindow in their destructor
  delete mGpxIntegration;
  delete mKmlIntegration;
  delete mMilxIntegration;
  delete mHelpViewer;
  delete mKadasTemporalController;
}

void KadasMainWindow::init()
{
  // Split from constructor since certain calls may require kApp->mainWindow() to return a constructed instance

  QWidget *topWidget = new QWidget();
  KadasTopWidget::setupUi( topWidget );
  setMenuWidget( topWidget );

  mStatusBar = new KadasStatusBar();
  statusBar()->addPermanentWidget( mStatusBar, 0 );

  mMapCanvas->setFlags( Qgis::MapCanvasFlag::ShowMainAnnotationLayer );
  mMapCanvas->setCanvasColor( Qt::transparent );
  mMapCanvas->enableAntiAliasing( QgsSettings().value( "/kadas/mapAntialiasing", true ).toBool() );
  mMapCanvas->enableMapTileRendering( QgsSettings().value( "/kadas/mapTileRendering", true ).toBool() );
  mMapCanvas->setMapUpdateInterval( QgsSettings().value( "/kadas/mapUpdateInterval", 500 ).toInt() );
  mMapCanvas->setCachingEnabled( QgsSettings().value( "kadas/enableRenderCaching", true ).toBool() );
  mMapCanvas->setParallelRenderingEnabled( QgsSettings().value( "kadas/parallelRendering", true ).toBool() );
  mMapCanvas->setPreviewJobsEnabled( true );

  mLayerTreeCanvasBridge = new QgsLayerTreeMapCanvasBridge( QgsProject::instance()->layerTreeRoot(), mMapCanvas, this );

  mProjectTemplateDialog = new KadasProjectTemplateSelectionDialog( this );
  connect( mProjectTemplateDialog, &KadasProjectTemplateSelectionDialog::templateSelected, kApp, &KadasApplication::projectCreateFromTemplate );

  mGpsIntegration = new KadasGpsIntegration( this, mStatusBar->gpsButton(), mActionEnableGPS, mActionMoveWithGPS );
  mMapWidgetManager = new KadasMapWidgetManager( mMapCanvas, this );

  QgsLocatorWidget *lw = new QgsLocatorWidget( mMapCanvas );
  lw->setPlaceholderText( tr( "Search for Places, Coordinates, Adresses, ..." ) );
  lw->setResultContainerAnchors( QgsFloatingWidget::AnchorPoint::TopLeft, QgsFloatingWidget::AnchorPoint::BottomLeft );
  lw->findChild<QgsFilterLineEdit *>()->setFixedHeight( 40 );
  mLocatorLayout->insertWidget( 0, lw );

  mLayersWidget->setVisible( false );

  // The layer tree and the catalog live side by side in the panel; the catalog
  // button shows or hides the catalog column.
  const bool showCatalog = sSettingsShowCatalog.value();
  mGeodataPage->setVisible( showCatalog );
  mGeodataTabButton->setChecked( showCatalog );
  setLayersWidgetWidth( layersWidgetWidthSetting()->value() );
  applyCatalogColumnWidth();
  connect( mGeodataTabButton, &QAbstractButton::toggled, this, &KadasMainWindow::setCatalogVisible );
  connect( mLayersSplitter, &QSplitter::splitterMoved, this, [this] { sSettingsCatalogColumnWidth.setValue( mLayersSplitter->sizes().last() ); } );
  QShortcut *layerTreeShortcut = new QShortcut( QKeySequence( Qt::CTRL | Qt::Key_L ), this );
  connect( layerTreeShortcut, &QShortcut::activated, this, &KadasMainWindow::toggleLayerTree );

  // The MilX integration enables the tab, if connection to the MilX server succeeds
  mRibbonWidget->setTabEnabled( mRibbonWidget->indexOf( mMssTab ), false );

  mLanguageCombo->addItem( tr( "System language" ), "" );
  mLanguageCombo->addItem( "English", "en" );
  mLanguageCombo->addItem( "Deutsch", "de" );
  mLanguageCombo->addItem( QString( "Fran%1ais" ).arg( QChar( 0x00E7 ) ), "fr" );
  mLanguageCombo->addItem( "Italiano", "it" );
  bool customLocale = QgsSettings().value( "/locale/overrideFlag", false ).toBool();
  if ( !customLocale )
  {
    mLanguageCombo->setCurrentIndex( 0 );
  }
  else
  {
    QString userLocale = QgsSettings().value( "/locale/userLocale", "" ).toString();
    int idx = mLanguageCombo->findData( userLocale.left( 2 ).toLower() );
    mLanguageCombo->setCurrentIndex( std::max( 0, idx ) );
  }
  connect( mLanguageCombo, qOverload<int>( &QComboBox::currentIndexChanged ), this, &KadasMainWindow::onLanguageChanged );

  mCheckboxIgnoreSystemScaling->setChecked( QgsSettings().value( "/kadas/ignore_dpi_scale", false ).toBool() );
  connect( mCheckboxIgnoreSystemScaling, &QCheckBox::toggled, this, &KadasMainWindow::toggleIgnoreDpiScale );

  mSpinBoxDecimalPlaces->setValue( QgsSettings().value( "/kadas/measure_decimals", "2" ).toInt() );
  connect( mSpinBoxDecimalPlaces, qOverload<int>( &QSpinBox::valueChanged ), this, &KadasMainWindow::onDecimalPlacesChanged );

  mSnappingButton->setChecked( KadasSnapping::enabled() );
  connect( mSnappingButton, &QAbstractButton::toggled, this, &KadasMainWindow::onSnappingChanged );
  mSnappingToleranceSpin->setValue( KadasSnapping::tolerancePixels() );
  connect( mSnappingToleranceSpin, qOverload<int>( &QSpinBox::valueChanged ), this, &KadasMainWindow::onSnappingToleranceChanged );

  mInfoBar = new QgsMessageBar( mMapCanvas );
  mInfoBar->setSizePolicy( QSizePolicy::Fixed, QSizePolicy::Minimum );

  mLoadingLabel->adjustSize();
  mLoadingLabel->hide();
  mLoadingTimer.setSingleShot( true );
  mLoadingTimer.setInterval( 500 );

  QMenu *openLayerMenu = new QMenu( this );
  openLayerMenu->addAction( tr( "Add vector layer" ), this, [this] { showSourceSelectDialog( "ogr" ); } );
  openLayerMenu->addAction( tr( "Add raster layer" ), this, [this] { showSourceSelectDialog( "gdal" ); } );
  openLayerMenu->addAction( tr( "Add CSV layer" ), this, [this] { showSourceSelectDialog( "delimitedtext" ); } );
  mOpenLayerButton->setMenu( openLayerMenu );

  QMenu *addServiceMenu = new QMenu( this );
  addServiceMenu->addAction( tr( "Add WMS layer" ), this, [this] { showSourceSelectDialog( "wms" ); } );
  addServiceMenu->addAction( tr( "Add WFS layer" ), this, [this] { showSourceSelectDialog( "WFS" ); } );
  addServiceMenu->addAction( tr( "Add WCS layer" ), this, [this] { showSourceSelectDialog( "wcs" ); } );
  addServiceMenu->addAction( tr( "Add vector tile layer" ), this, [this] { showSourceSelectDialog( "vectortile" ); } );
  addServiceMenu->addAction( tr( "Add XYZ layer" ), this, [this] { showSourceSelectDialog( "xyz" ); } );
  addServiceMenu->addAction( tr( "Add MapServer layer" ), this, [this] { showSourceSelectDialog( "arcgisfeatureserver" ); } );
  mAddServiceButton->setMenu( addServiceMenu );

  mMapCanvas->installEventFilter( this );
  // Filters see mouse events even on disabled buttons, so those can be dragged onto a favorite too.
  const QList<KadasRibbonButton *> ribbonButtons = findChildren<KadasRibbonButton *>();
  for ( KadasRibbonButton *button : ribbonButtons )
    button->installEventFilter( this );
  mLayersWidgetResizeHandle->installEventFilter( this );
  // Watched for Enter only, to clear the host's resize cursor (see eventFilter).
  mLayersWidget->installEventFilter( this );
  // The host margin next to the panel border reads as part of the panel edge:
  // watch it too, so the resize does not require pixel-precise aiming.
  mLeftPanelHost->setMouseTracking( true );
  mLeftPanelHost->installEventFilter( this );

  QgsDoubleSpinBox *magnifierSpinBox = mStatusBar->magnifierSpinBox();
  mCoordinateDisplayer = new KadasCoordinateDisplayer( mStatusBar->displayCrsButton(), mStatusBar->coordinateEdit(), mStatusBar->heightEdit(), mHeightUnitCombo, mMapCanvas, this );
  mStatusBar->crsSelectionButton()->setMapCanvas( mMapCanvas );
  magnifierSpinBox->setDecimals( 0 );
  magnifierSpinBox->setRange( 100 * QgsGuiUtils::CANVAS_MAGNIFICATION_MIN, 100 * QgsGuiUtils::CANVAS_MAGNIFICATION_MAX );
  magnifierSpinBox->setValue( 100 );
  magnifierSpinBox->setWrapping( false );
  magnifierSpinBox->setSingleStep( 10 );
  magnifierSpinBox->setToolTip( tr( "Magnifier level" ) );
  magnifierSpinBox->setClearValueMode( QgsDoubleSpinBox::CustomValue );
  magnifierSpinBox->setClearValue( 100 * QgsSettings().value( QStringLiteral( "qgis/magnifier_factor_default" ), 1.0 ).toDouble() );

  connect( mStatusBar->scaleCombo(), &QgsScaleComboBox::scaleChanged, this, &KadasMainWindow::setMapScale );
  connect( mStatusBar->scaleLockButton(), &QToolButton::toggled, this, &KadasMainWindow::toggleScaleLock );
  connect( magnifierSpinBox, qOverload<double>( &QDoubleSpinBox::valueChanged ), this, &KadasMainWindow::setMapMagnifier );
  connect( mMapCanvas, &QgsMapCanvas::magnificationChanged, [this]( double value ) {
    QgsDoubleSpinBox *spinBox = mStatusBar->magnifierSpinBox();
    spinBox->blockSignals( true );
    spinBox->setValue( value * 100 );
    spinBox->blockSignals( false );
  } );

  mNumericInputCheckbox->setChecked( KadasSettingsTree::settingsShowNumericInput->value() );
  connect( mNumericInputCheckbox, &QCheckBox::toggled, this, &KadasMainWindow::onNumericInputCheckboxToggled );

  QgsLayerTreeModel *model = new QgsLayerTreeModel( QgsProject::instance()->layerTreeRoot(), this );
  model->setFlag( QgsLayerTreeModel::AllowNodeReorder );
  model->setFlag( QgsLayerTreeModel::AllowNodeRename );
  model->setFlag( QgsLayerTreeModel::AllowNodeChangeVisibility );
  model->setFlag( QgsLayerTreeModel::ShowLegendAsTree );
  model->setFlag( QgsLayerTreeModel::UseTextFormatting );
  model->setAutoCollapseLegendNodes( 1 );

  mLayerTreeView->setModel( model );
  mLayerTreeView->setMenuProvider( new KadasLayerTreeViewMenuProvider( mLayerTreeView ) );
  connect( mLayerTreeView, &QAbstractItemView::doubleClicked, this, &KadasMainWindow::layerTreeViewDoubleClicked );

  KadasSnapping::applyCanvasConfig( mMapCanvas );

  // KML
  mKmlIntegration = new KadasKmlIntegration( mKMLButton, this );

  // Annotations
  mAnnotationIntegration = new KadasAnnotationIntegration( this );

  // GPX routes
  mGpxIntegration = new KadasGpxIntegration( mActionDrawWaypoint, mActionDrawRoute, mActionExportGPX, mActionImportGPX, this );

  // Milx
  KadasMilxIntegration::MilxUi milxUi;
  milxUi.mRibbonWidget = mRibbonWidget;
  milxUi.mMssTab = mMssTab;
  milxUi.mActionMilx = mActionMilx;
  milxUi.mActionSaveMilx = mActionSaveMilx;
  milxUi.mActionMilxKmlExport = mActionMilxKmlExport;
  milxUi.mActionLoadMilx = mActionLoadMilx;
  milxUi.mSymbolSizeSlider = mSymbolSizeSlider;
  milxUi.mLineWidthSlider = mLineWidthSlider;
  milxUi.mWorkModeCombo = mWorkModeCombo;
  milxUi.mLeaderLineWidthSpin = mLeaderLineWidthSpin;
  milxUi.mLeaderLineColorButton = mLeaderLineColorButton;
  mMilxIntegration = new KadasMilxIntegration( milxUi, this );

  // IAM Auth
  KadasIamAuth *iamAuth = new KadasIamAuth( mLoginButton, mLogoutButton, mCatalogBrowser->refreshButton(), this );
  Q_UNUSED( iamAuth );
  // The catalog login toolbar only carries the (hidden unless login is configured)
  // login/logout buttons and username label; collapse it entirely when unused so
  // it does not reserve empty space above the catalog filter.
  if ( mLoginButton->isHidden() && mLogoutButton->isHidden() )
  {
    mGeodataToolbar->hide();
  }

  Kadas3DIntegration *my3Dintegration = new Kadas3DIntegration( mAction3D, mMapCanvas, this );

  // Help file server
  mHelpViewer = new KadasHelpViewer( this );

  // Temporal controller
  mKadasTemporalController = new KadasTemporalController( mapCanvas() );
  mKadasTemporalController->hide();
  new KadasLayerTreeViewTemporalIndicator( mLayerTreeView, mKadasTemporalController ); // gets parented to the layer view

  // Private layer tree indicator
  new QgsLayerTreeViewNonRemovableIndicatorProvider( mLayerTreeView ); // gets parented to the layer view


  // Plugin manager
  mPluginManager = new KadasPluginManager( mapCanvas(), mActionPluginManager );
  mPluginManager->hide();

  configureButtons();

  restoreFavoriteButton( mFavoriteButton1 );
  restoreFavoriteButton( mFavoriteButton2 );
  restoreFavoriteButton( mFavoriteButton3 );
  restoreFavoriteButton( mFavoriteButton4 );
  connect( mFavoriteButton1, &KadasRibbonButton::contextMenuRequested, this, &KadasMainWindow::showFavoriteContextMenu );
  connect( mFavoriteButton2, &KadasRibbonButton::contextMenuRequested, this, &KadasMainWindow::showFavoriteContextMenu );
  connect( mFavoriteButton3, &KadasRibbonButton::contextMenuRequested, this, &KadasMainWindow::showFavoriteContextMenu );
  connect( mFavoriteButton4, &KadasRibbonButton::contextMenuRequested, this, &KadasMainWindow::showFavoriteContextMenu );

  connect( mMapCanvas, &QgsMapCanvas::layersChanged, this, &KadasMainWindow::checkOnTheFlyProjection );
  connect( mMapCanvas, &QgsMapCanvas::destinationCrsChanged, this, &KadasMainWindow::checkOnTheFlyProjection );
  connect( mMapCanvas, &QgsMapCanvas::scaleChanged, this, &KadasMainWindow::showScale );
  connect( mMapCanvas, &QgsMapCanvas::mapToolSet, this, &KadasMainWindow::switchToTabForTool );
  connect( mMapCanvas, &QgsMapCanvas::renderStarting, &mLoadingTimer, qOverload<>( &QTimer::start ) );
  connect( mMapCanvas, &QgsMapCanvas::mapCanvasRefreshed, &mLoadingTimer, &QTimer::stop );
  connect( mMapCanvas, &QgsMapCanvas::mapCanvasRefreshed, mLoadingLabel, &QLabel::hide );
  connect( mMapCanvas, &QgsMapCanvas::currentLayerChanged, mLayerTreeView, &QgsLayerTreeView::setCurrentLayer );
  // The layer tree view accepts dataset (e.g. catalog entry) drops itself and
  // just announces them; add the dropped layer like a window-level drop.
  connect( mLayerTreeView, &QgsLayerTreeView::datasetsDropped, this, [this]( QDropEvent *event ) {
    const QgsMimeDataUtils::UriList list = QgsMimeDataUtils::decodeUriList( event->mimeData() );
    if ( !list.isEmpty() )
    {
      addCatalogLayer( list.front(), event->mimeData()->property( "metadataUrl" ).toString(), event->mimeData()->property( "sublayers" ).toList(), true );
    }
  } );
  connect( mMapCanvas, &QgsMapCanvas::layersChanged, this, &KadasMainWindow::updateBgLayerZoomResolutions );
  connect( mMapCanvas, &QgsMapCanvas::layersChanged, this, &KadasMainWindow::updateElevationControllerVisibility );
  connect( mMapCanvas, &QgsMapCanvas::destinationCrsChanged, this, &KadasMainWindow::updateBgLayerZoomResolutions );
  connect( &mLoadingTimer, &QTimer::timeout, mLoadingLabel, &QLabel::show );
  connect( mRibbonWidget, &QTabWidget::currentChanged, [this] { mMapCanvas->unsetMapTool( mMapCanvas->mapTool() ); } ); // Clear tool when changing active kadas tab
  connect( mZoomInButton, &QPushButton::clicked, this, &KadasMainWindow::zoomIn );
  connect( mZoomOutButton, &QPushButton::clicked, this, &KadasMainWindow::zoomOut );
  connect( mHomeButton, &QPushButton::clicked, this, &KadasMainWindow::zoomFull );
  connect( KadasClipboard::instance(), &KadasClipboard::dataChanged, [this] { mActionPaste->setEnabled( clipboardHasPastableContent() ); } );
  connect( QgsProject::instance(), &QgsProject::layerWasAdded, this, &KadasMainWindow::checkLayerProjection );
  connect( QgsProject::instance(), &QgsProject::layerWasAdded, this, &KadasMainWindow::checkLayerTemporalCapabilities );
  connect( QgsProject::instance(), &QgsProject::layerWasAdded, this, &KadasMainWindow::checkWMSLayerIgnoreReportedExtents );
  connect( QgsProject::instance(), &QgsProject::layersRemoved, this, &KadasMainWindow::setElevationControllerRangeFromHeightmap );
  connect( mLayerTreeViewButton, &QPushButton::clicked, this, &KadasMainWindow::toggleLayerTree );
  connect( mRibbonbarButton, &QPushButton::clicked, this, &KadasMainWindow::toggleFullscreen );
  connect( mRibbonWidget, &QTabWidget::tabBarClicked, this, &KadasMainWindow::endFullscreen );


  QStringList catalogUris = QgsSettings().value( "/kadas/geodatacatalogs" ).toString().split( ";;" );

  for ( const QString &catalogUri : catalogUris )
  {
    QUrlQuery query( QUrl::fromEncoded( "?" + catalogUri.toLocal8Bit() ) );
    QString type = query.queryItemValue( "type" );
    QString url = query.queryItemValue( "url" );
    QMap<QString, QString> params;
    for ( const auto &pair : query.queryItems() )
    {
      params.insert( pair.first, pair.second );
    }
    if ( type == "geoadmin" )
    {
      mCatalogBrowser->addProvider( new KadasGeoAdminRestCatalogProvider( url, mCatalogBrowser, params ) );
    }
    else if ( type == "arcgisrest" )
    {
      mCatalogBrowser->addProvider( new KadasArcGisRestCatalogProvider( url, mCatalogBrowser, params ) );
    }
    else if ( type == "vbs" )
    {
      KadasVBSCatalogProvider *vbsprovider = new KadasVBSCatalogProvider( url, mCatalogBrowser, params );
      mCatalogBrowser->addProvider( vbsprovider );
    }
    else if ( type == "arcgisportal" )
    {
      KadasArcGisPortalCatalogProvider *portalprovider = new KadasArcGisPortalCatalogProvider( url, mCatalogBrowser, params, KadasPortalAuth::ESRI_AUTH_CFG_ID );
      mCatalogBrowser->addProvider( portalprovider );
    }
    else
    {
      if ( !catalogUri.isEmpty() )
      {
        KadasDebugError(
          QString( "Ignoring catalog with unknown type '%1': %2" ).arg( type, KadasCatalogProvider::redactedText( catalogUri, { QUrl( url ), QUrl::fromEncoded( "?" + catalogUri.toLocal8Bit() ) } ) )
        );
      }
      continue;
    }
    KadasDebugMsgLevel( QString( "Added catalog provider of type %1 for %2" ).arg( type, KadasCatalogProvider::redactedUrl( QUrl( url ) ) ), 2 );
  }

  connect( mCatalogBrowser, &KadasCatalogBrowser::layerSelected, this, [this]( const QgsMimeDataUtils::Uri &uri, const QString &metadataUrl, const QVariantList &sublayers ) {
    addCatalogLayer( uri, metadataUrl, sublayers );
  } );
  connect( mCatalogBrowser, &KadasCatalogBrowser::loadFinished, this, [this]( bool empty, int errorCount, const QString &firstError ) {
    if ( errorCount == 0 )
    {
      return;
    }
    if ( empty )
    {
      mInfoBar->pushWarning( tr( "Catalog" ), tr( "The catalog could not be loaded: %1. See the message log for details." ).arg( firstError ) );
    }
    else
    {
      mInfoBar->pushWarning( tr( "Catalog" ), tr( "The catalog is incomplete, %n request(s) failed: %1. See the message log for details.", nullptr, errorCount ).arg( firstError ) );
    }
  } );

  // Parented to the canvas so its overlay item is torn down while the canvas
  // it lives in is still around.
  mCatalogPreview = new KadasCatalogPreview( mMapCanvas, mInfoBar, mMapCanvas );
  connect( mCatalogBrowser, &KadasCatalogBrowser::previewRequested, this, [this]( const QgsMimeDataUtils::Uri &uri, const QVariantList &sublayers ) {
    mCatalogPreview->setSource( catalogLayerSource( uri, sublayers ) );
  } );
  connect( mCatalogBrowser, &KadasCatalogBrowser::previewCleared, mCatalogPreview, &KadasCatalogPreview::clear );

  const QList<QgsLocatorFilter *> filters = lw->locator()->filters();
  for ( QgsLocatorFilter *filter : filters )
  {
    if ( filter->name() == QStringLiteral( "filters" ) )
    {
      // removes the top locator filter (the filter of locator filters)
      lw->locator()->deregisterFilter( filter );
      break;
    }
  }

  lw->setMapCanvas( mMapCanvas );
  lw->locator()->registerFilter( new KadasAlternateGotoLocatorFilter( mMapCanvas ) );
  lw->locator()->registerFilter( new KadasLocalDataSearchFilter( mMapCanvas ) );
  lw->locator()->registerFilter( new KadasLocationSearchFilter( mMapCanvas ) );
  lw->locator()->registerFilter( new KadasMapServerFindSearchProvider( mMapCanvas ) );
  lw->locator()->registerFilter( new KadasPinSearchProvider( mMapCanvas ) );
  lw->locator()->registerFilter( new KadasRemoteDataSearchProvider( mMapCanvas ) );
  lw->locator()->registerFilter( new KadasWorldLocationSearchProvider( mMapCanvas ) );

  mActionShowPythonConsole = new QAction( this );
  QShortcut *pythonConsoleShortcut = new QShortcut( QKeySequence( Qt::CTRL | Qt::SHIFT | Qt::Key_P ), this );
  connect( pythonConsoleShortcut, &QShortcut::activated, kApp, &KadasApplication::showPythonConsole );

  QShortcut *networkLoggerShortcut = new QShortcut( QKeySequence( Qt::Key_F12 ), this );
  connect( networkLoggerShortcut, &QShortcut::activated, kApp, &KadasApplication::showNetworkLogger );
  QShortcut *alternativeNetworkLoggerShortcut = new QShortcut( QKeySequence( Qt::CTRL | Qt::Key_F12 ), this );
  connect( alternativeNetworkLoggerShortcut, &QShortcut::activated, kApp, &KadasApplication::showNetworkLogger );

  // Restore geometry
  restoreGeometry( QgsSettings().value( "/kadas/windowgeometry" ).toByteArray() );
}

bool KadasMainWindow::eventFilter( QObject *obj, QEvent *ev )
{
  if ( obj == mMapCanvas && ev->type() == QEvent::Resize )
  {
    updateWidgetPositions();
  }
  else if ( obj == mLayersWidget && ev->type() == QEvent::Enter )
  {
    // Qt sends no Leave to a widget when the pointer moves into one of its own
    // children, and the host is an ancestor of the panel: coming in from the
    // host margin, the resize cursor set there would stay and be inherited by
    // everything inside the panel. Entering the panel is the moment to drop it.
    if ( !mResizingLayersWidget )
    {
      mLeftPanelHost->unsetCursor();
    }
  }
  else if ( obj == mLayersWidgetResizeHandle || obj == mLeftPanelHost )
  {
    return handleLayersWidgetResize( obj, ev );
  }
  else if ( KadasRibbonButton *button = qobject_cast<KadasRibbonButton *>( obj ) )
  {
    return handleRibbonButtonDrag( button, ev );
  }
  return false;
}

bool KadasMainWindow::handleRibbonButtonDrag( KadasRibbonButton *button, QEvent *ev )
{
  switch ( ev->type() )
  {
    case QEvent::MouseButtonPress:
    {
      // Let the press through: it may still turn out to be a plain click.
      const QMouseEvent *mouseEvent = static_cast<QMouseEvent *>( ev );
      mRibbonButtonDragged = false;
      mDragStartPos.reset();
      if ( mouseEvent->button() == Qt::LeftButton && ribbonButtonDragAction( button ) )
        mDragStartPos = mouseEvent->position().toPoint();
      return false;
    }

    case QEvent::MouseMove:
    {
      const QMouseEvent *mouseEvent = static_cast<QMouseEvent *>( ev );
      if ( !mDragStartPos || mouseEvent->buttons() != Qt::LeftButton || ( *mDragStartPos - mouseEvent->position().toPoint() ).manhattanLength() < QApplication::startDragDistance() )
        return false;
      mDragStartPos.reset();
      QAction *action = ribbonButtonDragAction( button );
      if ( !action )
        return false;

      QMimeData *mimeData = new QMimeData();
      mimeData->setData( "application/qgis-kadas-button", action->objectName().toLocal8Bit() );
      QDrag *drag = new QDrag( this );
      drag->setMimeData( mimeData );
      drag->setPixmap( button->icon().pixmap( 32, 32 ) );
      drag->setHotSpot( QPoint( 16, 16 ) );
      // Set before exec(): some platforms deliver the release while the drag is still running.
      mRibbonButtonDragged = true;
      drag->exec( Qt::CopyAction );
      // The press left the button down: release it, so whatever ends the drag can't click it.
      button->setDown( false );
      return true;
    }

    case QEvent::MouseButtonRelease:
      if ( mRibbonButtonDragged )
      {
        mRibbonButtonDragged = false;
        return true;
      }
      mDragStartPos.reset();
      return false;

    default:
      return false;
  }
}

QAction *KadasMainWindow::ribbonButtonDragAction( KadasRibbonButton *button ) const
{
  if ( button->objectName().startsWith( "mFavoriteButton" ) )
    return nullptr;

  // A split button has no default action: it puts its current tool on the favorite.
  QAction *action = button->defaultAction();
  for ( const KadasRibbonSplitButton *splitButton : mRibbonSplitButtons )
  {
    if ( splitButton->button() == button )
    {
      action = splitButton->currentAction();
      break;
    }
  }

  // A favorite only triggers its action, so one that just opens a sub-menu (e.g. Image) would do nothing there.
  if ( !action || action->menu() )
    return nullptr;
  return action;
}

bool KadasMainWindow::layersWidgetResizeBandContains( const QPoint &globalPos ) const
{
  if ( !mLayersWidget->isVisible() )
    return false;

  const QRect panel( mLayersWidget->mapToGlobal( QPoint( 0, 0 ) ), mLayersWidget->size() );
  return globalPos.y() >= panel.top() && globalPos.y() <= panel.bottom() && qAbs( globalPos.x() - panel.right() ) <= sLayersResizeGrabTolerance;
}

bool KadasMainWindow::handleLayersWidgetResize( QObject *obj, QEvent *ev )
{
  // The drag can be started either on the handle itself or anywhere in the
  // grab band straddling the panel border, which also covers the few pixels
  // of host margin outside the panel.
  switch ( ev->type() )
  {
    case QEvent::MouseButtonPress:
    {
      QMouseEvent *e = static_cast<QMouseEvent *>( ev );
      const QPoint globalPos = e->globalPosition().toPoint();
      if ( e->button() != Qt::LeftButton || ( obj != mLayersWidgetResizeHandle && !layersWidgetResizeBandContains( globalPos ) ) )
        return false;

      mResizingLayersWidget = true;
      mResizePressGlobalX = globalPos.x();
      mResizePressWidth = mLayersWidget->width();
      // Computed once: the panel and the canvas share a constant total width,
      // so a per-move recomputation would only add jitter.
      mResizeMaxWidth = maxLayersWidgetWidth();
      // Freeze the map under a snapshot for the whole drag; a single
      // re-render happens on release.
      mLeftPanelHost->beginPanelResize();
      return true;
    }

    case QEvent::MouseMove:
    {
      QMouseEvent *e = static_cast<QMouseEvent *>( ev );
      const QPoint globalPos = e->globalPosition().toPoint();
      if ( !mResizingLayersWidget )
      {
        // Hover feedback for the part of the band outside the handle, which
        // has no resize cursor of its own.
        if ( obj == mLeftPanelHost )
        {
          const bool inBand = layersWidgetResizeBandContains( globalPos );
          if ( inBand != mLeftPanelHost->testAttribute( Qt::WA_SetCursor ) )
          {
            if ( inBand )
              mLeftPanelHost->setCursor( Qt::SizeHorCursor );
            else
              mLeftPanelHost->unsetCursor();
          }
        }
        return false;
      }

      // Track the pointer in global coordinates: the handle moves along with
      // the panel, so a handle-relative delta would drift once clamped.
      mLayersWidget->setFixedWidth( std::clamp( mResizePressWidth + globalPos.x() - mResizePressGlobalX, sLayersWidgetMinWidth, mResizeMaxWidth ) );
      return true;
    }

    case QEvent::MouseButtonRelease:
    {
      QMouseEvent *e = static_cast<QMouseEvent *>( ev );
      if ( e->button() != Qt::LeftButton || !mResizingLayersWidget )
        return false;

      mResizingLayersWidget = false;
      mLeftPanelHost->endPanelResize();
      layersWidgetWidthSetting()->setValue( mLayersWidget->width() );
      return true;
    }

    case QEvent::Leave:
      // No move events arrive once the pointer is over a child widget, so
      // drop the resize cursor the host would otherwise pass on to them.
      if ( obj == mLeftPanelHost && !mResizingLayersWidget )
        mLeftPanelHost->unsetCursor();
      return false;

    default:
      return false;
  }
}

const QgsSettingsEntryInteger *KadasMainWindow::layersWidgetWidthSetting() const
{
  return mGeodataPage->isHidden() ? &sSettingsLayersWidgetWidth : &sSettingsLayersWidgetWidthWithCatalog;
}

int KadasMainWindow::maxLayersWidgetWidth() const
{
  if ( !mLayersWidget->isVisible() )
  {
    // No reflowed canvas to measure against yet (startup): absolute bound only.
    return sLayersWidgetMaxWidth;
  }
  // The panel reflows the canvas, so cap it at what still leaves a usable map.
  return std::clamp( mLayersWidget->width() + mMapCanvas->width() - sMapCanvasMinWidth, sLayersWidgetMinWidth, sLayersWidgetMaxWidth );
}

void KadasMainWindow::setLayersWidgetWidth( int width )
{
  // Route the change through the host resize hooks so the map stays anchored
  // instead of being recentred on the canvas resize which follows.
  const bool anchored = mLayersWidget->isVisible();
  if ( anchored )
  {
    mLeftPanelHost->beginPanelResize();
  }
  mLayersWidget->setFixedWidth( std::clamp( width, sLayersWidgetMinWidth, maxLayersWidgetWidth() ) );
  if ( anchored )
  {
    mLeftPanelHost->endPanelResize();
  }
}

void KadasMainWindow::applyCatalogColumnWidth()
{
  if ( mGeodataPage->isHidden() )
  {
    return;
  }
  // The splitter rescales the sizes to its actual width, so only their ratio
  // matters and the panel width is a good enough reference before the first layout.
  const int total = std::max( 2 * sLayersColumnMinWidth, mLayersWidget->width() );
  const int catalogWidth = std::clamp( sSettingsCatalogColumnWidth.value(), sLayersColumnMinWidth, total - sLayersColumnMinWidth );
  mLayersSplitter->setSizes( { total - catalogWidth, catalogWidth } );
}

void KadasMainWindow::setCatalogVisible( bool visible )
{
  if ( visible == !mGeodataPage->isHidden() )
  {
    return;
  }

  // Remember the width of the state being left before switching over, so each
  // state comes back at the width the user last gave it.
  layersWidgetWidthSetting()->setValue( mLayersWidget->width() );
  if ( !visible )
  {
    sSettingsCatalogColumnWidth.setValue( mLayersSplitter->sizes().last() );
  }

  mGeodataPage->setVisible( visible );
  sSettingsShowCatalog.setValue( visible );

  int width = layersWidgetWidthSetting()->value();
  if ( visible && !sSettingsLayersWidgetWidthWithCatalog.exists() )
  {
    // First reveal: grow the panel by the catalog column instead of splitting
    // the width the layer tree had to itself.
    width = mLayersWidget->width() + sSettingsCatalogColumnWidth.value() + mLayersSplitter->handleWidth();
  }
  setLayersWidgetWidth( width );
  applyCatalogColumnWidth();
}

void KadasMainWindow::updateWidgetPositions()
{
  // Make sure +/- buttons have constant distance to upper right corner of map canvas
  int distanceToRightBorder = 9;
  int distanceToTop = 60;
  mZoomInOutFrame->move( mMapCanvas->width() - distanceToRightBorder - mZoomInOutFrame->width(), distanceToTop );

  mHomeButton->move( mMapCanvas->width() - distanceToRightBorder - mHomeButton->height(), distanceToTop + 90 );

  // The elevation controller runs from below the home button down to the bottom of the canvas
  const int elevationControllerTop = distanceToTop + 150;
  const int distanceToBottom = 9;
  mElevationControllerFrame
    ->setGeometry( mMapCanvas->width() - distanceToRightBorder - mElevationControllerFrame->width(), elevationControllerTop, mElevationControllerFrame->width(), std::max( 0, mMapCanvas->height() - elevationControllerTop - distanceToBottom ) );

  // Reposition mRibbonbarButton
  mRibbonbarButton->move( 0.5 * mMapCanvas->width() - 0.5 * mRibbonbarButton->width(), 0 );

  // Resize info bar
  double barwidth = 0.5 * mMapCanvas->width();
  double x = 0.5 * mMapCanvas->width() - 0.5 * barwidth;
  double y = mMapCanvas->y();
  mInfoBar->move( x, y );
  mInfoBar->setFixedWidth( barwidth );

  // Move loading label
  mLoadingLabel->move( mMapCanvas->width() - 5 - mLoadingLabel->width(), mMapCanvas->height() - 5 - mLoadingLabel->height() );
}

void KadasMainWindow::dragEnterEvent( QDragEnterEvent *event )
{
  for ( QgsCustomDropHandler *handler : mCustomDropHandlers )
  {
    if ( handler && handler->canHandleMimeData( event->mimeData() ) )
    {
      event->acceptProposedAction();
      return;
    }
  }

  KadasRibbonButton *button = dynamic_cast<KadasRibbonButton *>( childAt( event->position().toPoint() ) );
  if ( event->mimeData()->hasFormat( "application/qgis-kadas-button" ) && button && button->objectName().startsWith( "mFavoriteButton" ) )
  {
    event->acceptProposedAction();
  }
  else if ( event->mimeData()->hasFormat( "application/x-vnd.qgis.qgis.uri" ) )
  {
    event->acceptProposedAction();
  }
  else if ( event->mimeData()->hasUrls() )
  {
    event->acceptProposedAction();
  }
}

void KadasMainWindow::dropEvent( QDropEvent *event )
{
  for ( QgsCustomDropHandler *handler : mCustomDropHandlers )
  {
    if ( handler->handleMimeDataV2( event->mimeData() ) )
    {
      return;
    }
  }

  if ( event->mimeData()->hasFormat( "application/qgis-kadas-button" ) )
  {
    QString actionName = QString::fromLocal8Bit( event->mimeData()->data( "application/qgis-kadas-button" ).data() );
    QAction *action = findChild<QAction *>( actionName );
    if ( !action )
    {
      action = mAddedActions.value( actionName, nullptr );
    }
    KadasRibbonButton *button = dynamic_cast<KadasRibbonButton *>( childAt( event->position().toPoint() ) );
    if ( action && button && button->objectName().startsWith( "mFavoriteButton" ) )
    {
      button->setEnabled( true );
      setActionToButton( action, button );
      QgsSettings().setValue( "/kadas/favoriteAction/" + button->objectName(), actionName );
    }
  }
  else if ( event->mimeData()->hasFormat( "application/x-vnd.qgis.qgis.uri" ) )
  {
    QgsMimeDataUtils::UriList list = QgsMimeDataUtils::decodeUriList( event->mimeData() );
    if ( !list.isEmpty() )
    {
      QString metadataUrl = event->mimeData()->property( "metadataUrl" ).toString();
      QVariantList sublayers = event->mimeData()->property( "sublayers" ).toList();
      addCatalogLayer( list.front(), metadataUrl, sublayers );
    }
  }
  else
  {
    QSet<QString> mapItemFormats;
    for ( const QByteArray &format : QImageReader::supportedImageFormats() )
    {
      mapItemFormats.insert( QString( "%1" ).arg( QString( format ).toLower() ) );
    }
    mapItemFormats.insert( ".svg" ); // Ensure svg is present
    mapItemFormats.remove( ".tif" ); // Remove tif to ensure it is opened as raster layer

    static QMap<QString, QString> worldFileSuffixes = { { "gif", "gfw" }, { "jpg", "jgw" }, { "jp2", "j2w" }, { "png", "pgw" }, { "tif", "tfw" }, { "tiff", "tfw" } };

    for ( const QUrl &url : event->mimeData()->urls() )
    {
      QString fileName = url.toLocalFile();
      if ( fileName.isEmpty() )
      {
        continue;
      }

      QFileInfo finfo( fileName );
      QString suffix = finfo.suffix();
      bool addAsMapItem = mapItemFormats.contains( suffix );
      // Don't add as map item if a matching world file exists
      if ( worldFileSuffixes.contains( suffix ) )
      {
        QString worldFileName = finfo.dir().absoluteFilePath( QString( "%1.%2" ).arg( finfo.baseName() ).arg( worldFileSuffixes.value( suffix ) ) );
        if ( QFile( worldFileName ).exists() )
        {
          addAsMapItem = false;
        }
      }
      // Don't add as map item if file is a geotiff with georeferencing
      if ( suffix.startsWith( "tif" ) )
      {
        GDALDatasetH ds = GDALOpen( fileName.toUtf8().data(), GA_ReadOnly );
        double gtrans[6] = {};
        CPLErr err = GDALGetGeoTransform( ds, gtrans );
        if ( err == CE_None )
        {
          addAsMapItem = false;
        }
        GDALClose( ds );
      }
      if ( addAsMapItem )
      {
        kApp->addImageItem( fileName );
      }
      else
      {
        bool ok = false;
        KadasAppLayerHandling::openLayer( fileName, ok, true, true );
      }
    }
  }
}

void KadasMainWindow::showEvent( QShowEvent * )
{
  mGpsIntegration->initGui();
}

void KadasMainWindow::closeEvent( QCloseEvent *ev )
{
  if ( !kApp->projectSaveDirty() )
  {
    ev->ignore();
    return;
  }
  kApp->projectClose();
  QgsSettings().setValue( "/kadas/windowgeometry", saveGeometry() );
  emit closed();
}

void KadasMainWindow::restoreFavoriteButton( QToolButton *button )
{
  QString actionName = QgsSettings().value( "/kadas/favoriteAction/" + button->objectName() ).toString();
  if ( actionName.isEmpty() )
  {
    return;
  }

  QAction *action = findChild<QAction *>( actionName );
  if ( action )
  {
    setActionToButton( action, button );
  }
}

void KadasMainWindow::configureButtons()
{
  // Map tab

  setActionToButton( mActionNew, mNewButton, QKeySequence( Qt::CTRL | Qt::Key_N ) );
  connect( mActionNew, &QAction::triggered, this, &KadasMainWindow::showProjectSelectionWidget );

  setActionToButton( mActionOpen, mOpenButton, QKeySequence( Qt::CTRL | Qt::Key_O ) );
  connect( mActionOpen, &QAction::triggered, kApp, [] { kApp->projectOpen(); } );

  setActionToButton( mActionSave, mSaveButton, QKeySequence( Qt::CTRL | Qt::Key_S ) );
  connect( mActionSave, &QAction::triggered, kApp, [] { kApp->projectSave(); } );

  setActionToButton( mActionSaveAs, mSaveAsButton, QKeySequence( Qt::CTRL | Qt::SHIFT | Qt::Key_S ) );
  connect( mActionSaveAs, &QAction::triggered, kApp, [] { kApp->projectSave( QString(), true ); } );

  setActionToButton( mActionPrint, mPrintButton, QKeySequence( Qt::CTRL | Qt::Key_P ) );
  // signal connected by plugin

  setActionToButton( mActionCopy, mCopyButton );
  connect( mActionCopy, &QAction::triggered, kApp, &KadasApplication::saveMapToClipboard );

  connect( mActionSaveMapExtent, &QAction::triggered, kApp, &KadasApplication::saveMapAsImage );
  setActionToButton( mActionSaveMapExtent, mSaveMapExtentButton );

  // View tab
  setActionToButton( mActionZoomLast, mZoomLastButton, QKeySequence( Qt::CTRL | Qt::Key_PageUp ) );
  connect( mActionZoomLast, &QAction::triggered, this, &KadasMainWindow::zoomPrev );
  connect( mMapCanvas, &QgsMapCanvas::zoomLastStatusChanged, mActionZoomLast, &QAction::setEnabled );

  setActionToButton( mActionZoomNext, mZoomNextButton, QKeySequence( Qt::CTRL | Qt::Key_PageDown ) );
  connect( mActionZoomNext, &QAction::triggered, this, &KadasMainWindow::zoomNext );
  connect( mMapCanvas, &QgsMapCanvas::zoomNextStatusChanged, mActionZoomNext, &QAction::setEnabled );

  setActionToButton( mActionBookmarks, mBookmarksButton );
  mBookmarksButton->setMenu( new KadasBookmarksMenu( mMapCanvas, messageBar(), this ) );
  mBookmarksButton->setPopupMode( QToolButton::InstantPopup );

  setActionToButton( mActionNewMapWindow, mNewMapWindowButton, QKeySequence( Qt::CTRL | Qt::Key_W, Qt::CTRL | Qt::Key_N ) );
  connect( mActionNewMapWindow, &QAction::triggered, mMapWidgetManager, qOverload<>( &KadasMapWidgetManager::addMapWidget ) );

  setActionToButton( mAction3D, m3DButton, QKeySequence( Qt::CTRL | Qt::Key_W, Qt::CTRL | Qt::Key_3 ) );
  // signal connected by plugin

  setActionToButton( mActionGrid, mGridButton, QKeySequence( Qt::CTRL | Qt::Key_W, Qt::CTRL | Qt::Key_G ), [this] {
    return new KadasMapToolMapGrid( mMapCanvas, mLayerTreeView, mLayerTreeView->currentLayer() );
  } );

  // Draw tab
  // Three split buttons: Markers, Shapes, Others. Each remembers its last
  // used tool (persisted) and exposes the remaining tools in a drop-down menu.
  static const QgsSettingsEntryString sLastMarkerTool( QStringLiteral( "draw-last-marker-tool" ), KadasSettingsTree::sTreeKadas, QStringLiteral( "draw-marker-circle" ) );
  static const QgsSettingsEntryString sLastShapeTool( QStringLiteral( "draw-last-shape-tool" ), KadasSettingsTree::sTreeKadas, QStringLiteral( "draw-line" ) );
  static const QgsSettingsEntryString sLastOtherTool( QStringLiteral( "draw-last-other-tool" ), KadasSettingsTree::sTreeKadas, QStringLiteral( "mActionPin" ) );

  KadasRibbonSplitButton *markersSplit = new KadasRibbonSplitButton( mToolButtonMarkers, tr( "Markers" ), QIcon( ":/kadas/icons/draw_point" ), &sLastMarkerTool, this );
  const QList<QAction *> markerActions = mAnnotationIntegration->markerActions();
  for ( QAction *action : markerActions )
    markersSplit->addAction( action );
  markersSplit->finish();

  KadasRibbonSplitButton *shapesSplit = new KadasRibbonSplitButton( mToolButtonShapes, tr( "Shapes" ), QIcon( ":/kadas/icons/draw_polygon" ), &sLastShapeTool, this );
  const QList<QAction *> lineActions = mAnnotationIntegration->lineActions();
  for ( QAction *action : lineActions )
    shapesSplit->addAction( action );
  shapesSplit->addRowBreak();
  const QList<QAction *> polygonActions = mAnnotationIntegration->polygonActions();
  for ( QAction *action : polygonActions )
    shapesSplit->addAction( action );
  shapesSplit->finish();

  // Pin tool: checkable, mutually exclusive with the annotation tools.
  mActionPin->setObjectName( QStringLiteral( "mActionPin" ) );
  mAnnotationIntegration->actionGroup()->addAction( mActionPin );
  connect( mActionPin, &QAction::toggled, this, [this]( bool active ) {
    if ( active )
    {
      mMapCanvas->unsetMapTool( mapCanvas()->mapTool() );
      QgsMapTool *tool = addPinTool();
      if ( tool )
      {
        tool->setAction( mActionPin );
        connect( tool, &QgsMapTool::deactivated, mActionPin, [this] { mActionPin->setChecked( false ); } );
        mMapCanvas->setMapTool( tool );
      }
      else
      {
        mActionPin->setChecked( false );
      }
    }
    else if ( mMapCanvas->mapTool() && mMapCanvas->mapTool()->action() == mActionPin )
    {
      mMapCanvas->unsetMapTool( mapCanvas()->mapTool() );
    }
  } );
  connect( new QShortcut( QKeySequence( Qt::CTRL | Qt::Key_D, Qt::CTRL | Qt::Key_M ), this ), &QShortcut::activated, mActionPin, &QAction::trigger );

  // Image: opens a sub-menu offering "From file" / "From URL". It is a one-shot
  // command (not a checkable tool), so it never becomes the split button's
  // remembered tool nor leaves it stuck in an activated state when the file
  // dialog is cancelled. The sub-menu lives at the gallery-tile level, so the
  // ribbon keeps a single drop-down arrow.
  QAction *actionAddImage = new QAction( QIcon( ":/kadas/icons/picture" ), tr( "Image" ), this );
  actionAddImage->setObjectName( QStringLiteral( "draw-image" ) );
  QMenu *imageMenu = new QMenu( this );
  imageMenu->addAction( tr( "From file…" ), this, &KadasMainWindow::addLocalPicture );
  imageMenu->addAction( tr( "From URL…" ), this, &KadasMainWindow::addRemotePicture );
  actionAddImage->setMenu( imageMenu );
  connect( new QShortcut( QKeySequence( Qt::CTRL | Qt::Key_D, Qt::CTRL | Qt::Key_I ), this ), &QShortcut::activated, this, &KadasMainWindow::addLocalPicture );
  connect( new QShortcut( QKeySequence( Qt::CTRL | Qt::Key_D, Qt::CTRL | Qt::Key_U ), this ), &QShortcut::activated, this, &KadasMainWindow::addRemotePicture );

  KadasRibbonSplitButton *othersSplit = new KadasRibbonSplitButton( mToolButtonOthers, tr( "Others" ), QIcon( ":/kadas/icons/draw_pin" ), &sLastOtherTool, this );
  othersSplit->addAction( mActionPin );
  othersSplit->addAction( actionAddImage );
  othersSplit->addAction( mAnnotationIntegration->actionNewText() );
  othersSplit->addAction( mAnnotationIntegration->actionNewTextAlongLine() );
  othersSplit->addAction( mAnnotationIntegration->actionNewCoordinateCross() );
  othersSplit->finish();
  mRibbonSplitButtons = { markersSplit, shapesSplit, othersSplit };

  setActionToButton( mActionGuideGrid, mGuideGridButton, QKeySequence( Qt::CTRL | Qt::Key_D, Qt::CTRL | Qt::Key_G ), [this] {
    return new KadasMapToolGuideGrid( mMapCanvas, mLayerTreeView, mLayerTreeView->currentLayer() );
  } );

  setActionToButton( mActionBullseye, mBullseyeButton, QKeySequence( Qt::CTRL | Qt::Key_D, Qt::CTRL | Qt::Key_B ), [this] {
    return new KadasMapToolBullseye( mMapCanvas, mLayerTreeView, mLayerTreeView->currentLayer() );
  } );

  setActionToButton( mActionPaste, mPasteButton, QKeySequence( Qt::CTRL | Qt::Key_V ), [] { return kApp->paste(); } );
  mActionPaste->setEnabled( clipboardHasPastableContent() );

  setActionToButton( mActionDeleteItems, mDeleteItemsButton, QKeySequence(), [this] { return new KadasMapToolDeleteItems( mapCanvas() ); } );

  // Analysis tab
  setActionToButton( mActionDistance, mDistanceButton, QKeySequence( Qt::CTRL | Qt::Key_A, Qt::CTRL | Qt::Key_D ), [this] {
    return new KadasMapToolMeasure( mapCanvas(), KadasMapToolMeasure::MeasureMode::MeasureLine );
  } );

  setActionToButton( mActionArea, mAreaButton, QKeySequence( Qt::CTRL | Qt::Key_A, Qt::CTRL | Qt::Key_A ), [this] {
    return new KadasMapToolMeasure( mapCanvas(), KadasMapToolMeasure::MeasureMode::MeasurePolygon );
  } );

  setActionToButton( mActionCircle, mMeasureCircleButton, QKeySequence( Qt::CTRL | Qt::Key_A, Qt::CTRL | Qt::Key_C ), [this] {
    return new KadasMapToolMeasure( mapCanvas(), KadasMapToolMeasure::MeasureMode::MeasureCircle );
  } );

  setActionToButton( mActionProfile, mProfileButton, QKeySequence( Qt::CTRL | Qt::Key_A, Qt::CTRL | Qt::Key_P ), [this] { return new KadasMapToolHeightProfile( mapCanvas() ); } );

  setActionToButton( mActionSlope, mSlopeButton, QKeySequence( Qt::CTRL | Qt::Key_A, Qt::CTRL | Qt::Key_S ), [this] { return new KadasMapToolSlope( mapCanvas() ); } );

  setActionToButton( mActionHillshade, mHillshadeButton, QKeySequence( Qt::CTRL | Qt::Key_A, Qt::CTRL | Qt::Key_H ), [this] { return new KadasMapToolHillshade( mapCanvas() ); } );

  setActionToButton( mActionViewshed, mViewshedButton, QKeySequence( Qt::CTRL | Qt::Key_A, Qt::CTRL | Qt::Key_V ), [this] { return new KadasMapToolViewshed( mapCanvas() ); } );
  setActionToButton( mActionMinMax, mMinMaxButton, QKeySequence( Qt::CTRL | Qt::Key_A, Qt::CTRL | Qt::Key_M ), [this] { return new KadasMapToolMinMax( mapCanvas(), mActionViewshed, mActionProfile ); } );

  // GPS tab
  setActionToButton( mActionEnableGPS, mEnableGPSButton, QKeySequence( Qt::CTRL | Qt::Key_G, Qt::CTRL | Qt::Key_T ) );
  setActionToButton( mActionMoveWithGPS, mMoveWithGPSButton, QKeySequence( Qt::CTRL | Qt::Key_G, Qt::CTRL | Qt::Key_M ) );

  setActionToButton( mActionDrawWaypoint, mDrawWaypointButton, QKeySequence( Qt::CTRL | Qt::Key_G, Qt::CTRL | Qt::Key_W ) );
  setActionToButton( mActionDrawRoute, mDrawRouteButton, QKeySequence( Qt::CTRL | Qt::Key_G, Qt::CTRL | Qt::Key_R ) );
  setActionToButton( mActionImportGPX, mGpxImportButton, QKeySequence( Qt::CTRL | Qt::Key_G, Qt::CTRL | Qt::Key_I ) );
  setActionToButton( mActionExportGPX, mGpxExportButton, QKeySequence( Qt::CTRL | Qt::Key_G, Qt::CTRL | Qt::Key_E ) );

  // MSS tab
  setActionToButton( mActionMilx, mMilxButton, QKeySequence( Qt::CTRL | Qt::Key_M, Qt::CTRL | Qt::Key_S ) );
  setActionToButton( mActionSaveMilx, mSaveMilxButton, QKeySequence( Qt::CTRL | Qt::Key_M, Qt::CTRL | Qt::Key_E ) );
  setActionToButton( mActionMilxKmlExport, mMilxKmlExportButton, QKeySequence( Qt::CTRL | Qt::Key_M, Qt::CTRL | Qt::Key_K ) );
  setActionToButton( mActionLoadMilx, mLoadMilxButton, QKeySequence( Qt::CTRL | Qt::Key_M, Qt::CTRL | Qt::Key_I ) );

  // Settings tab
  setActionToButton( mActionPluginManager, mPluginManagerButton, QKeySequence( Qt::CTRL | Qt::Key_S, Qt::CTRL | Qt::Key_P ) );
  connect( mActionPluginManager, &QAction::toggled, this, &KadasMainWindow::showPluginManager );
  connect( mRibbonWidget, &QTabWidget::currentChanged, [this] { mActionPluginManager->setChecked( false ); } );

  //help tab
  setActionToButton( mActionHelp, mHelpButton );
  connect( mActionHelp, &QAction::triggered, this, &KadasMainWindow::showHelp );

  setActionToButton( mActionAbout, mAboutButton );
  if ( KadasNewsPopup::isConfigured() )
  {
    setActionToButton( mActionNewsletter, mNewsletterButton );
    connect( mActionNewsletter, &QAction::triggered, this, &KadasMainWindow::showNewsletter );
  }
  else
  {
    mNewsletterButton->hide();
  }

  if ( KadasFeedback::isConfigured() )
  {
    setActionToButton( mActionFeedback, mFeedbackButton );
    connect( mActionFeedback, &QAction::triggered, this, &KadasMainWindow::showFeedback );
  }
  else
  {
    mFeedbackButton->hide();
  }
}

void KadasMainWindow::setActionToButton( QAction *action, QToolButton *button, const QKeySequence &shortcut, const std::function<QgsMapTool *()> &toolFactory )
{
  button->setDefaultAction( action );
  button->setIconSize( QSize( 32, 32 ) );
  if ( toolFactory )
  {
    button->setCheckable( action->isCheckable() );
    if ( button->isCheckable() )
    {
      connect( action, &QAction::toggled, this, [this, toolFactory, action]( bool active ) {
        if ( active )
        {
          mMapCanvas->unsetMapTool( mapCanvas()->mapTool() );
          QgsMapTool *tool = toolFactory();
          if ( tool )
          {
            tool->setAction( action );
            mMapCanvas->setMapTool( tool );
          }
          else
          {
            action->setChecked( false );
          }
        }
        else if ( mMapCanvas->mapTool() && mMapCanvas->mapTool()->action() == action )
        {
          mMapCanvas->unsetMapTool( mapCanvas()->mapTool() );
        }
      } );
    }
    else
    {
      connect( action, &QAction::triggered, this, [this, toolFactory] { mMapCanvas->setMapTool( toolFactory() ); } );
    }
  }
  if ( !shortcut.isEmpty() )
  {
    connect( new QShortcut( shortcut, this ), &QShortcut::activated, action, &QAction::trigger );
  }
}

QWidget *KadasMainWindow::addRibbonTab( const QString &name )
{
  QWidget *widget = new QWidget( mRibbonWidget );
  widget->setLayout( new QHBoxLayout() );
  widget->layout()->setContentsMargins( 0, 0, 0, 0 );
  widget->layout()->setSpacing( 6 );
  widget->layout()->addItem( new QSpacerItem( 1, 1, QSizePolicy::Expanding ) );
  mRibbonWidget->addTab( widget, name );
  return widget;
}

KadasRibbonButton *KadasMainWindow::addRibbonButton( QWidget *tabWidget )
{
  KadasRibbonButton *button = new KadasRibbonButton();
  button->setObjectName( QUuid::createUuid().toString() );
  button->setMinimumSize( QSize( 0, 80 ) );
  button->setMaximumSize( QSize( 80, 80 ) );
  button->setIconSize( QSize( 32, 32 ) );

  QSizePolicy sizePolicy( QSizePolicy::MinimumExpanding, QSizePolicy::Fixed );
  sizePolicy.setHorizontalStretch( 0 );
  sizePolicy.setVerticalStretch( 0 );
  sizePolicy.setHeightForWidth( button->sizePolicy().hasHeightForWidth() );
  button->setSizePolicy( sizePolicy );
  button->installEventFilter( this );

  QHBoxLayout *layout = dynamic_cast<QHBoxLayout *>( tabWidget->layout() );
  layout->insertWidget( layout->count() - 1, button );
  return button;
}

void KadasMainWindow::addActionToTab( QAction *action, QWidget *tabWidget )
{
  KadasRibbonButton *button = addRibbonButton( tabWidget );
  button->setText( action->text() );
  setActionToButton( action, button, QKeySequence() );

  if ( action->objectName().isEmpty() )
  {
    action->setObjectName( QUuid::createUuid().toString() );
  }
  mAddedActions.insert( action->objectName(), action );
}

void KadasMainWindow::addMenuButtonToTab( const QString &text, const QIcon &icon, QMenu *menu, QWidget *tabWidget )
{
  KadasRibbonButton *button = addRibbonButton( tabWidget );
  button->setText( text );
  button->setIcon( icon );
  button->setMenu( menu );
  button->setPopupMode( QToolButton::InstantPopup );
}

void KadasMainWindow::removeActionFromTab( QAction *action, QWidget *tabWidget )
{
  for ( QObject *obj : tabWidget->children() )
  {
    KadasRibbonButton *b = dynamic_cast<KadasRibbonButton *>( obj );
    if ( b && b->defaultAction() == action )
    {
      mAddedActions.remove( action->objectName() );
      delete b;
      return;
    }
  }
}

void KadasMainWindow::removeMenuButtonFromTab( QMenu *menu, QWidget *tabWidget )
{
  for ( QObject *obj : tabWidget->children() )
  {
    KadasRibbonButton *b = dynamic_cast<KadasRibbonButton *>( obj );
    if ( b && b->menu() == menu )
    {
      delete b;
      return;
    }
  }
}

QMenu *KadasMainWindow::pluginsMenu()
{
  if ( !mPluginsToolButton )
  {
    mPluginsToolButton = new QToolButton();
    mPluginsToolButton->setObjectName( "mPluginsToolButton" );
    mPluginsToolButton->setMenu( new QMenu() );
    mPluginsToolButton->setPopupMode( QToolButton::InstantPopup );
    mRibbonWidget->setCornerWidget( mPluginsToolButton );
  }
  return mPluginsToolButton->menu();
}

void KadasMainWindow::toggleLayerTree()
{
  if ( mLayersWidget->isVisible() )
  {
    mLeftPanelHost->removePanel( mLayersWidget );
    mLayersWidget->setVisible( false );
    mLayerTreeViewButton->setIcon( QIcon( ":/kadas/icons/layertree_folded" ) );
    mLayerTreeViewButton->setFixedSize( 40, 40 );
  }
  else
  {
    mLeftPanelHost->addPanel( mLayersWidget );
    mLayersWidget->setVisible( true );
    mLayerTreeViewButton->setIcon( QIcon( ":/kadas/icons/leftarrow" ) );
    mLayerTreeViewButton->setFixedSize( 20, 40 );
  }
}

void KadasMainWindow::toggleFullscreen()
{
  if ( !mFullscreen )
  {
    mRibbonWidget->setMaximumHeight( 45 );
    mFavoriteBackgroundWidget->hide();
    mFavoritesSearchBackgroundWidget->layout()->setContentsMargins( 0, 0, 0, 0 );
    mFullscreen = true;
    mRibbonbarButton->setIcon( QIcon( ":/kadas/icons/downarrow" ) );
  }
  else
  {
    mRibbonWidget->setMaximumHeight( QWIDGETSIZE_MAX );
    mFavoriteBackgroundWidget->show();
    mFavoritesSearchBackgroundWidget->layout()->setContentsMargins( 0, 10, 0, 10 );
    mFullscreen = false;
    mRibbonbarButton->setIcon( QIcon( ":/kadas/icons/uparrow" ) );
  }
}

void KadasMainWindow::endFullscreen()
{
  if ( mFullscreen )
  {
    toggleFullscreen();
  }
}

void KadasMainWindow::checkOnTheFlyProjection()
{
  mInfoBar->popWidget( mReprojMsgItem.data() );
  QString destAuthId = mMapCanvas->mapSettings().destinationCrs().authid();
  QStringList reprojLayers;
  // Look at legend interface instead of maplayerregistry, to only check layers
  // the user can actually see
  for ( QgsMapLayer *layer : mMapCanvas->layers() )
  {
    if ( layer->type() != Qgis::LayerType::Plugin && !layer->crs().authid().startsWith( "USER:" ) && layer->crs().authid() != destAuthId )
    {
      reprojLayers.append( layer->name() );
    }
  }
  if ( !reprojLayers.isEmpty() )
  {
    //    mReprojMsgItem = new QgsMessageBarItem( tr( "On the fly projection enabled" ), tr( "The following layers are being reprojected to the selected CRS: %1. Performance may suffer." ).arg( reprojLayers.join( ", " ) ), Qgis::Info, 10, this );
    //    mInfoBar->pushItem( mReprojMsgItem.data() );
  }
}

void KadasMainWindow::zoomFull()
{
  // Block scale combobox signals, as the scale changed signals redundantly changes the map extent
  mStatusBar->scaleCombo()->blockSignals( true );
  mMapCanvas->zoomToFullExtent();
  mStatusBar->scaleCombo()->blockSignals( false );
}

void KadasMainWindow::zoomIn()
{
  // Block scale combobox signals, as the scale changed signals redundantly changes the map extent
  mStatusBar->scaleCombo()->blockSignals( true );
  mMapCanvas->zoomIn();
  mStatusBar->scaleCombo()->blockSignals( false );
}

void KadasMainWindow::zoomNext()
{
  // Block scale combobox signals, as the scale changed signals redundantly changes the map extent
  mStatusBar->scaleCombo()->blockSignals( true );
  mMapCanvas->zoomToNextExtent();
  mStatusBar->scaleCombo()->blockSignals( false );
}

void KadasMainWindow::zoomOut()
{
  // Block scale combobox signals, as the scale changed signals redundantly changes the map extent
  mStatusBar->scaleCombo()->blockSignals( true );
  mMapCanvas->zoomOut();
  mStatusBar->scaleCombo()->blockSignals( false );
}

void KadasMainWindow::zoomPrev()
{
  // Block scale combobox signals, as the scale changed signals redundantly changes the map extent
  mStatusBar->scaleCombo()->blockSignals( true );
  mMapCanvas->zoomToPreviousExtent();
  mStatusBar->scaleCombo()->blockSignals( false );
}

void KadasMainWindow::zoomToLayerExtent()
{
  mLayerTreeView->defaultActions()->zoomToLayers( mMapCanvas );
}

void KadasMainWindow::showSourceSelectDialog( const QString &providerName )
{
  QgsSourceSelectProvider *provider = QgsGui::instance()->sourceSelectProviderRegistry()->providerByName( providerName );
  if ( !provider )
  {
    return;
  }
  QgsAbstractDataSourceWidget *dialog = provider->createDataSourceWidget( this, QgsGuiUtils::ModalDialogFlags, QgsProviderRegistry::WidgetMode::Standalone );
  if ( !dialog )
  {
    return;
  }
  dialog->setMapCanvas( mMapCanvas );
  dialog->setAttribute( Qt::WA_DeleteOnClose );
  // Source select widgets are designed to be embedded in QGIS' data source manager, which provides the
  // outer padding, so their top-level layout has zero margins. Restore the style's dialog margins when standalone.
  if ( QLayout *layout = dialog->layout() )
  {
    layout->unsetContentsMargins();
  }
  QString sourceProvider = provider->providerKey();
  // TODO
  //  connect(dialog, &QgsAbstractDataSourceWidget::addDatabaseLayers, kApp, &KadasApplication::addDatabaseLayers);
  //  connect(dialog, &QgsAbstractDataSourceWidget::addMeshLayer, kApp, &KadasApplication::addMeshLayer);
  connect( dialog, &QgsAbstractDataSourceWidget::addLayer, kApp, [sourceProvider]( Qgis::LayerType type, const QString &uri, const QString &baseName, const QString &providerKey ) {
    switch ( type )
    {
      case Qgis::LayerType::Raster:
        kApp->addRasterLayer( uri, baseName, providerKey );
        break;
      case Qgis::LayerType::Vector:
        kApp->addVectorLayer( uri, baseName, !providerKey.isEmpty() ? providerKey : sourceProvider );
        break;
      case Qgis::LayerType::VectorTile:
        kApp->addVectorTileLayer( uri, baseName );
        break;
      case Qgis::LayerType::TiledScene:
        kApp->addTiledSceneLayer( uri, baseName, providerKey );
        break;
      default:
        kApp->mainWindow()->messageBar()->pushWarning( tr( "Add layer" ), tr( "Layer type not supported" ) );
        break;
    }
  } );
  connect( dialog, &QgsAbstractDataSourceWidget::addLayer, dialog, &QDialog::accept );
  connect( dialog, &QgsAbstractDataSourceWidget::addVectorLayers, kApp, []( const QStringList &layerUris, const QString &enc, const QString &dataSourceType ) {
    kApp->addVectorLayers( layerUris, enc, dataSourceType );
  } );
  connect( dialog, &QgsAbstractDataSourceWidget::addVectorLayers, dialog, &QDialog::accept );
  connect( dialog, &QgsAbstractDataSourceWidget::addRasterLayers, []( const QStringList &layerUris ) { kApp->addRasterLayers( layerUris ); } );
  connect( dialog, &QgsAbstractDataSourceWidget::addRasterLayers, dialog, &QDialog::accept );

  dialog->exec();
}

void KadasMainWindow::setMapScale()
{
  mMapCanvas->zoomScale( mStatusBar->scaleCombo()->scale() );
}

void KadasMainWindow::toggleScaleLock( bool active )
{
  mStatusBar->scaleLockButton()->setIcon( active ? QgsApplication::getThemeIcon( "/locked.svg" ) : QgsApplication::getThemeIcon( "/unlocked.svg" ) );
  mMapCanvas->setScaleLocked( mStatusBar->scaleLockButton()->isChecked() );
  mStatusBar->scaleCombo()->setEnabled( !mStatusBar->scaleLockButton()->isChecked() );
}

void KadasMainWindow::setMapMagnifier( double value )
{
  mMapCanvas->blockSignals( true );
  mMapCanvas->setMagnificationFactor( value / 100. );
  mMapCanvas->blockSignals( false );
}

void KadasMainWindow::resetMagnification()
{
  mStatusBar->magnifierSpinBox()->clear();
}

void KadasMainWindow::showScale( double scale )
{
  mStatusBar->scaleCombo()->setScale( scale );
}

void KadasMainWindow::switchToTabForTool( QgsMapTool *tool )
{
  if ( tool && tool->action() )
  {
    for ( QObject *obj : tool->action()->associatedObjects() )
    {
      QWidget *widget = qobject_cast<QWidget *>( obj );
      if ( dynamic_cast<KadasRibbonButton *>( widget ) )
      {
        for ( int i = 0, n = mRibbonWidget->count(); i < n; ++i )
        {
          if ( mRibbonWidget->widget( i )->findChild<QWidget *>( widget->objectName() ) )
          {
            mRibbonWidget->blockSignals( true );
            mRibbonWidget->setCurrentIndex( i );
            mRibbonWidget->blockSignals( false );
            break;
          }
        }
      }
    }
    // If action is not associated to a kadas button, try with the annotation and gpx route editor
    if ( tool->action()->parent() == mAnnotationIntegration )
    {
      mRibbonWidget->blockSignals( true );
      mRibbonWidget->setCurrentWidget( mDrawTab );
      mRibbonWidget->blockSignals( false );
    }
    else if ( tool->action()->parent() == mGpxIntegration )
    {
      mRibbonWidget->blockSignals( true );
      mRibbonWidget->setCurrentWidget( mGpsTab );
      mRibbonWidget->blockSignals( false );
    }
  }
  // Nothing found, do nothing
}

void KadasMainWindow::showProjectSelectionWidget()
{
  mProjectTemplateDialog->exec();
}

void KadasMainWindow::onLanguageChanged( int idx )
{
  QString locale = mLanguageCombo->itemData( idx ).toString();
  if ( locale.isEmpty() )
  {
    QgsSettings().setValue( "/locale/overrideFlag", false );
    QgsSettings().setValue( "/locale/userLocale", QLocale::system().name() );
  }
  else
  {
    QgsSettings().setValue( "/locale/overrideFlag", true );
    QgsSettings().setValue( "/locale/userLocale", locale );
  }
  QMessageBox::information( this, tr( "Language Changed" ), tr( "The language will be changed at the next program launch." ) );
}

void KadasMainWindow::onDecimalPlacesChanged( int places )
{
  QgsSettings().setValue( "/kadas/measure_decimals", places );
}

void KadasMainWindow::onSnappingChanged( bool enabled )
{
  KadasSnapping::setEnabled( enabled );
}

void KadasMainWindow::onSnappingToleranceChanged( int tolerance )
{
  KadasSnapping::setTolerancePixels( tolerance );
  KadasSnapping::applyCanvasConfig( mMapCanvas );
}

void KadasMainWindow::onNumericInputCheckboxToggled( bool checked )
{
  KadasSettingsTree::settingsShowNumericInput->setValue( checked );
}

void KadasMainWindow::showFavoriteContextMenu( const QPoint &pos )
{
  KadasRibbonButton *button = qobject_cast<KadasRibbonButton *>( QObject::sender() );
  QMenu menu;
  QAction *removeAction = menu.addAction( tr( "Remove" ) );
  if ( menu.exec( button->mapToGlobal( pos ) ) == removeAction )
  {
    QgsSettings().setValue( "/kadas/favoriteAction/" + button->objectName(), "" );
    button->setText( tr( "Favorite" ) );
    button->setIcon( QIcon( ":/kadas/icons/favorite" ) );
    button->setDefaultAction( 0 );
    button->setIconSize( QSize( 16, 16 ) );
    button->setEnabled( false );
  }
}

KadasCatalogLayerSource KadasMainWindow::catalogLayerSource( const QgsMimeDataUtils::Uri &uri, const QVariantList &sublayers ) const
{
  if ( sublayers.size() > 1 )
  {
    // Such an entry is added as a whole group of layers (see addCatalogLayer);
    // what a preview of that should show is a separate question, so there is none.
    return KadasCatalogLayerSource();
  }

  const QString adjustedUri = KadasCatalogLayerSource::adjustUri( uri, mMapCanvas->mapSettings().destinationCrs() );
  const QVariant sublayerId = sublayers.size() == 1 ? sublayers[0].toMap().value( QStringLiteral( "id" ) ) : QVariant();
  return KadasCatalogLayerSource::resolve( uri.providerKey, adjustedUri, sublayerId, uri.name );
}

QgsMapLayer *KadasMainWindow::addCatalogLayerSource( const KadasCatalogLayerSource &source, bool adjustInsertionPoint )
{
  switch ( source.type )
  {
    case KadasCatalogLayerSource::Type::Raster:
      return kApp->addRasterLayer( source.uri, source.name, source.providerKey, false, 0, adjustInsertionPoint );

    case KadasCatalogLayerSource::Type::Vector:
      return kApp->addVectorLayer( source.uri, source.name, source.providerKey, false, 0, adjustInsertionPoint );

    case KadasCatalogLayerSource::Type::VectorTile:
      return kApp->addVectorTileLayer( source.uri, source.name, false, true, 0, adjustInsertionPoint );

    case KadasCatalogLayerSource::Type::Unknown:
      return nullptr;
  }
  return nullptr;
}

void KadasMainWindow::addCatalogLayer( const QgsMimeDataUtils::Uri &uri, const QString &metadataUrl, const QVariantList &sublayers, bool atInsertionPoint )
{
  // The real layer takes over from here; a preview of it on top would only
  // draw the same thing twice.
  mCatalogPreview->clear();

  // Track the layers added below, to select the last one afterwards
  QgsMapLayer *addedLayer = nullptr;
  const QMetaObject::Connection addedConnection
    = connect( QgsProject::instance()->layerTreeRegistryBridge(), &QgsLayerTreeRegistryBridge::addedLayersToLayerTree, this, [&addedLayer]( const QList<QgsMapLayer *> &layers ) {
        if ( !layers.isEmpty() )
        {
          addedLayer = layers.last();
        }
      } );

  const QString adjustedUri = KadasCatalogLayerSource::adjustUri( uri, mMapCanvas->mapSettings().destinationCrs() );

  if ( sublayers.size() == 1 )
  {
    // If there is exactly one sublayer, add it directly
    const QVariantMap sublayer = sublayers[0].toMap();
    QgsMapLayer *layer = addCatalogLayerSource( KadasCatalogLayerSource::resolve( uri.providerKey, adjustedUri, sublayer["id"], uri.name ), !atInsertionPoint );
    if ( layer )
    {
      layer->serverProperties()->setMetadataUrls( { QgsServerMetadataUrlProperties::MetadataUrl( metadataUrl ) } );
    }
  }
  else if ( !sublayers.isEmpty() )
  {
    struct Entry
    {
        //! Sublayer id as listed: a number for ArcGIS services, a layer name for WMS
        QVariant id;
        QString name;
        QString parentKey;
        //! Index of the parent entry, -1 for a top level entry
        int parent = -1;
        //! Indices of the child entries, in listed order
        QList<int> children;
        QgsLayerTreeGroup *group = nullptr;
    };
    QList<Entry> entries;
    QHash<QString, int> indexByKey;

    // First pass: collect the entries, keyed by their id as a string so that
    // both numeric and named ids match their children's parent ids. A repeated
    // id keeps its first entry.
    for ( const QVariant &variant : sublayers )
    {
      const QVariantMap sublayer = variant.toMap();
      const QString key = sublayer["id"].toString();
      if ( indexByKey.contains( key ) )
      {
        continue;
      }
      indexByKey.insert( key, entries.size() );
      Entry entry;
      entry.id = sublayer["id"];
      entry.name = sublayer["name"].toString();
      entry.parentKey = sublayer["parentLayerId"].toString();
      entries.append( entry );
    }

    // Link the entries to their parents, once they are all known: providers do
    // not necessarily list a parent before its children. An entry whose parent
    // is not listed is top level.
    QList<int> topLevel;
    for ( int i = 0, n = entries.size(); i < n; ++i )
    {
      const int parent = indexByKey.value( entries[i].parentKey, -1 );
      if ( parent >= 0 && parent != i )
      {
        entries[i].parent = parent;
        entries[parent].children.append( i );
      }
      else
      {
        topLevel.append( i );
      }
    }

    // Visit the entries parent first, so that each group exists before its
    // children are added, keeping the listed order among siblings.
    QList<int> ordered;
    QList<int> pending( topLevel.crbegin(), topLevel.crend() );
    while ( !pending.isEmpty() )
    {
      const int i = pending.takeLast();
      ordered.append( i );
      for ( auto it = entries[i].children.crbegin(); it != entries[i].children.crend(); ++it )
      {
        pending.append( *it );
      }
    }

    // The top level items go at the drop row, or else above the topmost data
    // layer or group of the project, like single layers do.
    QgsLayerTreeRegistryBridge *bridge = QgsProject::instance()->layerTreeRegistryBridge();
    QgsLayerTreeGroup *topGroup = mLayerTreeView->layerTreeModel()->rootGroup();
    int topPosition = 0;
    if ( atInsertionPoint )
    {
      const QgsLayerTreeRegistryBridge::InsertionPoint dropPoint = bridge->layerInsertionPoint();
      topGroup = dropPoint.group;
      topPosition = dropPoint.position;
    }
    else
    {
      topPosition = kApp->computeLayerGroupInsertionOffset( topGroup );
    }
    // If there are more than one top level items, add an extra enclosing group
    QgsLayerTreeGroup *enclosingGroup = nullptr;
    if ( topLevel.size() > 1 )
    {
      enclosingGroup = topGroup->insertGroup( topPosition, uri.name );
      topGroup = enclosingGroup;
      topPosition = 0;
    }

    // Second pass: add groups/layers
    for ( const int i : std::as_const( ordered ) )
    {
      Entry &entry = entries[i];
      const bool isTopLevel = entry.parent < 0;
      QgsLayerTreeGroup *parentGroup = isTopLevel ? topGroup : entries[entry.parent].group;
      const int position = isTopLevel ? topPosition : parentGroup->children().count();
      const int childCountBefore = parentGroup->children().count();
      if ( entry.children.isEmpty() )
      {
        // This block builds the group hierarchy itself and sets an explicit
        // insertion point for every leaf, so the add*Layer() calls below pass
        // adjustInsertionPoint = false to honor it instead of recomputing the
        // default offset.
        bridge->setLayerInsertionPoint( QgsLayerTreeRegistryBridge::InsertionPoint( parentGroup, position ) );

        QgsMapLayer *layer = addCatalogLayerSource( KadasCatalogLayerSource::resolve( uri.providerKey, adjustedUri, entry.id, entry.name ), false );
        if ( layer )
        {
          layer->serverProperties()->setMetadataUrls( { QgsServerMetadataUrlProperties::MetadataUrl( metadataUrl ) } );
        }
      }
      else
      {
        entry.group = parentGroup->insertGroup( position, entry.name );
      }
      if ( isTopLevel )
      {
        // Count what actually landed, so that a layer which failed to load
        // leaves no gap before the next top level item.
        topPosition += parentGroup->children().count() - childCountBefore;
      }
    }

    // Remove the groups none of whose layers could be added, children first
    for ( auto it = ordered.crbegin(); it != ordered.crend(); ++it )
    {
      QgsLayerTreeGroup *group = entries[*it].group;
      if ( group && group->children().isEmpty() )
      {
        QgsLayerTree::toGroup( group->parent() )->removeChildNode( group );
      }
    }
    if ( enclosingGroup && enclosingGroup->children().isEmpty() )
    {
      QgsLayerTree::toGroup( enclosingGroup->parent() )->removeChildNode( enclosingGroup );
    }
  }
  else
  {
    // No sublayers: the entry itself is the layer.
    QgsMapLayer *layer = addCatalogLayerSource( KadasCatalogLayerSource::resolve( uri.providerKey, adjustedUri, QVariant(), uri.name ), !atInsertionPoint );
    if ( layer )
    {
      layer->serverProperties()->setMetadataUrls( { QgsServerMetadataUrlProperties::MetadataUrl( metadataUrl ) } );
    }
  }
  // Reset insertion point
  QgsProject::instance()->layerTreeRegistryBridge()->setLayerInsertionPoint( QgsLayerTreeRegistryBridge::InsertionPoint( mLayerTreeView->layerTreeModel()->rootGroup(), 0 ) );

  disconnect( addedConnection );
  if ( addedLayer )
  {
    mLayerTreeView->setCurrentLayer( addedLayer );
  }
}

void KadasMainWindow::checkLayerProjection( QgsMapLayer *layer )
{
  if ( layer->crs().authid().startsWith( "USER:" ) )
  {
    QPushButton *btn = new QPushButton( tr( "Manually set projection" ) );
    btn->setFlat( true );
    QgsMessageBarItem *item
      = new QgsMessageBarItem( tr( "Unknown layer projection" ), tr( "The projection of the layer %1 could not be recognized, its features might be misplaced." ).arg( layer->name() ), btn, Qgis::Warning, messageTimeout() );
    connect( btn, &QPushButton::clicked, [=, this] {
      mInfoBar->popWidget( item );
      kApp->showLayerProperties( layer );
    } );
    mInfoBar->pushItem( item );
  }
}

void KadasMainWindow::checkLayerTemporalCapabilities( QgsMapLayer *layer )
{
  if ( !layer->dataProvider() )
    return;

  QgsDataProviderTemporalCapabilities *temporalCapabilities = layer->dataProvider()->temporalCapabilities();

  if ( !temporalCapabilities )
    return;

  if ( !temporalCapabilities->hasTemporalCapabilities() )
    return;

  if ( !layer->temporalProperties() )
    return;

  if ( layer->temporalProperties()->isActive() )
    return;

  layer->temporalProperties()->setIsActive( true );
}

// Needs to be done after adding a catalog layer to ensure that the
// parameter IgnoreReportedLayerExtents is activated
void KadasMainWindow::checkWMSLayerIgnoreReportedExtents( QgsMapLayer *layer )
{
  QgsDataProvider *provider = layer->dataProvider();

  if ( !provider )
    return;

  if ( layer->providerType().toLower() != "wms" )
    return;

  QgsDataSourceUri uri = provider->uri();
  uri.setParam( QStringLiteral( "IgnoreReportedLayerExtents" ), QStringLiteral( "1" ) );
  provider->setUri( uri );
}

void KadasMainWindow::layerTreeViewDoubleClicked( const QModelIndex & /*index*/ )
{
  QgsMapLayer *layer = mLayerTreeView->currentLayer();
  if ( layer )
  {
    kApp->showLayerProperties( layer );
  }
}

int KadasMainWindow::messageTimeout() const
{
  return QgsSettings().value( QStringLiteral( "qgis/messageTimeout" ), 5 ).toInt();
}

QgsMapTool *KadasMainWindow::addPinTool()
{
  KadasAnnotationItemController *controller = KadasAnnotationControllerRegistry::instance()->controllerFor( KadasPinAnnotationItem::itemTypeId() );
  if ( !mLastPinLayer )
  {
    mLastPinLayer = KadasAnnotationLayerRegistry::getOrCreateAnnotationLayer( KadasAnnotationLayerRegistry::StandardLayer::PinsLayer );
  }
  if ( !controller || !mLastPinLayer )
    return nullptr;
  auto *tool = new KadasMapToolEditAnnotationItem( mapCanvas(), controller, mLastPinLayer );
  tool->setMultipart( false );
  // Picking another layer in the tool's chooser makes it the default the next
  // time the pin tool is opened.
  connect( tool, &KadasMapToolEditAnnotationItem::targetLayerChanged, this, [this]( QgsAnnotationLayer *target ) { mLastPinLayer = target; } );
  return tool;
}

void KadasMainWindow::addLocalPicture()
{
  // Choosing Image switches intent away from the previous tool: deactivate it
  // now so that cancelling the dialog leaves no tool active (a map click then
  // does nothing instead of, e.g., dropping another pin).
  if ( QgsMapTool *tool = mMapCanvas->mapTool() )
    mMapCanvas->unsetMapTool( tool );

  QString lastDir = QgsSettings().value( "/UI/lastImportExportDir", "." ).toString();
  QSet<QString> formats;
  for ( const QByteArray &format : QImageReader::supportedImageFormats() )
  {
    formats.insert( QString( "*.%1" ).arg( QString( format ).toLower() ) );
  }
  formats.insert( "*.svg" ); // Ensure svg is present

  QString filter = QString( "Images (%1)" ).arg( QStringList( formats.values() ).join( " " ) );
  QString filename = QFileDialog::getOpenFileName( this, tr( "Select Image" ), lastDir, filter );
  if ( filename.isEmpty() )
  {
    return;
  }
  QgsSettings().setValue( "/UI/lastImportExportDir", QFileInfo( filename ).absolutePath() );

  QPair<QString, QgsAnnotationLayer *> pair = kApp->addImageItem( filename );
  if ( pair.second )
    mMapCanvas->setMapTool( new KadasMapToolEditAnnotationItem( mapCanvas(), pair.second, pair.first ) );
}

void KadasMainWindow::addRemotePicture()
{
  // See addLocalPicture(): deactivate the previous tool so cancelling leaves no
  // active tool.
  if ( QgsMapTool *tool = mMapCanvas->mapTool() )
    mMapCanvas->unsetMapTool( tool );

  QDialog dialog;
  QGridLayout *layout = new QGridLayout();
  dialog.setLayout( layout );

  QLineEdit *urlLineEdit = new QLineEdit();
  QLabel *statusLabel = new QLabel();
  QDialogButtonBox *bbox = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel );
  connect( bbox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
  connect( bbox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );

  layout->addWidget( new QLabel( "Image URL:" ), 0, 0, 1, 1 );
  layout->addWidget( urlLineEdit, 0, 1, 1, 1 );
  layout->addWidget( statusLabel, 1, 0, 1, 2 );
  layout->addWidget( bbox, 2, 0, 1, 2 );

  while ( dialog.exec() == QDialog::Accepted )
  {
    QString url = urlLineEdit->text().simplified();
    if ( url.isEmpty() )
    {
      continue;
    }
    statusLabel->setText( tr( "Downloading..." ) );
    dialog.setEnabled( false );

    QNetworkRequest request = QNetworkRequest( QUrl( url ) );

    QgsBlockingNetworkRequest newReq;
    const QgsBlockingNetworkRequest::ErrorCode errorCode = newReq.get( request, false );

    if ( errorCode != QgsBlockingNetworkRequest::NoError )
    {
      statusLabel->setText( tr( "Unable to download image (%1)." ).arg( newReq.errorMessage() ) );
      dialog.setEnabled( true );
      continue;
    }

    QTemporaryFile tempfile;
    tempfile.setAutoRemove( true );
    if ( !tempfile.open() )
    {
      statusLabel->setText( tr( "Unable to save downloaded image" ) );
      dialog.setEnabled( true );
      continue;
    }

    tempfile.write( newReq.reply().content() );
    tempfile.flush();

    QPair<QString, QgsAnnotationLayer *> pair = kApp->addImageItem( tempfile.fileName() );
    if ( pair.second )
      mMapCanvas->setMapTool( new KadasMapToolEditAnnotationItem( mapCanvas(), pair.second, pair.first ) );
    break;
  }
}

void KadasMainWindow::setElevationControllerRangeFromHeightmap()
{
  for ( KadasMapWidget *mapWidget : mMapWidgetManager->mapWidgets() )
  {
    mapWidget->setElevationController();
  }

  QString layerid = QgsProject::instance()->readEntry( "Heightmap", "layer" );
  QgsMapLayer *layer = QgsProject::instance()->mapLayer( layerid );
  if ( !layer || layer->type() != Qgis::LayerType::Raster )
  {
    delete mElevationController;
    mElevationController = nullptr;
    updateElevationControllerVisibility();

    return;
  }


  if ( !mElevationController )
  {
    mElevationController = new QgsElevationControllerWidget( this );
    mElevationController->setMapCanvas( mMapCanvas );
    KadasMapWidget::adjustElevationControllerLayout( mElevationController );
    connect( mElevationController, &QgsElevationControllerWidget::rangeChanged, this, &KadasMainWindow::setCanvasZRange );
    mElevationControllerFrame->layout()->addWidget( mElevationController );
  }


  // Use QGIS' elevation utils as the single source of truth for the range. For
  // a raster elevation surface this samples the band statistics rather than
  // reading every pixel.
  const QgsDoubleRange range = QgsElevationUtils::calculateZRangeForLayers( { layer } );
  if ( !range.isInfinite() && !range.isEmpty() )
  {
    // expand to round values, matching what the controller's own limits menu does
    const QgsDoubleRange rounded = QgsMathUtils::roundedRange( range );
    mElevationController->setRangeLimits( rounded );
    mElevationController->setRange( rounded );
  }

  updateElevationControllerVisibility();
}

void KadasMainWindow::updateElevationControllerVisibility()
{
  // hiding the heightmap alone does not retire the controller, it still filters any
  // other elevation layer left on the map
  const bool hasElevationLayer = mElevationController && KadasMapWidget::hasVisibleElevationLayer( mMapCanvas );
  mElevationControllerFrame->setVisible( hasElevationLayer );

  // a hidden controller must not keep filtering the map, the user has no way to undo it.
  // the range itself is kept, so showing the controller again restores the filter as it was
  setCanvasZRange( hasElevationLayer ? mElevationController->range() : QgsDoubleRange() );
}

void KadasMainWindow::addCustomDropHandler( QgsCustomDropHandler *handler )
{
  mCustomDropHandlers.append( handler );
}

void KadasMainWindow::removeCustomDropHandler( QgsCustomDropHandler *handler )
{
  mCustomDropHandlers.removeAll( handler );
}

void KadasMainWindow::showPluginManager( bool show )
{
  if ( show )
    mPluginManager->adjustSize();

  mPluginManager->setVisible( show );
}

void KadasMainWindow::showAuthenticatedUser( const QString &user )
{
  mLabelUsername->setText( user.isEmpty() ? "" : QString( "<small>%1<br />%2</small>" ).arg( tr( "Authenticated as:" ), user ) );
}

void KadasMainWindow::updateBgLayerZoomResolutions() const
{
  QList<double> resolutions;
  const QList<QgsMapLayer *> layers = mMapCanvas->layers();
  for ( auto it = layers.rbegin(), itEnd = layers.rend(); it != itEnd; ++it )
  {
    QgsMapLayer *layer = *it;

    QgsRasterLayer *rasterLayer = dynamic_cast<QgsRasterLayer *>( layer );
    if ( !rasterLayer )
    {
      continue;
    }

    QgsRasterDataProvider *currentProvider = rasterLayer->dataProvider();
    if ( !currentProvider )
    {
      continue;
    }

    // layer must not be reprojected
    if ( currentProvider->crs() != mMapCanvas->mapSettings().destinationCrs() )
    {
      continue;
    }

    if ( currentProvider->name().compare( "wms", Qt::CaseInsensitive ) == 0 )
    {
      //property 'resolutions' for wmts layers
      resolutions = rasterLayer->dataProvider()->nativeResolutions();
    }
    else if ( currentProvider->name().compare( "gdal", Qt::CaseInsensitive ) == 0 )
    {
      QgsRectangle extent = currentProvider->extent();

      GDALDatasetH ds = Kadas::gdalOpenForLayer( rasterLayer );
      GDALRasterBandH band = GDALGetRasterBand( ds, 1 );
      int count = GDALGetOverviewCount( band );
      for ( int i = 0; i < count; ++i )
      {
        GDALRasterBandH overview = GDALGetOverview( band, i );
        int xDim = GDALGetRasterBandXSize( overview );
        resolutions.append( extent.width() / xDim );
      }
      GDALClose( ds );
    }
    if ( !resolutions.isEmpty() )
    {
      break;
    }
  }
  if ( !resolutions.isEmpty() )
  {
    mMapCanvas->setZoomResolutions( resolutions );

    QStringList scales;
    double refRes = 0.0254 / mMapCanvas->mapSettings().outputDpi();
    for ( double resolution : resolutions )
    {
      double scale = resolution / refRes;
      scales.append( QgsScaleComboBox::toString( scale ) );
    }
    mStatusBar->scaleCombo()->updateScales( scales );
  }
  else
  {
    mStatusBar->scaleCombo()->updateScales( QStringList() ); // default scales
  }
}

void KadasMainWindow::showHelp() const
{
  mHelpViewer->showHelp();
}

void KadasMainWindow::showNewsletter()
{
  KadasNewsPopup::showIfNewsAvailable( true );
}

void KadasMainWindow::showFeedback()
{
  KadasFeedback::show();
}

void KadasMainWindow::toggleIgnoreDpiScale()
{
  QMessageBox::information( this, tr( "Font scaling setting changed" ), tr( "The font scaling change will be applied at the next program launch." ) );
  QgsSettings().setValue( "/kadas/ignore_dpi_scale", mCheckboxIgnoreSystemScaling->isChecked() );
}

void KadasMainWindow::setCanvasZRange( const QgsDoubleRange &range )
{
  if ( mMapCanvas )
  {
    mMapCanvas->setZRange( range );
  }
}

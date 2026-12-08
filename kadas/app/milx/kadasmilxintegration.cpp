/***************************************************************************
    kadasmilxintegration.cpp
    ------------------------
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

#include <QAction>
#include <QCursor>
#include <QDialog>
#include <QFileDialog>
#include <QGuiApplication>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPointer>
#include <QScreen>
#include <QSlider>
#include <QTabWidget>
#include <QToolButton>
#include <algorithm>
#include <quazip/quazipfile.h>

#include <qgis/qgsannotationlayer.h>
#include <qgis/qgslogger.h>
#include <qgis/qgsmessagebar.h>
#include <qgis/qgsproject.h>
#include <qgis/qgssettingsentryimpl.h>

#include "kadas/core/kadaslogger.h"
#include "kadas/core/kadassettingstree.h"
#include "kadas/gui/annotationitems/kadasannotationcontrollerregistry.h"
#include "kadas/gui/annotationitems/kadasannotationitemcontroller.h"
#include "kadas/gui/annotationitems/kadasannotationlayerregistry.h"
#include "kadas/gui/annotationitems/kadasmilxannotationitem.h"
#include "kadas/gui/maptools/kadasmaptooleditannotationitem.h"
#include "kadas/gui/milx/kadasmilxclient.h"
#include "kadas/gui/milx/kadasmilxlayerpropertiespage.h"
#include "kadas/gui/milx/kadasmilxlibrary.h"
#include "kadasapplication.h"
#include "kadasmainwindow.h"
#include "milx/kadasmilxintegration.h"
#include "milx/kadasmilxexportdialog.h"


KadasMilxIntegration::KadasMilxIntegration( const MilxUi &ui, QObject *parent )
  : QObject( parent )
  , mUi( ui )
  , mMilxLibrary( nullptr )
{
  QString licenseKey = QStringLiteral( MILX_LICENSE_KEY );
  if ( licenseKey.isEmpty() )
  {
    KadasDebugMsgLevel( "MilX license key is empty, disabling MilX integration.", 2 );
    return;
  }

  // Read expiration time from key and show message if expired or about to expire
  // CH_XXXYYYZZZ.2021.12.31_51C4AC96574DBD5355C5B55648BF8933FF41A434
  QRegularExpressionMatch match = QRegularExpression( "CH_[^\\.]+\\.(\\d\\d\\d\\d)\\.(\\d\\d)\\.(\\d\\d)_.*" ).match( licenseKey );
  if ( match.hasMatch() )
  {
    int year = match.captured( 1 ).toInt();
    int month = match.captured( 2 ).toInt();
    int day = match.captured( 3 ).toInt();
    QDate licenseExpiryDate( year, month, day );
    licenseExpiryDate = licenseExpiryDate.addDays( -1 ); // The license expires at YYYY-MM-DD 00:00, so subtract one day
    QDate today = QDate::currentDate();
    if ( licenseExpiryDate.isValid() && today > licenseExpiryDate )
    {
      QMessageBox::warning( kApp->mainWindow(), tr( "MSS license expired" ), tr( "The MSS license has expired. Please download a fresh copy of KADAS." ) );
    }
    else if ( licenseExpiryDate.isValid() && today.addDays( 10 ) > licenseExpiryDate )
    {
      QMessageBox::information( kApp->mainWindow(), tr( "MSS license about to expire" ), tr( "The MSS license will expire on %1. Please download a fresh copy of KADAS." ).arg( licenseExpiryDate.toString() ) );
    }
  }

  if ( !KadasMilxClient::init() )
  {
    KadasDebugMsgLevel( "Failed to initialize the MilX library.", 2 );
    return;
  }

  connect( mUi.mActionMilx, &QAction::triggered, this, &KadasMilxIntegration::createMilx );
  connect( mUi.mActionSaveMilx, &QAction::triggered, this, &KadasMilxIntegration::saveMilxly );
  connect( mUi.mActionMilxKmlExport, &QAction::triggered, this, &KadasMilxIntegration::exportKml );
  connect( mUi.mActionLoadMilx, &QAction::triggered, this, &KadasMilxIntegration::openMilxly );
  connect( QgsProject::instance(), &QgsProject::readProject, this, &KadasMilxIntegration::readProjectSettings );

  mUi.mRibbonWidget->setTabEnabled( mUi.mRibbonWidget->indexOf( mUi.mMssTab ), true );

  mUi.mSymbolSizeSlider->setRange( KadasMilxSymbolSettings::MinSymbolSize, KadasMilxSymbolSettings::MaxSymbolSize );
  mUi.mSymbolSizeSlider->setValue( QgsProject::instance()->readNumEntry( "milx", "symbol_size", KadasMilxSymbolSettings::DefaultSymbolSize ) );
  setMilXSymbolSize( mUi.mSymbolSizeSlider->value() );
  connect( mUi.mSymbolSizeSlider, &QSlider::valueChanged, this, &KadasMilxIntegration::setMilXSymbolSize );

  mUi.mLineWidthSlider->setRange( KadasMilxSymbolSettings::MinLineWidth, KadasMilxSymbolSettings::MaxLineWidth );
  mUi.mLineWidthSlider->setValue( QgsProject::instance()->readNumEntry( "milx", "line_width", KadasMilxSymbolSettings::DefaultLineWidth ) );
  setMilXLineWidth( mUi.mLineWidthSlider->value() );
  connect( mUi.mLineWidthSlider, &QSlider::valueChanged, this, &KadasMilxIntegration::setMilXLineWidth );

  mUi.mWorkModeCombo->addItem( tr( "International" ), static_cast<int>( KadasMilxSymbolSettings::WorkMode::WorkModeInternational ) );
  mUi.mWorkModeCombo->addItem( tr( "CH" ), static_cast<int>( KadasMilxSymbolSettings::WorkMode::WorkModeCH ) );
  mUi.mWorkModeCombo->setCurrentIndex( QgsProject::instance()->readNumEntry( "milx", "work_mode", static_cast<int>( KadasMilxSymbolSettings::DefaultWorkMode ) ) );
  setMilXWorkMode( mUi.mWorkModeCombo->currentIndex() );
  connect( mUi.mWorkModeCombo, qOverload<int>( &QComboBox::currentIndexChanged ), this, &KadasMilxIntegration::setMilXWorkMode );

  mUi.mLeaderLineWidthSpin->setValue( QgsProject::instance()->readNumEntry( "milx", "leader_line_width", KadasMilxSymbolSettings::DefaultLeaderLineWidth ) );
  setMilxLeaderLineWidth( mUi.mLeaderLineWidthSpin->value() );
  connect( mUi.mLeaderLineWidthSpin, qOverload<int>( &QSpinBox::valueChanged ), this, &KadasMilxIntegration::setMilxLeaderLineWidth );

  mUi.mLeaderLineColorButton->setColor( QgsProject::instance()->readEntry( "milx", "leader_line_color", QColor( KadasMilxSymbolSettings::DefaultLeaderLineColor ).name() ) );
  setMilxLeaderLineColor( mUi.mLeaderLineColorButton->color() );
  connect( mUi.mLeaderLineColorButton, &QgsColorButton::colorChanged, this, &KadasMilxIntegration::setMilxLeaderLineColor );

  mMilxLibrary = new KadasMilxLibrary( kApp->mainWindow()->winId() );

  kApp->mainWindow()->addCustomDropHandler( &mDropHandler );

  mLayerPropertiesFactory = new KadasMilxLayerPropertiesPageFactory( this );
  kApp->registerMapLayerPropertiesFactory( mLayerPropertiesFactory );
}

KadasMilxIntegration::~KadasMilxIntegration()
{
  kApp->mainWindow()->removeCustomDropHandler( &mDropHandler );
  KadasMilxClient::quit();
  delete mMilxLibrary;
}

QgsAnnotationLayer *KadasMilxIntegration::getOrCreateMssLayer()
{
  if ( !mLastMssLayer )
  {
    mLastMssLayer = KadasAnnotationLayerRegistry::getOrCreateAnnotationLayer( KadasAnnotationLayerRegistry::StandardLayer::MssLayer );
  }
  return mLastMssLayer;
}

void KadasMilxIntegration::createMilx( bool active )
{
  QgsMapCanvas *canvas = kApp->mainWindow()->mapCanvas();
  if ( !active )
  {
    if ( canvas->mapTool() && canvas->mapTool()->action() == mUi.mActionMilx )
      canvas->unsetMapTool( canvas->mapTool() );
    mMilxLibrary->hide();
    return;
  }

  KadasAnnotationItemController *controller = KadasAnnotationControllerRegistry::instance()->controllerFor( KadasMilxAnnotationItem::itemTypeId() );
  if ( !controller )
    return;

  QgsAnnotationLayer *layer = getOrCreateMssLayer();
  if ( !layer )
    return;

  // Build the create-mode tool. The factory starts out producing items
  // with an empty MSS string; the controller's startPart refuses to draw
  // until a symbol is picked, so canvas clicks before selection are
  // harmless. Selecting a symbol later re-arms the factory and seeds the
  // current in-progress item.
  auto pickedDesc = std::make_shared<KadasMilxSymbolDesc>();
  KadasMapToolEditAnnotationItem *tool = new KadasMapToolEditAnnotationItem( canvas, controller, layer );
  tool->setMultipart( false );
  tool->setAction( mUi.mActionMilx );
  // Picking another layer in the tool's chooser makes it the default the next
  // time the MSS tool is opened.
  connect( tool, &KadasMapToolEditAnnotationItem::targetLayerChanged, this, [this]( QgsAnnotationLayer *target ) { mLastMssLayer = target; } );
  tool->setItemFactory( [pickedDesc]() -> QgsAnnotationItem * {
    auto *item = new KadasMilxAnnotationItem();
    if ( !pickedDesc->symbolXml.isEmpty() )
    {
      item->setMssString( pickedDesc->symbolXml );
      item->setMilitaryName( pickedDesc->militaryName );
      item->setSymbolType( pickedDesc->symbolType );
      item->setMinNumPoints( pickedDesc->minNumPoints );
      item->setHasVariablePoints( pickedDesc->hasVariablePoints );
    }
    return item;
  } );

  // "Symbol: [Select...]" button hosted in the editor's bottom bar (the
  // visual position the legacy KadasMilxEditor used). Clicking it pops
  // the library up above the button. Once a symbol is picked, the icon
  // updates and the next canvas click starts drawing.
  QToolButton *symbolButton = new QToolButton();
  symbolButton->setText( tr( "Select symbol..." ) );
  symbolButton->setToolTip( tr( "Select MSS symbol" ) );
  symbolButton->setIconSize( QSize( 32, 32 ) );
  symbolButton->setCheckable( true );
  symbolButton->setFixedHeight( 35 );
  tool->setExtraTopWidget( symbolButton );

  QPointer<KadasMapToolEditAnnotationItem> toolPtr( tool );
  QPointer<QToolButton> buttonPtr( symbolButton );

  // Clean any prior one-shot wiring on the shared library. A new tool /
  // button gets fresh connections; the old captures stop firing as soon
  // as their tool deactivates and the QPointer goes null.
  disconnect( mMilxLibrary, &KadasMilxLibrary::symbolSelected, this, nullptr );
  disconnect( mMilxLibrary, &KadasMilxLibrary::visibilityChanged, this, nullptr );

  connect( symbolButton, &QToolButton::clicked, this, [this, buttonPtr]( bool checked ) {
    if ( !buttonPtr )
      return;
    if ( checked )
      showMilxLibrary( buttonPtr );
    else
      mMilxLibrary->hide();
  } );

  connect( mMilxLibrary, &KadasMilxLibrary::visibilityChanged, this, [buttonPtr]( bool visible ) {
    if ( buttonPtr && buttonPtr->isChecked() != visible )
      buttonPtr->setChecked( visible );
  } );

  connect( mMilxLibrary, &KadasMilxLibrary::symbolSelected, this, [pickedDesc, toolPtr, buttonPtr]( const KadasMilxSymbolDesc &desc ) {
    *pickedDesc = desc;
    if ( buttonPtr )
    {
      if ( !desc.symbolXml.isEmpty() )
      {
        buttonPtr->setIcon( QIcon( QPixmap::fromImage( desc.icon ) ) );
        buttonPtr->setText( QString() );
      }
      else
      {
        buttonPtr->setIcon( QIcon() );
        buttonPtr->setText( QObject::tr( "Select symbol..." ) );
      }
    }
    if ( !toolPtr )
      return;
    // Seed the in-progress (still-empty) item with the chosen symbol so
    // the very next canvas click starts drawing it.
    if ( auto *item = toolPtr->currentItem() )
    {
      if ( item->type() == KadasMilxAnnotationItem::itemTypeId() )
      {
        auto *milx = static_cast<KadasMilxAnnotationItem *>( item );
        if ( milx->points().isEmpty() )
        {
          milx->setMssString( desc.symbolXml );
          milx->setMilitaryName( desc.militaryName );
          milx->setSymbolType( desc.symbolType );
          milx->setMinNumPoints( desc.minNumPoints );
          milx->setHasVariablePoints( desc.hasVariablePoints );
          toolPtr->refreshStyleEditor();
        }
      }
    }
  } );

  kApp->mainWindow()->layerTreeView()->setCurrentLayer( layer );
  kApp->mainWindow()->layerTreeView()->setLayerVisible( layer, true );
  canvas->setMapTool( tool );
}

void KadasMilxIntegration::readProjectSettings()
{
  mUi.mSymbolSizeSlider->setValue( QgsProject::instance()->readNumEntry( "milx", "symbol_size", KadasMilxSymbolSettings::DefaultSymbolSize ) );
  mUi.mLineWidthSlider->setValue( QgsProject::instance()->readNumEntry( "milx", "line_width", KadasMilxSymbolSettings::DefaultLineWidth ) );
  mUi.mWorkModeCombo->setCurrentIndex( QgsProject::instance()->readNumEntry( "milx", "work_mode", static_cast<int>( KadasMilxSymbolSettings::DefaultWorkMode ) ) );
  mUi.mLeaderLineWidthSpin->setValue( QgsProject::instance()->readNumEntry( "milx", "leader_line_width", KadasMilxSymbolSettings::DefaultLeaderLineWidth ) );
  mUi.mLeaderLineColorButton->setColor( QgsProject::instance()->readEntry( "milx", "leader_line_color", QColor( KadasMilxSymbolSettings::DefaultLeaderLineColor ).name() ) );
}

void KadasMilxIntegration::setMilXSymbolSize( int value )
{
  QgsProject::instance()->writeEntry( "milx", "symbol_size", value );
  KadasMilxClient::setSymbolSize( value );
  refreshMilxLayers();
}

void KadasMilxIntegration::setMilXLineWidth( int value )
{
  QgsProject::instance()->writeEntry( "milx", "line_width", value );
  KadasMilxClient::setLineWidth( value );
  refreshMilxLayers();
}

void KadasMilxIntegration::setMilXWorkMode( int idx )
{
  QgsProject::instance()->writeEntry( "milx", "work_mode", idx );
  KadasMilxClient::setWorkMode( static_cast<KadasMilxSymbolSettings::WorkMode>( idx ) );
  refreshMilxLayers();
}

void KadasMilxIntegration::setMilxLeaderLineWidth( int width )
{
  QgsProject::instance()->writeEntry( "milx", "leader_line_width", width );
  KadasMilxClient::setLeaderLineWidth( width );
  refreshMilxLayers();
}

void KadasMilxIntegration::setMilxLeaderLineColor( QColor color )
{
  QgsProject::instance()->writeEntry( "milx", "leader_line_color", color.name() );
  KadasMilxClient::setLeaderLineColor( color );
  refreshMilxLayers();
}

void KadasMilxIntegration::showMilxLibrary( QWidget *anchorWidget )
{
  // The button lives in the editor panel docked to the side of the canvas, whose
  // top is right under the top of the screen: opening the library above the
  // button, as the bottom-bar editor used to, pushes most of the list off-screen.
  // Open it beside the panel instead, and keep it within the screen so the whole
  // list stays reachable.
  const int margin = 8;
  const QScreen *screen = anchorWidget->screen() ? anchorWidget->screen() : QGuiApplication::primaryScreen();
  const QRect available = screen ? screen->availableGeometry() : QRect( 0, 0, 1024, 768 );
  const int width = std::min( 360, available.width() - 2 * margin );
  const int height = std::min( 600, available.height() - 2 * margin );

  const QRect anchor( anchorWidget->mapToGlobal( QPoint( 0, 0 ) ), anchorWidget->size() );
  int x = anchor.left() - margin - width;
  if ( x < available.left() + margin )
    x = anchor.right() + margin;
  x = std::clamp( x, available.left() + margin, available.right() - width - margin + 1 );
  const int y = std::clamp( anchor.top(), available.top() + margin, available.bottom() - height - margin + 1 );

  mMilxLibrary->setGeometry( x, y, width, height );
  mMilxLibrary->show();
  mMilxLibrary->focusFilter();
}

void KadasMilxIntegration::refreshMilxLayers()
{
  for ( QgsMapLayer *layer : QgsProject::instance()->mapLayers().values() )
  {
    auto *annoLayer = qobject_cast<QgsAnnotationLayer *>( layer );
    if ( !annoLayer )
      continue;
    // Only repaint annotation layers that actually carry MilX content;
    // otherwise we'd thrash unrelated annotation/symbol layers on every
    // global setting change.
    const QMap<QString, QgsAnnotationItem *> items = annoLayer->items();
    for ( auto it = items.constBegin(); it != items.constEnd(); ++it )
    {
      if ( it.value() && it.value()->type() == KadasMilxAnnotationItem::itemTypeId() )
      {
        annoLayer->triggerRepaint();
        break;
      }
    }
  }
}

void KadasMilxIntegration::saveMilxly()
{
  kApp->unsetMapTool();

  KadasMilxExportDialog exportDialog;
  exportDialog.setExportMode( KadasMilxExportDialog::ExportMode::Milx );

  QStringList versionTags, versionNames;
  KadasMilxClient::getSupportedLibraryVersionTags( versionTags, versionNames );
  exportDialog.setVersions( versionNames, versionTags );

  if ( exportDialog.exec() == QDialog::Rejected )
  {
    return;
  }

  QStringList exportLayers = exportDialog.selectedLayers();

  QStringList filters;
  filters.append( tr( "Compressed MilX Layer (*.milxlyz)" ) );
  filters.append( tr( "MilX Layer (*.milxly)" ) );

  QString lastDir = KadasSettingsTree::settingsLastImportExportDir->value();
  QString selectedFilter;

  QString filename = QFileDialog::getSaveFileName( 0, tr( "Select Output" ), lastDir, filters.join( ";;" ), &selectedFilter );
  if ( filename.isEmpty() )
  {
    return;
  }
  KadasSettingsTree::settingsLastImportExportDir->setValue( QFileInfo( filename ).absolutePath() );
  if ( selectedFilter == filters[0] && !filename.endsWith( ".milxlyz", Qt::CaseInsensitive ) )
  {
    filename += ".milxlyz";
  }
  else if ( selectedFilter == filters[1] && !filename.endsWith( ".milxly", Qt::CaseInsensitive ) )
  {
    filename += ".milxly";
  }
  QString targetVersionTag = exportDialog.selectedVersionTag();
  QString currentVersionTag;
  KadasMilxClient::getCurrentLibraryVersionTag( currentVersionTag );

  QIODevice *dev = 0;
  QuaZip *zip = 0;
  if ( selectedFilter == filters[0] )
  {
    zip = new QuaZip( filename );
    zip->open( QuaZip::mdCreate );
    dev = new QuaZipFile( zip );
    QuaZipNewInfo info( "Layer.milxly" );
    info.setPermissions( QFile::ReadOwner | QFile::ReadUser | QFile::ReadGroup | QFile::ReadOther );
    static_cast<QuaZipFile *>( dev )->open( QIODevice::WriteOnly, info );
  }
  else
  {
    dev = new QFile( filename );
    dev->open( QIODevice::WriteOnly );
  }
  if ( !dev->isOpen() )
  {
    delete dev;
    delete zip;
    kApp->mainWindow()->messageBar()->pushMessage( tr( "Export Failed" ), tr( "Failed to open the output file for writing." ), Qgis::Critical, 5 );
    return;
  }

  int dpi = kApp->mainWindow()->mapCanvas()->mapSettings().outputDpi();

  QDomDocument doc;
  doc.appendChild( doc.createProcessingInstruction( "xml", "version=\"1.0\" encoding=\"UTF-8\"" ) );
  QDomElement milxDocumentEl = doc.createElement( "MilXDocument_Layer" );
  milxDocumentEl.setAttribute( "xmlns", "http://gs-soft.com/MilX/V3.1" );
  milxDocumentEl.setAttribute( "xmlns:xsi", "http://www.w3.org/2001/XMLSchema-instance" );
  doc.appendChild( milxDocumentEl );

  QDomElement milxVersionEl = doc.createElement( "MssLibraryVersionTag" );
  milxVersionEl.appendChild( doc.createTextNode( currentVersionTag ) );
  milxDocumentEl.appendChild( milxVersionEl );

  QString cartoucheLayerId = exportDialog.selectedCartoucheLayerId();
  QString cartouche = QgsProject::instance()->readEntry( "VBS-Print", "cartouche" );

  // Replace custom texts by "Custom" since the MSS Schema Validator enforces this
  QStringList validClassifications = QStringList() << "None" << "Internal" << "Confidential" << "Secret";
  QDomDocument cartoucheDoc;
  cartoucheDoc.setContent( cartouche );
  QDomNodeList exClassifications = cartoucheDoc.elementsByTagName( "ExerciseClassification" );
  if ( !exClassifications.isEmpty() )
  {
    QDomElement el = exClassifications.at( 0 ).toElement();
    QString classification = el.text();
    if ( !validClassifications.contains( classification ) )
      el.replaceChild( cartoucheDoc.createTextNode( "Custom" ), el.firstChild() );
  }

  QDomNodeList missingClassifications = cartoucheDoc.elementsByTagName( "MissionClassification" );
  if ( !missingClassifications.isEmpty() )
  {
    QDomElement el = missingClassifications.at( 0 ).toElement();
    QString classification = el.text();
    if ( !validClassifications.contains( classification ) )
      el.replaceChild( cartoucheDoc.createTextNode( "Custom" ), el.firstChild() );
  }
  cartouche = cartoucheDoc.toString();

  for ( const QString &layerId : exportLayers )
  {
    auto *annoLayer = qobject_cast<QgsAnnotationLayer *>( QgsProject::instance()->mapLayer( layerId ) );
    if ( !annoLayer )
      continue;
    QDomElement milxLayerEl = doc.createElement( "MilXLayer" );
    const int emitted = KadasMilxAnnotationItem::exportLayerToMilxly( annoLayer, milxLayerEl, dpi );
    if ( emitted == 0 )
      continue;
    milxDocumentEl.appendChild( milxLayerEl );
    if ( cartoucheLayerId == layerId )
    {
      QDomDocument cartoucheDoc;
      cartoucheDoc.setContent( cartouche );
      milxLayerEl.appendChild( cartoucheDoc.documentElement() );
    }
  }
  QString inputXml = doc.toString();
  QString outputXml;
  bool valid = false;
  QString messages;
  if ( !KadasMilxClient::downgradeMilXFile( inputXml, outputXml, targetVersionTag, valid, messages ) )
  {
    delete dev;
    delete zip;
    kApp->mainWindow()->messageBar()->pushMessage( tr( "MilX export failed" ), tr( "Failed to write output." ), Qgis::Critical, 5 );
    return;
  }
  if ( valid )
  {
    dev->write( outputXml.toUtf8() );
    kApp->mainWindow()->messageBar()->pushMessage( tr( "MilX export completed" ), "", Qgis::Info, 5 );
    if ( !messages.isEmpty() )
    {
      showMessageDialog( tr( "Export Messages" ), tr( "The following messages were emitted while exporting:" ), messages );
    }
  }
  else
  {
    kApp->mainWindow()->messageBar()->pushMessage( tr( "Export Failed" ), "", Qgis::Critical, 5 );
    if ( !messages.isEmpty() )
    {
      showMessageDialog( tr( "Export Failed" ), tr( "The export failed:" ), messages );
    }
  }

  delete dev;
  delete zip;
}

void KadasMilxIntegration::exportKml()
{
  kApp->unsetMapTool();

  KadasMilxExportDialog exportDialog;
  exportDialog.setExportMode( KadasMilxExportDialog::ExportMode::Kml );

  if ( exportDialog.exec() == QDialog::Rejected )
  {
    return;
  }

  const QStringList exportLayers = exportDialog.selectedLayers();

  QString lastDir = KadasSettingsTree::settingsLastImportExportDir->value();

  QString filename = QFileDialog::getSaveFileName( 0, tr( "Select Output" ), lastDir, tr( "Compressed KML Layer (*.kmz)" ) );
  if ( filename.isEmpty() )
  {
    return;
  }
  KadasSettingsTree::settingsLastImportExportDir->setValue( QFileInfo( filename ).absolutePath() );
  if ( !filename.endsWith( ".kmz", Qt::CaseInsensitive ) )
  {
    filename += ".kmz";
  }

  QString currentVersionTag;
  KadasMilxClient::getCurrentLibraryVersionTag( currentVersionTag );

  int dpi = kApp->mainWindow()->mapCanvas()->mapSettings().outputDpi();

  QDomDocument doc;
  doc.appendChild( doc.createProcessingInstruction( "xml", "version=\"1.0\" encoding=\"UTF-8\"" ) );
  QDomElement milxDocumentEl = doc.createElement( "MilXDocument_Layer" );
  milxDocumentEl.setAttribute( "xmlns", "http://gs-soft.com/MilX/V3.1" );
  milxDocumentEl.setAttribute( "xmlns:xsi", "http://www.w3.org/2001/XMLSchema-instance" );
  doc.appendChild( milxDocumentEl );

  QDomElement milxVersionEl = doc.createElement( "MssLibraryVersionTag" );
  milxVersionEl.appendChild( doc.createTextNode( currentVersionTag ) );
  milxDocumentEl.appendChild( milxVersionEl );

  QString cartoucheLayerId = exportDialog.selectedCartoucheLayerId();
  QString cartouche = QgsProject::instance()->readEntry( "VBS-Print", "cartouche" );

  // Replace custom texts by "Custom" since the MSS Schema Validator enforces this
  QStringList validClassifications = QStringList() << "None" << "Internal" << "Confidential" << "Secret";
  QDomDocument cartoucheDoc;
  cartoucheDoc.setContent( cartouche );
  QDomNodeList exClassifications = cartoucheDoc.elementsByTagName( "ExerciseClassification" );
  if ( !exClassifications.isEmpty() )
  {
    QDomElement el = exClassifications.at( 0 ).toElement();
    QString classification = el.text();
    if ( !validClassifications.contains( classification ) )
      el.replaceChild( cartoucheDoc.createTextNode( "Custom" ), el.firstChild() );
  }

  QDomNodeList missingClassifications = cartoucheDoc.elementsByTagName( "MissionClassification" );
  if ( !missingClassifications.isEmpty() )
  {
    QDomElement el = missingClassifications.at( 0 ).toElement();
    QString classification = el.text();
    if ( !validClassifications.contains( classification ) )
      el.replaceChild( cartoucheDoc.createTextNode( "Custom" ), el.firstChild() );
  }
  cartouche = cartoucheDoc.toString();

  for ( const QString &layerId : exportLayers )
  {
    auto *annoLayer = qobject_cast<QgsAnnotationLayer *>( QgsProject::instance()->mapLayer( layerId ) );
    if ( !annoLayer )
      continue;
    QDomElement milxLayerEl = doc.createElement( "MilXLayer" );
    const int emitted = KadasMilxAnnotationItem::exportLayerToMilxly( annoLayer, milxLayerEl, dpi );
    if ( emitted == 0 )
      continue;
    milxDocumentEl.appendChild( milxLayerEl );
    if ( cartoucheLayerId == layerId )
    {
      QDomDocument cartoucheDoc;
      cartoucheDoc.setContent( cartouche );
      milxLayerEl.appendChild( cartoucheDoc.documentElement() );
    }
  }
  QString inputXml = doc.toString();

  QByteArray outputData;
  bool valid = false;
  QString messages;
  if ( !KadasMilxClient::exportKml( inputXml, outputData, valid, messages ) )
  {
    kApp->mainWindow()->messageBar()->pushMessage( tr( "MilX export failed" ), tr( "Failed to write output." ), Qgis::Critical, 5 );
    return;
  }

  if ( !valid )
  {
    kApp->mainWindow()->messageBar()->pushMessage( tr( "Export Failed" ), "", Qgis::Critical, 5 );
    if ( !messages.isEmpty() )
    {
      showMessageDialog( tr( "Export Failed" ), tr( "The export failed:" ), messages );
    }
  }

  QFile outputFile( filename );
  if ( !outputFile.open( QIODevice::WriteOnly ) )
  {
    kApp->mainWindow()->messageBar()->pushMessage( tr( "Export Failed" ), tr( "Failed to open the output file for writing." ), Qgis::Critical, 5 );
    return;
  }

  outputFile.write( outputData );
  outputFile.close();
  kApp->mainWindow()->messageBar()->pushMessage( tr( "MilX export completed" ), "", Qgis::Info, 5 );
  if ( !messages.isEmpty() )
  {
    showMessageDialog( tr( "Export Messages" ), tr( "The following messages were emitted while exporting:" ), messages );
  }
}

void KadasMilxIntegration::openMilxly()
{
  QString lastDir = KadasSettingsTree::settingsLastImportExportDir->value();
  QString filter = tr( "MilX Layer Files (*.milxly *.milxlyz)" );
  QString filename = QFileDialog::getOpenFileName( 0, tr( "Select Milx Layer File" ), lastDir, filter );
  if ( filename.isEmpty() )
  {
    return;
  }
  KadasSettingsTree::settingsLastImportExportDir->setValue( QFileInfo( filename ).absolutePath() );

  QString errorMsg;
  if ( !importMilxly( filename, errorMsg ) )
  {
    kApp->mainWindow()->messageBar()->pushMessage( tr( "MilX import failed" ), errorMsg, Qgis::Critical, 5 );
  }
  else
  {
    kApp->mainWindow()->messageBar()->pushMessage( tr( "MilX import completed" ), "", Qgis::Info, 5 );
  }
}

bool KadasMilxIntegration::importMilxly( const QString &filename, QString &errorMsg )
{
  QIODevice *dev = 0;
  if ( filename.endsWith( ".milxlyz", Qt::CaseInsensitive ) )
  {
    dev = new QuaZipFile( filename, "Layer.milxly", QuaZip::csInsensitive );
  }
  else
  {
    dev = new QFile( filename );
  }
  if ( !dev->open( QIODevice::ReadOnly ) )
  {
    delete dev;
    errorMsg = tr( "Failed to open the input file." );
    return false;
  }
  QString inputXml = QString::fromUtf8( dev->readAll().data() );
  delete dev;
  QString outputXml;
  bool valid = false;
  QString messages;
  if ( !KadasMilxClient::upgradeMilXFile( inputXml, outputXml, valid, messages ) )
  {
    errorMsg = tr( "Failed to read input file." );
    return false;
  }
  if ( !valid )
  {
    if ( !messages.isEmpty() )
    {
      showMessageDialog( tr( "Import Failed" ), tr( "The import failed:" ), messages );
    }
    errorMsg = tr( "MilX upgrade failed" );
    return false;
  }

  QDomDocument doc;
  doc.setContent( outputXml );

  if ( doc.isNull() )
  {
    errorMsg = tr( "The file could not be parsed." );
    return false;
  }

  QDomElement milxDocumentEl = doc.firstChildElement( "MilXDocument_Layer" );
  QDomElement milxVersionEl = milxDocumentEl.firstChildElement( "MssLibraryVersionTag" );
  QString fileMssVer = milxVersionEl.text();

  QString verTag;
  KadasMilxClient::getCurrentLibraryVersionTag( verTag );
  if ( fileMssVer != verTag )
  {
    errorMsg = tr( "Unexpected MSS library version tag." );
    return false;
  }
  int dpi = kApp->mainWindow()->mapCanvas()->mapSettings().outputDpi();

  QDomNodeList milxLayerEls = milxDocumentEl.elementsByTagName( "MilXLayer" );
  QList<QgsAnnotationLayer *> importedLayers;
  QList<QPair<QString, QString>> cartouches;
  for ( int iLayer = 0, nLayers = milxLayerEls.count(); iLayer < nLayers; ++iLayer )
  {
    QDomElement milxLayerEl = milxLayerEls.at( iLayer ).toElement();
    QgsAnnotationLayer::LayerOptions options( QgsProject::instance()->transformContext() );
    auto *layer = new QgsAnnotationLayer( QString(), options );
    layer->setCrs( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ) );
    if ( !KadasMilxAnnotationItem::importLayerFromMilxly( layer, milxLayerEl, dpi, QgsProject::instance()->transformContext(), errorMsg ) )
    {
      delete layer;
      break;
    }
    importedLayers.append( layer );
    QDomNodeList cartoucheEls = milxLayerEl.elementsByTagName( "Legend" );
    if ( !cartoucheEls.isEmpty() )
    {
      QString cartouche;
      QTextStream ts( &cartouche );
      cartoucheEls.at( 0 ).save( ts, 2 );
      cartouches.append( qMakePair( layer->name(), cartouche ) );
    }
  }

  if ( errorMsg.isEmpty() )
  {
    for ( QgsAnnotationLayer *layer : importedLayers )
    {
      QgsProject::instance()->addMapLayer( layer );
    }
    if ( !cartouches.isEmpty() )
    {
      QDialog cartoucheSelectionDialog( kApp->mainWindow() );
      cartoucheSelectionDialog.setWindowTitle( tr( "Import cartouche" ) );
      QGridLayout *layout = new QGridLayout();
      cartoucheSelectionDialog.setLayout( layout );
      layout->addWidget( new QLabel( tr( "Import cartouche from MilX layer:" ) ), 0, 0, 1, 1 );
      QComboBox *cartoucheCombo = new QComboBox();
      cartoucheCombo->addItem( tr( "Don't import" ) );
      typedef QPair<QString, QString> CartouchePair;
      for ( const CartouchePair &pair : cartouches )
      {
        cartoucheCombo->addItem( pair.first, pair.second );
      }
      layout->addWidget( cartoucheCombo, 0, 1, 1, 1 );
      QDialogButtonBox *bbox = new QDialogButtonBox( QDialogButtonBox::Ok );
      connect( bbox, &QDialogButtonBox::accepted, &cartoucheSelectionDialog, &QDialog::accept );
      connect( bbox, &QDialogButtonBox::rejected, &cartoucheSelectionDialog, &QDialog::reject );
      layout->addWidget( bbox, 1, 1, 1, 2 );
      if ( cartoucheSelectionDialog.exec() == QDialog::Accepted )
      {
        QString cartouche = cartoucheCombo->itemData( cartoucheCombo->currentIndex() ).toString();
        if ( !cartouche.isEmpty() )
        {
          QgsProject::instance()->writeEntry( "VBS-Print", "cartouche", cartouche );
        }
      }
    }

    if ( !messages.isEmpty() )
    {
      showMessageDialog( tr( "Import Messages" ), tr( "The following messages were emitted while importing:" ), messages );
    }
  }
  else
  {
    qDeleteAll( importedLayers );
  }
  return true;
}

void KadasMilxIntegration::showMessageDialog( const QString &title, const QString &body, const QString &messages )
{
  QDialog dialog;
  dialog.setWindowTitle( title );
  dialog.setLayout( new QVBoxLayout );
  dialog.layout()->addWidget( new QLabel( body ) );
  QPlainTextEdit *textEdit = new QPlainTextEdit( messages );
  textEdit->setReadOnly( true );
  dialog.layout()->addWidget( textEdit );
  QDialogButtonBox *bbox = new QDialogButtonBox( QDialogButtonBox::Close );
  dialog.layout()->addWidget( bbox );
  connect( bbox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
  connect( bbox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );
  dialog.exec();
}

bool KadasMilxDropHandler::canHandleMimeData( const QMimeData *data )
{
  for ( const QUrl &url : data->urls() )
  {
    if ( url.toLocalFile().endsWith( ".milxly", Qt::CaseInsensitive ) || url.toLocalFile().endsWith( ".milxlyz", Qt::CaseInsensitive ) )
    {
      return true;
    }
  }
  return false;
}

bool KadasMilxDropHandler::handleMimeDataV2( const QMimeData *data )
{
  int handled = 0;
  for ( const QUrl &url : data->urls() )
  {
    QString path = url.toLocalFile();
    QStringList errors;
    if ( path.endsWith( ".milxly", Qt::CaseInsensitive ) || path.endsWith( ".milxlyz", Qt::CaseInsensitive ) )
    {
      ++handled;
      QString errMsg;
      if ( !KadasMilxIntegration::importMilxly( path, errMsg ) )
      {
        errors.append( QString( "%1: %2" ).arg( QFileInfo( path ).fileName() ).arg( errMsg ) );
      }
    }
    if ( handled > 0 )
    {
      if ( errors.isEmpty() )
      {
        kApp->mainWindow()->messageBar()->pushMessage( tr( "MilX import completed" ), Qgis::Info, 5 );
      }
      else
      {
        QMessageBox::critical( kApp->mainWindow(), tr( "MilX import failed" ), tr( "The following files could not be imported:\n%1" ).arg( errors.join( "\n" ) ) );
      }
    }
  }
  return handled > 0;
}

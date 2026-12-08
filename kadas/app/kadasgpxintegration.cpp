/***************************************************************************
    kadasgpxintegration.cpp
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

#include <QAction>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QMessageBox>
#include <QShortcut>

#include <qgis/qgsannotationlayer.h>
#include <qgis/qgscoordinatereferencesystem.h>
#include <qgis/qgslinestring.h>
#include <qgis/qgsmessagebar.h>
#include <qgis/qgsmultilinestring.h>
#include <qgis/qgsmultipoint.h>
#include <qgis/qgsproject.h>
#include <qgis/qgssettingsentryimpl.h>

#include "kadas/core/kadassettingstree.h"
#include "kadas/gui/annotationitems/kadasannotationcontrollerregistry.h"
#include "kadas/gui/annotationitems/kadasannotationitemcontroller.h"
#include "kadas/gui/annotationitems/kadasannotationlayerhelpers.h"
#include "kadas/gui/annotationitems/kadasannotationlayerregistry.h"
#include "kadas/gui/annotationitems/kadasgpxrouteannotationitem.h"
#include "kadas/gui/annotationitems/kadasgpxwaypointannotationitem.h"
#include "kadas/gui/kadaslayerselectionwidget.h"
#include "kadas/gui/maptools/kadasmaptooleditannotationitem.h"

#include "kadasapplication.h"
#include "kadasgpxintegration.h"
#include "kadasmainwindow.h"


KadasGpxIntegration::KadasGpxIntegration( QAction *actionWaypoint, QAction *actionRoute, QAction *actionExportGpx, QAction *actionImportGpx, QObject *parent )
  : QObject( parent )
{
  connect( actionWaypoint, &QAction::triggered, this, [this]( bool active ) { toggleAnnotation( active, Variant::Waypoint ); } );
  connect( actionRoute, &QAction::triggered, this, [this]( bool active ) { toggleAnnotation( active, Variant::Route ); } );
  connect( actionExportGpx, &QAction::triggered, this, &KadasGpxIntegration::saveGpx );
  connect( actionImportGpx, &QAction::triggered, this, &KadasGpxIntegration::openGpx );

  kApp->mainWindow()->addCustomDropHandler( &mDropHandler );
}

KadasGpxIntegration::~KadasGpxIntegration()
{
  kApp->mainWindow()->removeCustomDropHandler( &mDropHandler );
}

QgsAnnotationLayer *KadasGpxIntegration::getOrCreateAnnotationLayer()
{
  if ( !mLastAnnotationLayer )
  {
    mLastAnnotationLayer = KadasAnnotationLayerRegistry::getOrCreateAnnotationLayer( KadasAnnotationLayerRegistry::StandardLayer::RoutesLayer );
  }
  return mLastAnnotationLayer;
}

void KadasGpxIntegration::toggleAnnotation( bool active, Variant variant )
{
  QgsMapCanvas *canvas = kApp->mainWindow()->mapCanvas();
  QAction *action = qobject_cast<QAction *>( QObject::sender() );
  if ( !active )
  {
    if ( canvas->mapTool() && canvas->mapTool()->action() == action )
      canvas->unsetMapTool( canvas->mapTool() );
    return;
  }

  const QString typeId = ( variant == Variant::Waypoint ) ? KadasGpxWaypointAnnotationItem::itemTypeId() : KadasGpxRouteAnnotationItem::itemTypeId();

  KadasAnnotationItemController *controller = KadasAnnotationControllerRegistry::instance()->controllerFor( typeId );
  if ( !controller )
    return;

  QgsAnnotationLayer *layer = getOrCreateAnnotationLayer();
  if ( !layer )
    return;

  KadasMapToolEditAnnotationItem *tool = new KadasMapToolEditAnnotationItem( canvas, controller, layer );
  tool->setMultipart( false );
  tool->setAction( action );
  // Keep the layer the user picks in the tool's chooser as the default for the
  // next GPX item.
  connect( tool, &KadasMapToolEditAnnotationItem::targetLayerChanged, this, [this]( QgsAnnotationLayer *target ) { mLastAnnotationLayer = target; } );

  kApp->mainWindow()->layerTreeView()->setCurrentLayer( layer );
  kApp->mainWindow()->layerTreeView()->setLayerVisible( layer, true );
  canvas->setMapTool( tool );
}

void KadasGpxIntegration::openGpx()
{
  QString lastDir = KadasSettingsTree::settingsLastImportExportDir->value();
  QStringList filenames = QFileDialog::getOpenFileNames( kApp->mainWindow(), tr( "Import GPX" ), lastDir, tr( "GPX Files (*.gpx)" ) );
  if ( filenames.isEmpty() )
  {
    return;
  }
  KadasSettingsTree::settingsLastImportExportDir->setValue( QFileInfo( filenames[0] ).absolutePath() );

  QStringList errors;
  for ( const QString &filename : filenames )
  {
    QString errorMsg;
    if ( !importGpx( filename, errorMsg ) )
    {
      errors.append( QString( "%1: %2" ).arg( QFileInfo( filename ).completeBaseName() ).arg( errorMsg ) );
    }
  }

  if ( errors.isEmpty() )
  {
    kApp->mainWindow()->messageBar()->pushMessage( tr( "GPX import completed" ), Qgis::Info, 5 );
  }
  else
  {
    QMessageBox::critical( kApp->mainWindow(), tr( "GPX import failed" ), tr( "The following files could not be imported:\n%1" ).arg( errors.join( "\n" ) ) );
  }
}

bool KadasGpxIntegration::importGpx( const QString &filename, QString &errorMsg )
{
  kApp->unsetMapTool();

  QFile file( filename );
  if ( !file.open( QIODevice::ReadOnly ) )
  {
    errorMsg = tr( "Failed to open the input file." );
    return false;
  }

  QDomDocument doc;
  if ( !doc.setContent( &file ) )
  {
    errorMsg = tr( "Failed to read input file." );
    return false;
  }

  const QString layerName = QFileInfo( filename ).completeBaseName();
  const QgsCoordinateReferenceSystem wgs84( QStringLiteral( "EPSG:4326" ) );
  QgsAnnotationLayer *layer = KadasAnnotationLayerHelpers::createLayer( layerName, wgs84 );
  QgsProject::instance()->addMapLayer( layer );

  const QDomNodeList wpts = doc.elementsByTagName( "wpt" );
  for ( int i = 0, n = wpts.size(); i < n; ++i )
  {
    const QDomElement wptEl = wpts.at( i ).toElement();
    const double lat = wptEl.attribute( "lat" ).toDouble();
    const double lon = wptEl.attribute( "lon" ).toDouble();
    const QString name = wptEl.firstChildElement( "name" ).text();

    auto *waypoint = new KadasGpxWaypointAnnotationItem( QgsPoint( lon, lat ) );
    waypoint->setName( name );
    layer->addItem( waypoint );
  }
  // Reads the points under ptsParent; returns nullptr when there are too few to draw a line.
  const auto readLine = []( const QDomElement &ptsParent, const QString &ptTagName ) -> QgsLineString * {
    const QDomNodeList pts = ptsParent.elementsByTagName( ptTagName );
    if ( pts.size() < 2 )
      return nullptr;
    auto *line = new QgsLineString();
    for ( int j = 0, m = pts.size(); j < m; ++j )
    {
      const QDomElement ptEl = pts.at( j ).toElement();
      const double lat = ptEl.attribute( "lat" ).toDouble();
      const double lon = ptEl.attribute( "lon" ).toDouble();
      line->addVertex( QgsPoint( lon, lat ) );
    }
    return line;
  };
  const auto addRoute = [layer]( QgsLineString *line, const QString &name, const QString &number ) {
    auto *route = new KadasGpxRouteAnnotationItem( line );
    route->setName( name );
    route->setNumber( number );
    layer->addItem( route );
  };
  const QDomNodeList rtes = doc.elementsByTagName( "rte" );
  for ( int i = 0, n = rtes.size(); i < n; ++i )
  {
    const QDomElement rteEl = rtes.at( i ).toElement();
    if ( QgsLineString *line = readLine( rteEl, QStringLiteral( "rtept" ) ) )
      addRoute( line, rteEl.firstChildElement( "name" ).text(), rteEl.firstChildElement( "number" ).text() );
  }
  // A track is broken into segments wherever the recording paused; each becomes its own route rather than being joined across the gap.
  const QDomNodeList trks = doc.elementsByTagName( "trk" );
  for ( int i = 0, n = trks.size(); i < n; ++i )
  {
    const QDomElement trkEl = trks.at( i ).toElement();
    QList<QgsLineString *> lines;
    for ( QDomElement segEl = trkEl.firstChildElement( "trkseg" ); !segEl.isNull(); segEl = segEl.nextSiblingElement( "trkseg" ) )
    {
      if ( QgsLineString *line = readLine( segEl, QStringLiteral( "trkpt" ) ) )
        lines.append( line );
    }
    const QString name = trkEl.firstChildElement( "name" ).text();
    const QString number = trkEl.firstChildElement( "number" ).text();
    for ( int j = 0, m = lines.size(); j < m; ++j )
    {
      // Number the segments so the routes of a split track can be told apart.
      const QString segName = m > 1 && !name.isEmpty() ? QStringLiteral( "%1 (%2/%3)" ).arg( name ).arg( j + 1 ).arg( m ) : name;
      addRoute( lines[j], segName, number );
    }
  }
  return true;
}

void KadasGpxIntegration::saveGpx()
{
  kApp->unsetMapTool();

  QDialog dialog;
  dialog.setWindowTitle( tr( "Export to GPX" ) );
  dialog.setLayout( new QVBoxLayout );
  KadasLayerSelectionWidget *layerSelectionWidget = new KadasLayerSelectionWidget( kApp->mainWindow()->mapCanvas(), kApp->mainWindow()->layerTreeView(), []( QgsMapLayer *layer ) {
    if ( auto *annoLayer = dynamic_cast<QgsAnnotationLayer *>( layer ) )
    {
      const QMap<QString, QgsAnnotationItem *> items = annoLayer->items();
      for ( auto it = items.constBegin(); it != items.constEnd(); ++it )
      {
        if ( dynamic_cast<KadasGpxWaypointAnnotationItem *>( it.value() ) || dynamic_cast<KadasGpxRouteAnnotationItem *>( it.value() ) )
        {
          return true;
        }
      }
    }
    return false;
  } );
  layerSelectionWidget->setLabel( tr( "Select layer to export:" ) );
  dialog.layout()->addWidget( layerSelectionWidget );
  QDialogButtonBox *bbox = new QDialogButtonBox( QDialogButtonBox::Ok | QDialogButtonBox::Cancel, Qt::Horizontal );
  connect( bbox, &QDialogButtonBox::accepted, &dialog, &QDialog::accept );
  connect( bbox, &QDialogButtonBox::rejected, &dialog, &QDialog::reject );
  dialog.layout()->addWidget( bbox );

  if ( dialog.exec() != QDialog::Accepted )
  {
    return;
  }

  QgsMapLayer *selectedLayer = layerSelectionWidget->getSelectedLayer();
  if ( !selectedLayer )
  {
    kApp->mainWindow()->messageBar()->pushMessage( tr( "GPX export failed" ), tr( "No layer selected" ), Qgis::Critical, 5 );
    return;
  }

  QString lastDir = KadasSettingsTree::settingsLastImportExportDir->value();
  QString filename = QFileDialog::getSaveFileName( kApp->mainWindow(), tr( "Export to GPX" ), QDir( lastDir ).absoluteFilePath( selectedLayer->name() + ".gpx" ), tr( "GPX Files (*.gpx)" ) );
  if ( filename.isEmpty() )
  {
    return;
  }
  KadasSettingsTree::settingsLastImportExportDir->setValue( QFileInfo( filename ).absolutePath() );
  if ( !filename.endsWith( ".gpx", Qt::CaseInsensitive ) )
  {
    filename += ".gpx";
  }

  QFile file( filename );
  if ( !file.open( QIODevice::WriteOnly ) )
  {
    kApp->mainWindow()->messageBar()->pushMessage( tr( "GPX export failed" ), tr( "Cannot write to file" ), Qgis::Critical, 5 );
    return;
  }

  QDomDocument doc;
  QDomElement gpxEl = doc.createElement( "gpx" );
  gpxEl.setAttribute( "version", "1.1" );
  gpxEl.setAttribute( "creator", "kadas" );
  doc.appendChild( gpxEl );

  const QgsCoordinateTransform layerToWgs84( selectedLayer->crs(), QgsCoordinateReferenceSystem( "EPSG:4326" ), QgsProject::instance()->transformContext() );

  const auto appendWaypoint = [&]( const QgsPointXY &layerPos, const QString &name ) {
    const QgsPointXY pt = layerToWgs84.transform( layerPos );
    QDomElement wptEl = doc.createElement( "wpt" );
    wptEl.setAttribute( "lon", pt.x() );
    wptEl.setAttribute( "lat", pt.y() );
    QDomElement nameEl = doc.createElement( "name" );
    nameEl.appendChild( doc.createTextNode( name ) );
    wptEl.appendChild( nameEl );
    gpxEl.appendChild( wptEl );
  };
  const auto appendRoute = [&]( const QgsAbstractGeometry *geom, const QString &name, const QString &number ) {
    QDomElement rteEl = doc.createElement( "rte" );
    QDomElement nameEl = doc.createElement( "name" );
    nameEl.appendChild( doc.createTextNode( name ) );
    rteEl.appendChild( nameEl );
    QDomElement numberEl = doc.createElement( "number" );
    numberEl.appendChild( doc.createTextNode( number ) );
    rteEl.appendChild( numberEl );
    QgsPoint pt;
    QgsVertexId vidx;
    while ( geom->nextVertex( vidx, pt ) )
    {
      const QgsPointXY wgs = layerToWgs84.transform( pt );
      QDomElement rteptEl = doc.createElement( "rtept" );
      rteptEl.setAttribute( "lon", wgs.x() );
      rteptEl.setAttribute( "lat", wgs.y() );
      rteEl.appendChild( rteptEl );
    }
    gpxEl.appendChild( rteEl );
  };

  if ( auto *annoLayer = dynamic_cast<QgsAnnotationLayer *>( selectedLayer ) )
  {
    const QMap<QString, QgsAnnotationItem *> items = annoLayer->items();
    for ( auto it = items.constBegin(); it != items.constEnd(); ++it )
    {
      if ( const auto *waypoint = dynamic_cast<const KadasGpxWaypointAnnotationItem *>( it.value() ) )
      {
        appendWaypoint( waypoint->geometry(), waypoint->name() );
      }
      else if ( const auto *route = dynamic_cast<const KadasGpxRouteAnnotationItem *>( it.value() ) )
      {
        appendRoute( route->geometry(), route->name(), route->number() );
      }
    }
  }

  file.write( doc.toString().toLocal8Bit() );

  kApp->mainWindow()->messageBar()->pushMessage( tr( "GPX export completed" ), Qgis::Info, 5 );
}

bool KadasGpxDropHandler::canHandleMimeData( const QMimeData *data )
{
  for ( const QUrl &url : data->urls() )
  {
    if ( url.toLocalFile().endsWith( ".gpx", Qt::CaseInsensitive ) )
    {
      return true;
    }
  }
  return false;
}

bool KadasGpxDropHandler::handleMimeDataV2( const QMimeData *data )
{
  int handled = 0;
  for ( const QUrl &url : data->urls() )
  {
    QString path = url.toLocalFile();
    QStringList errors;
    if ( path.endsWith( ".gpx", Qt::CaseInsensitive ) )
    {
      ++handled;
      QString errMsg;
      if ( !KadasGpxIntegration::importGpx( path, errMsg ) )
      {
        errors.append( QString( "%1: %2" ).arg( QFileInfo( path ).fileName() ).arg( errMsg ) );
      }
    }
    if ( handled > 0 )
    {
      if ( errors.isEmpty() )
      {
        kApp->mainWindow()->messageBar()->pushMessage( tr( "GPX import completed" ), Qgis::Info, 5 );
      }
      else
      {
        QMessageBox::critical( kApp->mainWindow(), tr( "GPX import failed" ), tr( "The following files could not be imported:\n%1" ).arg( errors.join( "\n" ) ) );
      }
    }
  }
  return handled > 0;
}

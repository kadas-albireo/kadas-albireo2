/***************************************************************************
    kadasmilx3dbillboards.cpp
    -------------------------
    copyright            : (C) 2026 by Denis Rouzaud
    email                : denis at opengis dot ch
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include <algorithm>
#include <cmath>
#include <memory>
#include <utility>

#include <QBuffer>
#include <QPainter>
#include <QPen>
#include <QTransform>

#include <qgis/qgs3dmapsettings.h>
#include <qgis/qgsannotationlayer.h>
#include <qgis/qgsannotationpictureitem.h>
#include <qgis/qgscoordinatereferencesystem.h>

#include "kadas/gui/annotationitems/kadasannotationlayerhelpers.h"
#include "kadas/gui/annotationitems/kadasmilx3dbillboards.h"
#include "kadas/gui/annotationitems/kadasmilxannotationitem.h"
#include "kadas/gui/annotationitems/kadasmilxlayersettings.h"
#include "kadas/gui/milx/kadasmilxclient.h"


KadasMilx3DBillboards::KadasMilx3DBillboards( Qgs3DMapSettings *mapSettings )
  : QObject( mapSettings )
  , mMapSettings( mapSettings )
{
  // Turns a burst of changes, such as a symbol being dragged, into one request to the MSS server.
  mUpdateTimer.setSingleShot( true );
  mUpdateTimer.setInterval( 200 );
  connect( &mUpdateTimer, &QTimer::timeout, this, &KadasMilx3DBillboards::updatePendingCompanions );

  connect( mMapSettings, &Qgs3DMapSettings::layersChanged, this, &KadasMilx3DBillboards::syncLayers );
  syncLayers();
}

KadasMilx3DBillboards::~KadasMilx3DBillboards()
{
  for ( auto it = mCompanions.cbegin(); it != mCompanions.cend(); ++it )
  {
    // Their handlers call into this object.
    it.key()->disconnect( it.value() );
    // Deferred: the 3D scene may still hold entities that read these layers.
    it.value()->deleteLater();
  }
}

QgsAnnotationLayer *KadasMilx3DBillboards::companionLayer( const QgsAnnotationLayer *layer ) const
{
  return mCompanions.value( layer );
}

QImage KadasMilx3DBillboards::billboardImage( const QImage &graphic, const QPoint &graphicOffset, const QPoint &userOffset, double rotation, const QPen &leaderLinePen )
{
  if ( graphic.isNull() )
    return QImage();

  // Coordinates relative to the symbol's position. The graphic turns about the point the user
  // moved it to, as KadasMilxAnnotationItem::rotationTransform() does in 2D.
  QTransform rotationTransform;
  rotationTransform.translate( userOffset.x(), userOffset.y() );
  rotationTransform.rotate( rotation );
  rotationTransform.translate( -userOffset.x(), -userOffset.y() );
  const QPoint graphicPos = graphicOffset + userOffset;
  QRectF bounds = rotationTransform.mapRect( QRectF( graphicPos, graphic.size() ) );

  // QGIS anchors a picture billboard at the middle of its bottom edge, and draws all of it at the
  // depth of that point: nothing can show below the position. So the graphic is raised until
  // nothing of it is below the position, which leaves it standing on the callout line.
  const double lift = std::max( 0.0, std::ceil( std::max( bounds.bottom(), static_cast<double>( userOffset.y() ) ) ) );
  bounds.translate( 0, -lift );
  const QPointF movedPos( userOffset.x(), userOffset.y() - lift );

  const bool hasLeaderLine = !userOffset.isNull();
  if ( hasLeaderLine )
  {
    const double margin = leaderLinePen.widthF() / 2;
    bounds |= QRectF( QPointF( 0, 0 ), movedPos ).normalized().adjusted( -margin, -margin, margin, margin );
  }

  // The position is the middle of the bottom edge: grow the image symmetrically sideways, and
  // upwards only. Only the leader line's half width may reach below, a pixel or so.
  const int halfWidth = std::max( 1, static_cast<int>( std::ceil( std::max( std::abs( bounds.left() ), std::abs( bounds.right() ) ) ) ) );
  const int above = std::max( 1, static_cast<int>( std::ceil( -bounds.top() ) ) );
  const int below = static_cast<int>( std::ceil( std::max( 0.0, bounds.bottom() ) ) );
  QImage image( 2 * halfWidth, above + below, QImage::Format_ARGB32_Premultiplied );
  image.fill( Qt::transparent );

  QPainter painter( &image );
  painter.translate( halfWidth, above );
  if ( hasLeaderLine )
  {
    // Drawn before the rotation: it marks where the symbol belongs, at the top of the callout line.
    painter.setPen( leaderLinePen );
    painter.drawLine( QPointF( 0, 0 ), movedPos );
  }
  painter.translate( 0, -lift );
  painter.setTransform( rotationTransform, /* combine */ true );
  painter.drawImage( graphicPos, graphic );
  painter.end();
  return image;
}

void KadasMilx3DBillboards::syncLayers()
{
  // The layers the map shows, each annotation layer followed by its companion layer.
  const QList<QgsMapLayer *> current = mMapSettings->layers();
  QList<QgsMapLayer *> layers;
  QSet<const QgsAnnotationLayer *> sources;
  for ( QgsMapLayer *layer : current )
  {
    if ( isCompanion( layer ) )
      continue;
    layers << layer;
    QgsAnnotationLayer *annotationLayer = qobject_cast<QgsAnnotationLayer *>( layer );
    if ( !annotationLayer || KadasAnnotationLayerHelpers::isParametricLayer( annotationLayer ) )
      continue;
    sources.insert( annotationLayer );
    QgsAnnotationLayer *companion = mCompanions.value( annotationLayer );
    layers << ( companion ? companion : createCompanion( annotationLayer ) );
  }

  // Companions of layers the map no longer shows. Deferred deletion: the 3D scene only lets go
  // of their entities once the new layer list is set below.
  for ( auto it = mCompanions.begin(); it != mCompanions.end(); )
  {
    if ( sources.contains( it.key() ) )
    {
      ++it;
      continue;
    }
    it.key()->disconnect( it.value() );
    it.value()->deleteLater();
    it = mCompanions.erase( it );
  }

  if ( layers != current )
    mMapSettings->setLayers( layers );
}

QgsAnnotationLayer *KadasMilx3DBillboards::createCompanion( QgsAnnotationLayer *layer )
{
  QgsAnnotationLayer::LayerOptions options( layer->transformContext() );
  auto *companion = new QgsAnnotationLayer( tr( "%1 (3D symbols)" ).arg( layer->name() ), options );
  // MilX symbols store their position in WGS84.
  companion->setCrs( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ) );
  // The same look as other billboards: raised above the terrain and joined to it by a line.
  KadasAnnotationLayerHelpers::ensure3DRenderer( companion );
  mCompanions.insert( layer, companion );

  // Every change to the symbols, or to how they are drawn, repaints their layer. These
  // connections end with the companion.
  connect( layer, &QgsMapLayer::repaintRequested, companion, [this, layer] { scheduleUpdate( layer ); } );
  connect( layer, &QgsMapLayer::willBeDeleted, companion, [this, layer] { removeSource( layer ); } );

  // Filled before the 3D scene first sees the layer, so the scene does not load it twice.
  updateCompanion( layer, companion );
  return companion;
}

void KadasMilx3DBillboards::removeSource( QgsAnnotationLayer *layer )
{
  QgsAnnotationLayer *companion = mCompanions.take( layer );
  if ( !companion )
    return;
  mPendingUpdates.remove( layer );

  // The layer goes too, or syncLayers() would give it a new companion while it is deleted.
  QList<QgsMapLayer *> layers = mMapSettings->layers();
  layers.removeAll( layer );
  layers.removeAll( companion );
  mMapSettings->setLayers( layers );
  companion->deleteLater();
}

bool KadasMilx3DBillboards::isCompanion( const QgsMapLayer *layer ) const
{
  return std::any_of( mCompanions.cbegin(), mCompanions.cend(), [layer]( const QgsAnnotationLayer *companion ) { return companion == layer; } );
}

void KadasMilx3DBillboards::scheduleUpdate( QgsAnnotationLayer *layer )
{
  mPendingUpdates.insert( layer );
  mUpdateTimer.start();
}

void KadasMilx3DBillboards::updatePendingCompanions()
{
  const QSet<QgsAnnotationLayer *> pending = std::exchange( mPendingUpdates, {} );
  for ( QgsAnnotationLayer *layer : pending )
  {
    if ( QgsAnnotationLayer *companion = mCompanions.value( layer ) )
    {
      updateCompanion( layer, companion );
      // The 3D scene does not follow item changes by itself: it reloads the layer on request.
      companion->trigger3DUpdate();
    }
  }
}

void KadasMilx3DBillboards::updateCompanion( QgsAnnotationLayer *layer, QgsAnnotationLayer *companion ) const
{
  companion->clear();

  // Multi point symbols cover an area: they stay draped onto the terrain.
  QList<const KadasMilxAnnotationItem *> symbols;
  const QMap<QString, QgsAnnotationItem *> items = layer->items();
  for ( const QgsAnnotationItem *item : items )
  {
    const KadasMilxAnnotationItem *symbol = dynamic_cast<const KadasMilxAnnotationItem *>( item );
    if ( symbol && symbol->enabled() && !symbol->isMultiPoint() && !symbol->points().isEmpty() && !symbol->mssString().isEmpty() )
      symbols << symbol;
  }
  if ( symbols.isEmpty() )
    return;

  // A billboard keeps its size on screen, like the symbol in 2D. So each symbol is rendered as on
  // a screen, at the center of one large enough for any symbol, and only its graphic and the
  // graphic's offset from the position are used.
  constexpr int SCREEN_SIZE = 2048;
  const QPoint screenPos( SCREEN_SIZE / 2, SCREEN_SIZE / 2 );
  QList<KadasMilxClient::NPointSymbol> requests;
  requests.reserve( symbols.size() );
  for ( const KadasMilxAnnotationItem *symbol : std::as_const( symbols ) )
  {
    const bool finalized = symbol->drawStatus() == KadasMilxAnnotationItem::DrawStatus::Finished;
    requests << KadasMilxClient::NPointSymbol( symbol->mssString(), { screenPos }, symbol->controlPoints(), {}, finalized, /* colored */ true );
  }

  const KadasMilxSymbolSettings settings = KadasMilxLayerSettings::resolve( layer );
  const double dpi = mMapSettings->outputDpi() > 0 ? mMapSettings->outputDpi() : 96;
  QList<KadasMilxClient::NPointSymbolGraphic> graphics;
  if ( !KadasMilxClient::updateSymbols( QRect( 0, 0, SCREEN_SIZE, SCREEN_SIZE ), static_cast<int>( std::round( dpi ) ), requests, settings, graphics ) || graphics.size() != requests.size() )
    return;

  const QPen leaderLinePen( settings.leaderLineColor, settings.leaderLineWidth );
  for ( int i = 0; i < symbols.size(); ++i )
  {
    const KadasMilxAnnotationItem *symbol = symbols.at( i );
    const QImage image = billboardImage( graphics.at( i ).graphic, graphics.at( i ).offset, symbol->userOffset(), symbol->rotation(), leaderLinePen );
    if ( image.isNull() )
      continue;

    QByteArray png;
    QBuffer buffer( &png );
    buffer.open( QIODevice::WriteOnly );
    image.save( &buffer, "PNG" );

    // The billboard stands on the center of the item's bounds: a square of about a metre.
    const QgsPointXY position = symbol->points().constFirst();
    constexpr double HALF_SIZE_DEGREES = 5e-6;
    const QgsRectangle bounds( position.x() - HALF_SIZE_DEGREES, position.y() - HALF_SIZE_DEGREES, position.x() + HALF_SIZE_DEGREES, position.y() + HALF_SIZE_DEGREES );
    auto picture = std::make_unique<QgsAnnotationPictureItem>( Qgis::PictureFormat::Raster, QStringLiteral( "base64:" ) + QString::fromLatin1( png.toBase64() ), bounds );
    picture->setBillboard3DScaleMode( Qgis::BillboardScaleMode::ViewIndependent );
    picture->setBillboard3DSize( image.size() );
    companion->addItem( picture.release() );
  }
}

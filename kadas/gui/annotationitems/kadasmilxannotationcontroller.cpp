/***************************************************************************
    kadasmilxannotationcontroller.cpp
    ---------------------------------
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

#include <QApplication>
#include <QIcon>
#include <QMainWindow>
#include <QMenu>
#include <QObject>
#include <QPainter>
#include <QTextStream>
#include <QUuid>
#include <limits>

#include <qgis/qgsannotationlayer.h>
#include <qgis/qgscoordinatereferencesystem.h>
#include <qgis/qgscoordinatetransform.h>
#include <qgis/qgsmapsettings.h>
#include <qgis/qgsmaptopixel.h>
#include <qgis/qgspoint.h>
#include <qgis/qgspointxy.h>
#include <qgis/qgsproject.h>
#include <qgis/qgsrendercontext.h>
#include <qgis/qgsunittypes.h>

#include <quazip/quazip.h>
#include <quazip/quazipfile.h>
#include <quazip/quazipnewinfo.h>

#include "kadas/gui/annotationitems/kadasannotationstyleeditor.h"
#include "kadas/gui/annotationitems/kadasmilxannotationcontroller.h"
#include "kadas/gui/annotationitems/kadasmilxannotationitem.h"
#include "kadas/gui/annotationitems/kadasmilxlayersettings.h"
#include "kadas/gui/milx/kadasmilxclient.h"


namespace
{
  void posPointNodeRenderer( QPainter *painter, const QPointF &screenPoint, int nodeSize )
  {
    painter->setPen( QPen( Qt::black, 1 ) );
    painter->setBrush( Qt::yellow );
    painter->drawEllipse( screenPoint.x() - 0.5 * nodeSize, screenPoint.y() - 0.5 * nodeSize, nodeSize, nodeSize );
  }

  void ctrlPointNodeRenderer( QPainter *painter, const QPointF &screenPoint, int nodeSize )
  {
    painter->setPen( QPen( Qt::black, 1 ) );
    painter->setBrush( Qt::red );
    painter->drawEllipse( screenPoint.x() - 0.5 * nodeSize, screenPoint.y() - 0.5 * nodeSize, nodeSize, nodeSize );
  }
} // namespace


QString KadasMilxAnnotationController::itemType() const
{
  return KadasMilxAnnotationItem::itemTypeId();
}

QString KadasMilxAnnotationController::itemName() const
{
  return QObject::tr( "MilX Symbol" );
}

QgsAnnotationItem *KadasMilxAnnotationController::createItem() const
{
  return new KadasMilxAnnotationItem();
}

QgsPointXY KadasMilxAnnotationController::singlePointPivot( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx )
{
  const auto *milx = static_cast<const KadasMilxAnnotationItem *>( item );
  const QPoint pivot = milx->pivot( ctx.mapSettings() );
  return ctx.mapSettings().mapToPixel().toMapCoordinates( pivot );
}

QVector<QgsPointXY> KadasMilxAnnotationController::rotationSnapshot( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx )
{
  const auto *milx = static_cast<const KadasMilxAnnotationItem *>( item );
  QVector<QgsPointXY> snapshot;
  const QList<QgsPointXY> pts = milx->points();
  const QMap<KadasMilxAttrType, QgsPointXY> attrPts = milx->attributePoints();
  snapshot.reserve( pts.size() + attrPts.size() );
  for ( const QgsPointXY &p : pts )
    snapshot.append( toMapPos( p, ctx ) );
  // Attribute control points ride along so a width or radius handle keeps
  // pointing at the same part of the symbol after the turn. QMap iterates in
  // key order, which applyRotatedPoints() relies on to put them back.
  for ( auto it = attrPts.cbegin(), itEnd = attrPts.cend(); it != itEnd; ++it )
    snapshot.append( toMapPos( it.value(), ctx ) );
  return snapshot;
}

void KadasMilxAnnotationController::applyRotatedPoints( QgsAnnotationItem *item, const QVector<QgsPointXY> &rotated, const KadasAnnotationItemContext &ctx )
{
  auto *milx = static_cast<KadasMilxAnnotationItem *>( item );
  QList<QgsPointXY> pts = milx->points();
  QMap<KadasMilxAttrType, QgsPointXY> attrPts = milx->attributePoints();
  if ( rotated.size() != pts.size() + attrPts.size() )
    return;
  for ( int i = 0; i < pts.size(); ++i )
    pts[i] = toItemPos( rotated[i], ctx );
  int i = pts.size();
  for ( auto it = attrPts.begin(), itEnd = attrPts.end(); it != itEnd; ++it, ++i )
    it.value() = toItemPos( rotated[i], ctx );
  milx->setPoints( pts );
  milx->setAttributePoints( attrPts );
}

QgsPointXY KadasMilxAnnotationController::rotationHandle( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx ) const
{
  const auto *milx = static_cast<const KadasMilxAnnotationItem *>( item );
  if ( milx->points().isEmpty() || milx->mssString().isEmpty() )
    return QgsPointXY();

  const double mupp = ctx.mapSettings().mapUnitsPerPixel();
  if ( !milx->isMultiPoint() )
  {
    // Orbit the graphic, which is what turns - and the graphic sits at the
    // offset position when the symbol has been dragged off its anchor. Clear
    // the glyph by half its nominal size so the knob never lands on it.
    constexpr double gapPixels = 6.0;
    const double reach = 0.5 * KadasMilxLayerSettings::resolve( ctx.layer() ).symbolSize + KadasAnnotationRotation::sHandleRadiusPixels + gapPixels;
    const double off = std::max( KadasAnnotationRotation::sHandleOffsetPixels, reach ) * mupp;
    return KadasAnnotationRotation::handlePos( singlePointPivot( item, ctx ), milx->rotation(), off );
  }

  if ( mRotation.active() )
    return mRotation.handle();

  // Multi point: due north of the centre, lifted clear of the northmost point
  // (attribute handles included) so the knob never sits on the symbol.
  const QVector<QgsPointXY> pts = rotationSnapshot( item, ctx );
  if ( pts.isEmpty() )
    return QgsPointXY();
  double topY = pts.front().y();
  for ( const QgsPointXY &p : pts )
    topY = std::max( topY, p.y() );
  return QgsPointXY( multiPointCenter( item, ctx ).x(), topY + KadasAnnotationRotation::sHandleOffsetPixels * mupp );
}

QgsPointXY KadasMilxAnnotationController::multiPointCenter( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx )
{
  const QList<QgsPointXY> pts = static_cast<const KadasMilxAnnotationItem *>( item )->points();
  if ( pts.isEmpty() )
    return QgsPointXY();
  double sumX = 0.0;
  double sumY = 0.0;
  for ( const QgsPointXY &p : pts )
  {
    const QgsPointXY mp = toMapPos( p, ctx );
    sumX += mp.x();
    sumY += mp.y();
  }
  return QgsPointXY( sumX / pts.size(), sumY / pts.size() );
}

QList<KadasNode> KadasMilxAnnotationController::nodes( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx ) const
{
  const auto *milx = static_cast<const KadasMilxAnnotationItem *>( item );
  const QList<QgsPointXY> &pts = milx->points();
  if ( pts.isEmpty() || milx->mssString().isEmpty() )
    return {};

  // Control point indices are draggable; the rest render as plain position nodes.
  QList<int> controlIndices;
  KadasMilxClient::getControlPointIndices( milx->mssString(), pts.size(), KadasMilxLayerSettings::resolve( ctx.layer() ), controlIndices );

  // MilX points are stored in EPSG:4326; project to the map CRS for display.
  const QgsCoordinateTransform xform( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ), ctx.mapSettings().destinationCrs(), ctx.mapSettings().transformContext() );

  QList<KadasNode> result;
  result.reserve( pts.size() );
  for ( int i = 0; i < pts.size(); ++i )
  {
    QgsPointXY mapPt = pts[i];
    try
    {
      mapPt = xform.transform( pts[i] );
    }
    catch ( const QgsCsException & )
    {
      continue;
    }
    const auto renderer = controlIndices.contains( i ) ? &ctrlPointNodeRenderer : &posPointNodeRenderer;
    result.append( { mapPt, renderer } );
  }

  const QgsPointXY handle = rotationHandle( item, ctx );
  if ( !handle.isEmpty() )
    result.append( { handle, KadasAnnotationRotation::renderHandle } );
  return result;
}

bool KadasMilxAnnotationController::startPart( QgsAnnotationItem *item, const QgsPointXY &firstPoint, const KadasAnnotationItemContext &ctx )
{
  auto *milx = static_cast<KadasMilxAnnotationItem *>( item );
  if ( milx->mssString().isEmpty() )
    return false;

  // First click: append the user point in item CRS, then let libmss
  // materialize the symbol (back-fills control points up to mMinNumPoints).
  milx->setDrawStatus( KadasMilxAnnotationItem::DrawStatus::Drawing );
  QList<QgsPointXY> pts = milx->points();
  pts.append( toItemPos( firstPoint, ctx ) );
  milx->setPoints( pts );
  milx->setPressedPoints( 1 );

  KadasMilxClient::NPointSymbol symbol = milx->toSymbol( ctx.mapSettings() );
  KadasMilxClient::NPointSymbolGraphic result;
  KadasMilxClient::updateSymbol(
    KadasMilxAnnotationItem::computeScreenExtent( ctx.mapSettings() ),
    ctx.mapSettings().outputDpi(),
    symbol,
    KadasMilxLayerSettings::resolve( ctx.layer() ),
    result,
    /* returnPoints */ true
  );
  milx->applySymbolResult( ctx.mapSettings(), result );

  return milx->pressedPoints() < milx->minNumPoints() || milx->hasVariablePoints();
}

bool KadasMilxAnnotationController::startPart( QgsAnnotationItem *item, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx )
{
  return startPart( item, positionFromDrawAttribs( item, values, ctx ), ctx );
}

void KadasMilxAnnotationController::setCurrentPoint( QgsAnnotationItem *item, const QgsPointXY &p, const KadasAnnotationItemContext &ctx )
{
  auto *milx = static_cast<KadasMilxAnnotationItem *>( item );
  if ( milx->mssString().isEmpty() || milx->drawStatus() != KadasMilxAnnotationItem::DrawStatus::Drawing )
    return;

  // Live preview: move the next non-pressed slot (index = pressedPoints) to the cursor.
  const QPoint screenPoint = ctx.mapSettings().mapToPixel().transform( p ).toQPointF().toPoint();
  KadasMilxClient::NPointSymbol symbol = milx->toSymbol( ctx.mapSettings() );
  KadasMilxClient::NPointSymbolGraphic result;
  if (
    KadasMilxClient::
      movePoint( KadasMilxAnnotationItem::computeScreenExtent( ctx.mapSettings() ), ctx.mapSettings().outputDpi(), symbol, milx->pressedPoints(), screenPoint, KadasMilxLayerSettings::resolve( ctx.layer() ), result )
  )
  {
    milx->applySymbolResult( ctx.mapSettings(), result );
  }
}

void KadasMilxAnnotationController::setCurrentAttributes( QgsAnnotationItem *item, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx )
{
  setCurrentPoint( item, positionFromDrawAttribs( item, values, ctx ), ctx );
}

bool KadasMilxAnnotationController::continuePart( QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx )
{
  auto *milx = static_cast<KadasMilxAnnotationItem *>( item );
  milx->setPressedPoints( milx->pressedPoints() + 1 );

  // Past the minimum, extra clicks append a point (variable-point symbols only).
  if ( milx->pressedPoints() >= milx->minNumPoints() && milx->hasVariablePoints() )
  {
    const QList<QgsPointXY> pts = milx->points();
    const QList<int> ctrl = milx->controlPoints();
    int index = pts.size() - 1;
    while ( index >= 0 && ctrl.contains( index ) )
      --index;
    if ( index >= 0 )
    {
      const QgsCoordinateTransform xform( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ), ctx.mapSettings().destinationCrs(), ctx.mapSettings().transformContext() );
      try
      {
        const QPoint screenPoint = ctx.mapSettings().mapToPixel().transform( xform.transform( pts[index] ) ).toQPointF().toPoint();
        KadasMilxClient::NPointSymbol symbol = milx->toSymbol( ctx.mapSettings() );
        KadasMilxClient::NPointSymbolGraphic result;
        if ( KadasMilxClient::appendPoint( KadasMilxAnnotationItem::computeScreenExtent( ctx.mapSettings() ), ctx.mapSettings().outputDpi(), symbol, screenPoint, KadasMilxLayerSettings::resolve( ctx.layer() ), result ) )
        {
          milx->applySymbolResult( ctx.mapSettings(), result );
        }
      }
      catch ( const QgsCsException & )
      {}
    }
  }
  return milx->pressedPoints() < milx->minNumPoints() || milx->hasVariablePoints();
}

void KadasMilxAnnotationController::endPart( QgsAnnotationItem *item )
{
  auto *milx = static_cast<KadasMilxAnnotationItem *>( item );
  if ( !milx->mssString().isEmpty() )
  {
    milx->setDrawStatus( KadasMilxAnnotationItem::DrawStatus::Finished );
  }
}

KadasAttribDefs KadasMilxAnnotationController::drawAttribs() const
{
  KadasAttribDefs attributes;
  attributes.insert( AttrX, KadasNumericAttribute { "x" } );
  attributes.insert( AttrY, KadasNumericAttribute { "y" } );
  return attributes;
}

KadasAttribValues KadasMilxAnnotationController::drawAttribsFromPosition( const QgsAnnotationItem *, const QgsPointXY &pos, const KadasAnnotationItemContext & ) const
{
  KadasAttribValues values;
  values.insert( AttrX, pos.x() );
  values.insert( AttrY, pos.y() );
  return values;
}

QgsPointXY KadasMilxAnnotationController::positionFromDrawAttribs( const QgsAnnotationItem *, const KadasAttribValues &values, const KadasAnnotationItemContext & ) const
{
  return QgsPointXY( values[AttrX], values[AttrY] );
}

bool KadasMilxAnnotationController::snapsWhileEditing( const KadasEditContext &editContext ) const
{
  return editContext.vidx.isValid() && editContext.vidx.part == 0 && editContext.vidx.ring == 0;
}

KadasEditContext KadasMilxAnnotationController::getEditContext( const QgsAnnotationItem *item, const QgsPointXY &pos, const KadasAnnotationItemContext &ctx ) const
{
  const auto *milx = static_cast<const KadasMilxAnnotationItem *>( item );
  const QgsCoordinateTransform xform( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ), ctx.mapSettings().destinationCrs(), ctx.mapSettings().transformContext() );
  const double tolSqr = pickTolSqr( ctx );

  // Any hover hit-test means we are no longer mid-rotation; draw the handle at
  // rest again (a drag never calls getEditContext, it goes straight to edit()).
  mRotation.deactivate();

  // 1) Geometry node hit test (ring 0, vertex = point index).
  const QList<QgsPointXY> &pts = milx->points();
  for ( int i = 0; i < pts.size(); ++i )
  {
    QgsPointXY mapPos;
    try
    {
      mapPos = xform.transform( pts[i] );
    }
    catch ( const QgsCsException & )
    {
      continue;
    }
    if ( pos.sqrDist( mapPos ) < tolSqr )
    {
      return KadasEditContext( QgsVertexId( 0, 0, i ), mapPos, drawAttribs() );
    }
  }

  // 2) Attribute control point hit test (ring 1, vertex = libmss attr id).
  const QMap<KadasMilxAttrType, QgsPointXY> attrPts = milx->attributePoints();
  for ( auto it = attrPts.cbegin(), itEnd = attrPts.cend(); it != itEnd; ++it )
  {
    QgsPointXY mapPos;
    try
    {
      mapPos = xform.transform( it.value() );
    }
    catch ( const QgsCsException & )
    {
      continue;
    }
    if ( pos.sqrDist( mapPos ) < tolSqr )
    {
      const double min = it.key() == MilxAttributeAttitude ? std::numeric_limits<double>::lowest() : 0;
      const double max = std::numeric_limits<double>::max();
      const int decimals = it.key() == MilxAttributeAttitude ? 1 : 0;
      KadasNumericAttribute::Type type = KadasNumericAttribute::Type::TypeOther;
      if ( it.key() == MilxAttributeLength || it.key() == MilxAttributeWidth || it.key() == MilxAttributeRadius )
        type = KadasNumericAttribute::Type::TypeDistance;
      else if ( it.key() == MilxAttributeAttitude )
        type = KadasNumericAttribute::Type::TypeAngle;
      KadasAttribDefs attrs;
      attrs.insert( it.key(), KadasNumericAttribute { KadasMilxClient::attributeName( it.key() ), type, min, max, decimals } );
      return KadasEditContext( QgsVertexId( 0, 1, it.key() ), mapPos, attrs );
    }
  }

  // 3) Rotation handle (part kPartRotate). A single point symbol turns its
  //    graphic about the anchor; a multi point symbol turns its control points,
  //    so snapshot those for a drift-free drag.
  const QgsPointXY handle = rotationHandle( item, ctx );
  if ( !handle.isEmpty() && pos.sqrDist( handle ) < rotationPickTolSqr( ctx ) )
  {
    if ( milx->isMultiPoint() )
      mRotation.begin( rotationSnapshot( item, ctx ), multiPointCenter( item, ctx ), handle );
    KadasAttribDefs rot;
    rot.insert( AttrAngle, KadasNumericAttribute { QObject::tr( "Angle" ), KadasNumericAttribute::Type::TypeAngle } );
    return KadasEditContext( QgsVertexId( kPartRotate, 0, 0 ), handle, rot, Qt::CrossCursor );
  }

  // 4) Whole-symbol drag fallback. Anchor on the first point; for
  //    single-point symbols shift by the user offset so the drag starts on the glyph.
  if ( hitTest( item, pos, ctx ) && !pts.isEmpty() )
  {
    QgsPointXY refMap;
    try
    {
      refMap = xform.transform( pts.front() );
    }
    catch ( const QgsCsException & )
    {
      return KadasEditContext();
    }
    if ( !milx->isMultiPoint() )
    {
      const QPoint anchorScreen = ctx.mapSettings().mapToPixel().transform( refMap ).toQPointF().toPoint();
      refMap = ctx.mapSettings().mapToPixel().toMapCoordinates( anchorScreen + milx->userOffset() );
    }
    return KadasEditContext( QgsVertexId(), refMap, KadasAttribDefs(), Qt::ArrowCursor );
  }
  return KadasEditContext();
}

void KadasMilxAnnotationController::edit( QgsAnnotationItem *item, const KadasEditContext &editContext, const QgsPointXY &newPoint, const KadasAnnotationItemContext &ctx )
{
  auto *milx = static_cast<KadasMilxAnnotationItem *>( item );

  if ( editContext.vidx.part == kPartRotate )
  {
    const bool snap = ctx.modifiers() & Qt::ShiftModifier;
    if ( milx->isMultiPoint() )
    {
      if ( mRotation.hasSnapshot() )
        applyRotatedPoints( item, mRotation.dragTo( newPoint, snap ), ctx );
    }
    else
    {
      const double angle = KadasAnnotationRotation::angleFromHandle( singlePointPivot( item, ctx ), newPoint );
      milx->setRotation( KadasAnnotationRotation::snapAngle( angle, snap ) );
    }
    return;
  }

  if ( editContext.vidx.isValid() )
  {
    // Move a single node.
    if ( milx->isMultiPoint() )
    {
      const QPoint screenPoint = ctx.mapSettings().mapToPixel().transform( newPoint ).toQPointF().toPoint();
      KadasMilxClient::NPointSymbol symbol = milx->toSymbol( ctx.mapSettings() );
      KadasMilxClient::NPointSymbolGraphic result;
      const QRect screenRect = KadasMilxAnnotationItem::computeScreenExtent( ctx.mapSettings() );
      const int dpi = ctx.mapSettings().outputDpi();
      if ( editContext.vidx.ring == 0 )
      {
        if ( KadasMilxClient::movePoint( screenRect, dpi, symbol, editContext.vidx.vertex, screenPoint, KadasMilxLayerSettings::resolve( ctx.layer() ), result ) )
          milx->applySymbolResult( ctx.mapSettings(), result );
      }
      else if ( editContext.vidx.ring == 1 )
      {
        if ( KadasMilxClient::moveAttributePoint( screenRect, dpi, symbol, editContext.vidx.vertex, screenPoint, KadasMilxLayerSettings::resolve( ctx.layer() ), result ) )
          milx->applySymbolResult( ctx.mapSettings(), result );
      }
    }
    else
    {
      // Single-point symbols: update the geometry directly, bypassing libmss.
      const QgsPointXY itemPos = toItemPos( newPoint, ctx );
      milx->setPoints( { itemPos } );
    }
  }
  else if ( milx->isMultiPoint() )
  {
    // Whole-symbol drag (multipoint): translate every point by the same map-space delta.
    if ( milx->points().isEmpty() )
      return;
    const QgsPointXY refMap = toMapPos( milx->points().front(), ctx );
    const double mdx = newPoint.x() - refMap.x();
    const double mdy = newPoint.y() - refMap.y();
    QList<QgsPointXY> pts = milx->points();
    for ( QgsPointXY &p : pts )
    {
      const QgsPointXY mp = toMapPos( p, ctx );
      p = toItemPos( QgsPointXY( mp.x() + mdx, mp.y() + mdy ), ctx );
    }
    milx->setPoints( pts );
    QMap<KadasMilxAttrType, QgsPointXY> aps = milx->attributePoints();
    for ( auto it = aps.begin(), itEnd = aps.end(); it != itEnd; ++it )
    {
      const QgsPointXY mp = toMapPos( it.value(), ctx );
      it.value() = toItemPos( QgsPointXY( mp.x() + mdx, mp.y() + mdy ), ctx );
    }
    milx->setAttributePoints( aps );
  }
  else
  {
    // Whole-symbol drag (single-point): record screen-space user offset.
    if ( milx->points().isEmpty() )
      return;
    const QPoint anchorScreen = ctx.mapSettings().mapToPixel().transform( toMapPos( milx->points().front(), ctx ) ).toQPointF().toPoint();
    const QPoint newScreen = ctx.mapSettings().mapToPixel().transform( newPoint ).toQPointF().toPoint();
    milx->setUserOffset( newScreen - anchorScreen );
  }
}

void KadasMilxAnnotationController::edit( QgsAnnotationItem *item, const KadasEditContext &editContext, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx )
{
  auto *milx = static_cast<KadasMilxAnnotationItem *>( item );
  if ( editContext.vidx.part == kPartRotate )
  {
    if ( milx->isMultiPoint() )
    {
      if ( mRotation.hasSnapshot() )
        applyRotatedPoints( item, mRotation.applyAngle( values[AttrAngle], KadasAnnotationRotation::sHandleOffsetPixels * ctx.mapSettings().mapUnitsPerPixel() ), ctx );
    }
    else
    {
      milx->setRotation( values[AttrAngle] );
    }
    return;
  }
  if ( values.size() == 1 )
  {
    // Single shape attribute (length / width / radius / attitude): store it, then recompute via libmss.
    const KadasMilxAttrType attr = static_cast<KadasMilxAttrType>( values.firstKey() );
    QMap<KadasMilxAttrType, double> attrs = milx->attributes();
    attrs[attr] = values[values.firstKey()];
    milx->setAttributes( attrs );

    KadasMilxClient::NPointSymbol symbol = milx->toSymbol( ctx.mapSettings() );
    KadasMilxClient::NPointSymbolGraphic result;
    KadasMilxClient::updateSymbol(
      KadasMilxAnnotationItem::computeScreenExtent( ctx.mapSettings() ),
      ctx.mapSettings().outputDpi(),
      symbol,
      KadasMilxLayerSettings::resolve( ctx.layer() ),
      result,
      /* returnPoints */ true
    );
    milx->applySymbolResult( ctx.mapSettings(), result );
  }
  else
  {
    edit( item, editContext, QgsPointXY( values[AttrX], values[AttrY] ), ctx );
  }
}

KadasAttribValues KadasMilxAnnotationController::editAttribsFromPosition( const QgsAnnotationItem *item, const KadasEditContext &editContext, const QgsPointXY &pos, const KadasAnnotationItemContext &ctx ) const
{
  if ( editContext.vidx.part == kPartRotate )
  {
    const auto *milx = static_cast<const KadasMilxAnnotationItem *>( item );
    KadasAttribValues v;
    v.insert( AttrAngle, milx->isMultiPoint() ? mRotation.angleFromCursor( pos ) : KadasAnnotationRotation::angleFromHandle( singlePointPivot( item, ctx ), pos ) );
    return v;
  }
  if ( editContext.attributes.size() == 1 )
  {
    // Report the stored attribute value, not a position-derived one.
    const auto *milx = static_cast<const KadasMilxAnnotationItem *>( item );
    const KadasMilxAttrType attr = static_cast<KadasMilxAttrType>( editContext.attributes.firstKey() );
    KadasAttribValues values;
    values.insert( attr, milx->attributes().value( attr, 0.0 ) );
    return values;
  }
  return drawAttribsFromPosition( item, pos, ctx );
}

QgsPointXY KadasMilxAnnotationController::positionFromEditAttribs(
  const QgsAnnotationItem *item, const KadasEditContext &editContext, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx
) const
{
  if ( editContext.vidx.part == kPartRotate )
  {
    const auto *milx = static_cast<const KadasMilxAnnotationItem *>( item );
    const double off = KadasAnnotationRotation::sHandleOffsetPixels * ctx.mapSettings().mapUnitsPerPixel();
    if ( milx->isMultiPoint() )
      return mRotation.handleForAngle( values[AttrAngle], off );
    return KadasAnnotationRotation::handlePos( singlePointPivot( item, ctx ), values[AttrAngle], off );
  }
  if ( values.size() == 1 )
  {
    const auto *milx = static_cast<const KadasMilxAnnotationItem *>( item );
    const KadasMilxAttrType attr = static_cast<KadasMilxAttrType>( values.firstKey() );
    const QgsPointXY itemPos = milx->attributePoints().value( attr );
    return toMapPos( itemPos, ctx );
  }
  return positionFromDrawAttribs( item, values, ctx );
}

bool KadasMilxAnnotationController::supportsLayer( const QgsAnnotationLayer *layer ) const
{
  return KadasAnnotationItemController::supportsLayer( layer ) && layer->crs() == QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) );
}

QgsCoordinateReferenceSystem KadasMilxAnnotationController::preferredLayerCrs() const
{
  return QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) );
}

QgsPointXY KadasMilxAnnotationController::position( const QgsAnnotationItem *item ) const
{
  const auto *milx = static_cast<const KadasMilxAnnotationItem *>( item );
  if ( milx->points().isEmpty() )
    return QgsPointXY();
  return milx->points().front();
}

void KadasMilxAnnotationController::setPosition( QgsAnnotationItem *item, const QgsPointXY &pos )
{
  auto *milx = static_cast<KadasMilxAnnotationItem *>( item );
  QList<QgsPointXY> pts = milx->points();
  if ( pts.isEmpty() )
  {
    milx->setPoints( { pos } );
    return;
  }
  const QgsPointXY anchor = pts.front();
  const double dx = pos.x() - anchor.x();
  const double dy = pos.y() - anchor.y();
  translate( milx, dx, dy );
}

void KadasMilxAnnotationController::translate( QgsAnnotationItem *item, double dx, double dy )
{
  auto *milx = static_cast<KadasMilxAnnotationItem *>( item );
  QList<QgsPointXY> pts = milx->points();
  for ( QgsPointXY &p : pts )
    p.set( p.x() + dx, p.y() + dy );
  milx->setPoints( pts );
  // Attribute points live in the same CRS as the geometry; translate them in lockstep.
  QMap<KadasMilxAttrType, QgsPointXY> aps = milx->attributePoints();
  for ( auto it = aps.begin(), itEnd = aps.end(); it != itEnd; ++it )
  {
    it.value().set( it.value().x() + dx, it.value().y() + dy );
  }
  milx->setAttributePoints( aps );
}

QString KadasMilxAnnotationController::asKml( const QgsAnnotationItem *item, const QgsCoordinateReferenceSystem &itemCrs, const QgsRenderContext &renderContext, QuaZip *kmzZip ) const
{
  // Mirrors the legacy KadasMilxItem::asKml: render at a world extent, store
  // the PNG in the KMZ, then emit a Placemark (single-point) or GroundOverlay (multipoint).
  if ( !kmzZip )
    return QString();

  const auto *milx = static_cast<const KadasMilxAnnotationItem *>( item );
  if ( milx->mssString().isEmpty() || milx->points().isEmpty() )
    return QString();

  // Transient QgsMapSettings mimicking the legacy export render context (world extent in EPSG:4326).
  const QgsRectangle worldExtent( -180., -90., 180., 90. );
  const double factor = QgsUnitTypes::fromUnitToUnitFactor( Qgis::DistanceUnit::Degrees, Qgis::DistanceUnit::Meters ) * renderContext.scaleFactor() * 1000 / renderContext.rendererScale();
  QgsMapSettings ms;
  ms.setDestinationCrs( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ) );
  ms.setExtent( worldExtent );
  ms.setOutputSize( QSize( static_cast<int>( worldExtent.width() * factor ), static_cast<int>( worldExtent.height() * factor ) ) );
  ms.setOutputDpi( renderContext.painter() && renderContext.painter()->device() ? renderContext.painter()->device()->logicalDpiX() : 96 );
  ms.setTransformContext( renderContext.transformContext() );

  KadasMilxClient::NPointSymbol symbol = milx->toSymbol( ms );
  KadasMilxClient::NPointSymbolGraphic result;
  if ( !KadasMilxClient::updateSymbol( KadasMilxAnnotationItem::computeScreenExtent( ms ), ms.outputDpi(), symbol, KadasMilxLayerSettings::resolve( renderContext ), result, /* returnPoints */ true ) )
  {
    return QString();
  }

  QString fileName = QUuid::createUuid().toString();
  fileName = fileName.mid( 1, fileName.length() - 2 ) + QStringLiteral( ".png" );
  QuaZipFile outputFile( kmzZip );
  QuaZipNewInfo info( fileName );
  info.setPermissions( QFile::ReadOwner | QFile::ReadUser | QFile::ReadGroup | QFile::ReadOther );
  if ( !outputFile.open( QIODevice::WriteOnly, info ) || !result.graphic.save( &outputFile, "PNG" ) )
  {
    return QString();
  }

  // Item geometry is always EPSG:4326; itemCrs is informational here.
  QgsPoint pos( milx->points().front() );
  if ( itemCrs.isValid() && itemCrs != QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ) )
  {
    pos.transform( QgsCoordinateTransform( itemCrs, QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ), QgsProject::instance() ) );
  }

  QString outString;
  QTextStream outStream( &outString );

  if ( !milx->isMultiPoint() )
  {
    const double hotSpotX = -result.offset.x();
    const double hotSpotY = -result.offset.y();
    QString id = QUuid::createUuid().toString();
    id = id.mid( 1, id.length() - 2 );
    outStream << "<StyleMap id=\"" << id << "\">\n";
    for ( const QString &key : { QStringLiteral( "normal" ), QStringLiteral( "highlight" ) } )
    {
      outStream << "  <Pair>\n    <key>" << key << "</key>\n    <Style>\n      <IconStyle>\n";
      outStream << "        <scale>1.0</scale>\n";
      outStream << "        <Icon><href>" << fileName << "</href></Icon>\n";
      outStream << "        <hotSpot x=\"" << hotSpotX << "\" y=\"" << hotSpotY << "\" xunits=\"insetPixels\" yunits=\"insetPixels\" />\n";
      outStream << "      </IconStyle>\n    </Style>\n  </Pair>\n";
    }
    outStream << "</StyleMap>\n";
    outStream << "<Placemark>\n";
    outStream << "  <name>" << milx->militaryName() << "</name>\n";
    outStream << "  <styleUrl>#" << id << "</styleUrl>\n";
    outStream << "  <Point>\n";
    outStream << "    <coordinates>" << QString::number( pos.x(), 'f', 10 ) << "," << QString::number( pos.y(), 'f', 10 ) << ",0</coordinates>\n";
    outStream << "  </Point>\n";
    outStream << "</Placemark>\n";
  }
  else
  {
    const QPoint offset = result.adjustedPoints.front() + result.offset;
    const QgsPointXY pNW = ms.mapToPixel().toMapCoordinates( offset.x(), offset.y() );
    const QgsPointXY pSE = ms.mapToPixel().toMapCoordinates( offset.x() + result.graphic.width(), offset.y() + result.graphic.height() );
    outStream << "<GroundOverlay>\n";
    outStream << "<name>" << milx->militaryName() << "</name>\n";
    outStream << "<Icon><href>" << fileName << "</href></Icon>\n";
    outStream << "<LatLonBox>\n";
    outStream << "<north>" << pNW.y() << "</north>\n";
    outStream << "<south>" << pSE.y() << "</south>\n";
    outStream << "<east>" << pSE.x() << "</east>\n";
    outStream << "<west>" << pNW.x() << "</west>\n";
    outStream << "</LatLonBox>\n";
    outStream << "</GroundOverlay>\n";
  }
  outStream.flush();
  return outString;
}

namespace
{
  // Topmost main window, used as parent for libmss' modal symbol editor dialog.
  WId mainWindowWid()
  {
    for ( QWidget *widget : QApplication::topLevelWidgets() )
    {
      if ( qobject_cast<QMainWindow *>( widget ) )
        return widget->effectiveWinId();
    }
    return 0;
  }
} // namespace

void KadasMilxAnnotationController::populateContextMenu( QgsAnnotationItem *item, QMenu *menu, const KadasEditContext &editContext, const QgsPointXY &clickPos, const KadasAnnotationItemContext &ctx )
{
  auto *milx = static_cast<KadasMilxAnnotationItem *>( item );
  if ( milx->mssString().isEmpty() )
    return;

  const QRect screenRect = KadasMilxAnnotationItem::computeScreenExtent( ctx.mapSettings() );
  const int dpi = ctx.mapSettings().outputDpi();
  const QPoint screenPos = ctx.mapSettings().mapToPixel().transform( clickPos ).toQPointF().toPoint();
  KadasMilxClient::NPointSymbol symbol = milx->toSymbol( ctx.mapSettings() );

  // Symbol editor (libmss modal dialog) — also wired up on double-click.
  menu->addAction( QIcon( QStringLiteral( ":/kadas/icons/editor" ) ), QObject::tr( "Symbol editor..." ), [milx, &ctxRef = ctx, screenRect, dpi, symbol]() mutable {
    KadasMilxClient::NPointSymbolGraphic result;
    QString newMssString = milx->mssString();
    QString newMilitaryName = milx->militaryName();
    if ( KadasMilxClient::editSymbol( screenRect, dpi, symbol, newMssString, newMilitaryName, KadasMilxLayerSettings::resolve( ctxRef.layer() ), result, mainWindowWid() ) )
    {
      milx->setMssString( newMssString );
      milx->setMilitaryName( newMilitaryName );
      milx->applySymbolResult( ctxRef.mapSettings(), result );
    }
  } );

  if ( milx->isMultiPoint() )
  {
    if ( editContext.vidx.vertex >= 0 )
    {
      // Right-click on an existing node → delete (if libmss allows).
      QAction *actionDeletePoint = menu->addAction( QIcon( QStringLiteral( ":/kadas/icons/delete_node" ) ), QObject::tr( "Delete node" ), [milx, &ctxRef = ctx, screenRect, dpi, symbol, editContext]() mutable {
        KadasMilxClient::NPointSymbolGraphic result;
        if ( KadasMilxClient::deletePoint( screenRect, dpi, symbol, editContext.vidx.vertex, KadasMilxLayerSettings::resolve( ctxRef.layer() ), result ) )
          milx->applySymbolResult( ctxRef.mapSettings(), result );
      } );
      bool canDelete = false;
      actionDeletePoint->setEnabled( KadasMilxClient::canDeletePoint( symbol, KadasMilxLayerSettings::resolve( ctx.layer() ), editContext.vidx.vertex, canDelete ) && canDelete );
    }
    else
    {
      // Right-click on the symbol body → insert a node at the click.
      menu->addAction( QIcon( QStringLiteral( ":/kadas/icons/add_node" ) ), QObject::tr( "Add node" ), [milx, &ctxRef = ctx, screenRect, dpi, symbol, screenPos]() mutable {
        KadasMilxClient::NPointSymbolGraphic result;
        if ( KadasMilxClient::insertPoint( screenRect, dpi, symbol, screenPos, KadasMilxLayerSettings::resolve( ctxRef.layer() ), result ) )
          milx->applySymbolResult( ctxRef.mapSettings(), result );
      } );
    }
  }
  else
  {
    // Single-point symbols carry a screen-space user offset; offer to reset.
    QAction *action = menu->addAction( QObject::tr( "Reset offset" ), [milx]() { milx->setUserOffset( QPoint() ); } );
    action->setEnabled( !milx->userOffset().isNull() );

    QAction *resetRotation = menu->addAction( QObject::tr( "Reset rotation" ), [milx]() { milx->setRotation( 0.0 ); } );
    resetRotation->setEnabled( !qgsDoubleNear( milx->rotation(), 0.0 ) );
  }
}

bool KadasMilxAnnotationController::symbolPreviewWhileDrawing( const QgsAnnotationItem *item ) const
{
  // libmss redraws the whole graphic from the control points on every click and
  // every move, so the symbol under construction looks nothing like the polyline
  // a rubber band would trace through those points. Nothing to preview until a
  // symbol has been picked.
  return !static_cast<const KadasMilxAnnotationItem *>( item )->mssString().isEmpty();
}

KadasAnnotationStyleEditor *KadasMilxAnnotationController::createStyleEditor( QWidget *parent ) const
{
  return new KadasMilxStyleEditor( parent );
}

void KadasMilxAnnotationController::onDoubleClick( QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx )
{
  auto *milx = static_cast<KadasMilxAnnotationItem *>( item );
  if ( milx->mssString().isEmpty() )
    return;

  const QRect screenRect = KadasMilxAnnotationItem::computeScreenExtent( ctx.mapSettings() );
  const int dpi = ctx.mapSettings().outputDpi();
  KadasMilxClient::NPointSymbol symbol = milx->toSymbol( ctx.mapSettings() );

  KadasMilxClient::NPointSymbolGraphic result;
  QString newMssString = milx->mssString();
  QString newMilitaryName = milx->militaryName();
  if ( KadasMilxClient::editSymbol( screenRect, dpi, symbol, newMssString, newMilitaryName, KadasMilxLayerSettings::resolve( ctx.layer() ), result, mainWindowWid() ) )
  {
    milx->setMssString( newMssString );
    milx->setMilitaryName( newMilitaryName );
    milx->applySymbolResult( ctx.mapSettings(), result );
  }
}

bool KadasMilxAnnotationController::hitTest( const QgsAnnotationItem *item, const QgsPointXY &pos, const KadasAnnotationItemContext &ctx ) const
{
  const auto *milx = static_cast<const KadasMilxAnnotationItem *>( item );
  if ( milx->points().isEmpty() || milx->mssString().isEmpty() )
    return false;

  // Defer the hit test to libmss: the rendered glyph is typically much
  // larger than the convex hull of its control points.
  KadasMilxClient::NPointSymbol symbol = milx->toSymbol( ctx.mapSettings() );
  if ( symbol.xml.isEmpty() || symbol.points.isEmpty() )
    return false;
  // Account for the user-applied screen-space offset before asking libmss.
  for ( QPoint &p : symbol.points )
    p += milx->userOffset();

  // libmss knows nothing of the rotation the painter applies, so test against the
  // upright graphic by turning the click back by the same angle about the pivot.
  const QPoint screenPos = milx->rotationTransform( symbol.points.front() ).inverted().map( ctx.mapSettings().mapToPixel().transform( pos ).toQPointF().toPoint() );
  QList<KadasMilxClient::NPointSymbol> symbols { symbol };
  int selectedSymbol = -1;
  QRect bbox;
  return KadasMilxClient::pickSymbol( symbols, screenPos, KadasMilxLayerSettings::resolve( ctx.layer() ), selectedSymbol, bbox ) && selectedSymbol >= 0;
}

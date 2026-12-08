/***************************************************************************
    kadaspolygonannotationcontroller.cpp
    ------------------------------------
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

#include <QAction>
#include <QIcon>
#include <QMenu>
#include <QObject>
#include <QPainter>
#include <QTextStream>
#include <algorithm>
#include <memory>

#include <qgis/qgsannotationpolygonitem.h>
#include <qgis/qgscoordinatereferencesystem.h>
#include <qgis/qgscoordinatetransform.h>
#include <qgis/qgscurvepolygon.h>
#include <qgis/qgsdistancearea.h>
#include <qgis/qgsfillsymbol.h>
#include <qgis/qgsfillsymbollayer.h>
#include <qgis/qgsgeometry.h>
#include <qgis/qgslinestring.h>
#include <qgis/qgsmapsettings.h>
#include <qgis/qgspoint.h>
#include <qgis/qgspointxy.h>
#include <qgis/qgspolygon.h>
#include <qgis/qgsproject.h>
#include <qgis/qgssettingsentryimpl.h>

#include "kadas/gui/annotationitems/kadasannotationrotation.h"
#include "kadas/gui/annotationitems/kadasannotationvertexedit.h"
#include "kadas/gui/annotationitems/kadasannotationzindex.h"
#include "kadas/gui/annotationitems/kadasannotationstyleeditor.h"
#include "kadas/gui/annotationitems/kadaspolygonannotationcontroller.h"


// ----- Persisted last-used style ----------------------------------------

const QgsSettingsEntryDouble *KadasPolygonAnnotationController::settingsStrokeWidth
  = new QgsSettingsEntryDouble( QStringLiteral( "polygon-stroke-width" ), sTreeAnnotation, 0.5, QStringLiteral( "Last-used polygon outline width (mm)." ) );
const QgsSettingsEntryColor *KadasPolygonAnnotationController::settingsFillColor
  = new QgsSettingsEntryColor( QStringLiteral( "polygon-fill-color" ), sTreeAnnotation, QColor( 255, 0, 0, 80 ), QStringLiteral( "Last-used polygon fill color." ) );
const QgsSettingsEntryColor *KadasPolygonAnnotationController::settingsStrokeColor
  = new QgsSettingsEntryColor( QStringLiteral( "polygon-stroke-color" ), sTreeAnnotation, QColor( 255, 0, 0 ), QStringLiteral( "Last-used polygon outline color." ) );
const QgsSettingsEntryInteger *KadasPolygonAnnotationController::settingsStrokeStyle
  = new QgsSettingsEntryInteger( QStringLiteral( "polygon-stroke-style" ), sTreeAnnotation, static_cast<int>( Qt::SolidLine ), QStringLiteral( "Last-used polygon outline style." ) );
const QgsSettingsEntryInteger *KadasPolygonAnnotationController::settingsBrushStyle
  = new QgsSettingsEntryInteger( QStringLiteral( "polygon-brush-style" ), sTreeAnnotation, static_cast<int>( Qt::SolidPattern ), QStringLiteral( "Last-used polygon fill style." ) );

namespace
{
  inline QgsAnnotationPolygonItem *asPolygon( QgsAnnotationItem *item )
  {
    Q_ASSERT( item && item->type() == QLatin1String( "polygon" ) );
    return static_cast<QgsAnnotationPolygonItem *>( item );
  }
  inline const QgsAnnotationPolygonItem *asPolygon( const QgsAnnotationItem *item )
  {
    Q_ASSERT( item && item->type() == QLatin1String( "polygon" ) );
    return static_cast<const QgsAnnotationPolygonItem *>( item );
  }

  // vidx.part sentinel for the rotation handle (real vertices use part 0).
  constexpr int kPartRotate = 1;

  //! Returns the mutable exterior LineString of the polygon, cloning it via setGeometry() for in-place edits.
  QgsLineString *takeMutableExterior( QgsAnnotationPolygonItem *item )
  {
    const QgsCurvePolygon *poly = item->geometry();
    if ( !poly )
    {
      auto fresh = new QgsPolygon();
      fresh->setExteriorRing( new QgsLineString() );
      item->setGeometry( fresh );
      return qgsgeometry_cast<QgsLineString *>( fresh->exteriorRing() );
    }
    QgsCurvePolygon *cloned = poly->clone();
    item->setGeometry( cloned );
    return qgsgeometry_cast<QgsLineString *>( cloned->exteriorRing() );
  }
} // namespace


QString KadasPolygonAnnotationController::itemType() const
{
  return QStringLiteral( "polygon" );
}

QString KadasPolygonAnnotationController::itemName() const
{
  return QObject::tr( "Polygon" );
}

QgsAnnotationItem *KadasPolygonAnnotationController::createItem() const
{
  auto poly = new QgsPolygon();
  poly->setExteriorRing( new QgsLineString() );
  auto *item = new QgsAnnotationPolygonItem( poly );
  item->setZIndex( KadasAnnotationZIndex::Polygon );
  return item;
}

QList<KadasNode> KadasPolygonAnnotationController::nodes( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx ) const
{
  QList<KadasNode> result;
  const QgsCurvePolygon *poly = asPolygon( item )->geometry();
  if ( !poly )
    return result;
  const QgsCurve *ring = poly->exteriorRing();
  if ( !ring )
    return result;
  // Skip the closing duplicate vertex when the ring is closed.
  const int last = distinctVertexCount( ring );
  for ( int i = 0; i < last; ++i )
  {
    const QgsPoint p = ring->vertexAt( QgsVertexId( 0, 0, i ) );
    result.append( { toMapPos( QgsPointXY( p.x(), p.y() ), ctx ) } );
  }
  // Rotation handle above the geometric centroid (needs a real polygon).
  if ( last >= 3 )
  {
    QgsPointXY handle;
    if ( mRotation.active() )
    {
      // Follow the cursor while rotating.
      handle = mRotation.handle();
    }
    else
    {
      handle = restHandleMap( poly, ctx );
    }
    result.append( { handle, KadasAnnotationRotation::renderHandle } );
  }
  // Midpoint handles: the only way to grow a polygon once it is finished, since
  // digitizing cannot be resumed. This is also what rescues a ring left with two
  // vertices, which renders as a line and has no area to speak of. Left out while
  // digitizing, where the rubber-band segments would sprout handles that chase
  // the cursor, and shown only under the pointer, so they do not bury the
  // vertices the rest of the time.
  if ( !ctx.digitizing() )
  {
    const int segments = segmentCount( ring );
    for ( int i = 0; i < segments; ++i )
    {
      const QgsPointXY mid = segmentMidpointMap( ring, i, ctx );
      if ( KadasAnnotationVertexEdit::isRevealed( mid, ctx ) )
        result.append( { mid, KadasAnnotationVertexEdit::renderHandle } );
    }
  }
  return result;
}

int KadasPolygonAnnotationController::distinctVertexCount( const QgsCurve *ring )
{
  const int n = ring ? ring->numPoints() : 0;
  return ( n > 1 && ring->vertexAt( QgsVertexId( 0, 0, 0 ) ) == ring->vertexAt( QgsVertexId( 0, 0, n - 1 ) ) ) ? n - 1 : n;
}

int KadasPolygonAnnotationController::segmentCount( const QgsCurve *ring )
{
  const int distinct = distinctVertexCount( ring );
  if ( distinct < 2 )
    return 0;
  // A two-vertex ring runs out and back along the same stretch: one handle, not
  // two coincident ones.
  return distinct == 2 ? 1 : distinct;
}

QgsPointXY KadasPolygonAnnotationController::segmentMidpointMap( const QgsCurve *ring, int segment, const KadasAnnotationItemContext &ctx )
{
  if ( segment < 0 || segment >= segmentCount( ring ) )
    return QgsPointXY();
  const int distinct = distinctVertexCount( ring );
  const QgsPoint a = ring->vertexAt( QgsVertexId( 0, 0, segment ) );
  const QgsPoint b = ring->vertexAt( QgsVertexId( 0, 0, ( segment + 1 ) % distinct ) );
  const QgsPointXY am = toMapPos( QgsPointXY( a.x(), a.y() ), ctx );
  const QgsPointXY bm = toMapPos( QgsPointXY( b.x(), b.y() ), ctx );
  return QgsPointXY( 0.5 * ( am.x() + bm.x() ), 0.5 * ( am.y() + bm.y() ) );
}

bool KadasPolygonAnnotationController::canDeleteVertex( const QgsCurve *ring, int vertex )
{
  // Three vertices are the least a polygon can carry; below that it stops
  // enclosing anything.
  const int distinct = distinctVertexCount( ring );
  return distinct > 3 && vertex >= 0 && vertex < distinct;
}

void KadasPolygonAnnotationController::deleteVertex( QgsAnnotationItem *item, int vertex )
{
  // Checked against the geometry as it stands: taking the mutable copy first
  // would swap the item's geometry for a clone even when the delete is refused,
  // dangling whatever the caller still holds a raw pointer to.
  const QgsCurvePolygon *poly = asPolygon( item )->geometry();
  if ( !poly || !canDeleteVertex( poly->exteriorRing(), vertex ) )
    return;
  QgsLineString *ring = takeMutableExterior( asPolygon( item ) );
  if ( !ring )
    return;
  const int n = ring->numPoints();
  const bool closed = n > 1 && ring->pointN( 0 ) == ring->pointN( n - 1 );
  ring->deleteVertex( QgsVertexId( 0, 0, vertex ) );
  // Removing the first vertex leaves the closing duplicate standing on a vertex
  // that is gone; re-close the ring on whichever vertex is first now.
  if ( vertex == 0 && closed && ring->numPoints() > 1 )
    ring->moveVertex( QgsVertexId( 0, 0, ring->numPoints() - 1 ), ring->pointN( 0 ) );
}

QgsPointXY KadasPolygonAnnotationController::restHandleMap( const QgsCurvePolygon *poly, const KadasAnnotationItemContext &ctx ) const
{
  const QgsPointXY centerMap = centroidMap( poly, ctx );
  const double off = KadasAnnotationRotation::sHandleOffsetPixels * ctx.mapSettings().mapUnitsPerPixel();
  // Lift the handle above the polygon's northmost extent (not just the centroid)
  // so it always sits clear of the shape, then a fixed gap further out.
  double topMapY = centerMap.y();
  if ( const QgsCurve *ring = poly->exteriorRing() )
  {
    const int n = ring->numPoints();
    for ( int i = 0; i < n; ++i )
    {
      const QgsPoint p = ring->vertexAt( QgsVertexId( 0, 0, i ) );
      topMapY = std::max( topMapY, toMapPos( QgsPointXY( p.x(), p.y() ), ctx ).y() );
    }
  }
  return QgsPointXY( centerMap.x(), topMapY + off );
}

bool KadasPolygonAnnotationController::startPart( QgsAnnotationItem *item, const QgsPointXY &firstPoint, const KadasAnnotationItemContext &ctx )
{
  const QgsPointXY ip = toItemPos( firstPoint, ctx );
  // Seed anchor + rubber band + closing vertex to keep the ring valid.
  auto *ring = new QgsLineString();
  ring->addVertex( QgsPoint( ip.x(), ip.y() ) );
  ring->addVertex( QgsPoint( ip.x(), ip.y() ) );
  ring->addVertex( QgsPoint( ip.x(), ip.y() ) );
  auto *poly = new QgsPolygon();
  poly->setExteriorRing( ring );
  asPolygon( item )->setGeometry( poly );
  return true;
}

bool KadasPolygonAnnotationController::startPart( QgsAnnotationItem *item, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx )
{
  return startPart( item, QgsPointXY( values[AttrX], values[AttrY] ), ctx );
}

void KadasPolygonAnnotationController::setCurrentPoint( QgsAnnotationItem *item, const QgsPointXY &p, const KadasAnnotationItemContext &ctx )
{
  QgsLineString *ring = takeMutableExterior( asPolygon( item ) );
  if ( !ring )
    return;
  const int n = ring->numPoints();
  if ( n < 2 )
    return;
  const QgsPointXY ip = toItemPos( p, ctx );
  // Move the rubber-band vertex (second-to-last; last is the closing duplicate).
  ring->moveVertex( QgsVertexId( 0, 0, n - 2 ), QgsPoint( ip.x(), ip.y() ) );
}

void KadasPolygonAnnotationController::setCurrentAttributes( QgsAnnotationItem *item, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx )
{
  setCurrentPoint( item, QgsPointXY( values[AttrX], values[AttrY] ), ctx );
}

bool KadasPolygonAnnotationController::continuePart( QgsAnnotationItem *item, const KadasAnnotationItemContext & )
{
  QgsLineString *ring = takeMutableExterior( asPolygon( item ) );
  if ( !ring )
    return false;
  const int n = ring->numPoints();
  // Ring layout while drawing: [v0, ..., v_{n-3}, rubber_band, closing=v0].
  if ( n < 3 )
    return true;
  // If rubber band collapsed onto the previous vertex, drop it and finish.
  if ( ring->pointN( n - 2 ) == ring->pointN( n - 3 ) )
  {
    ring->deleteVertex( QgsVertexId( 0, 0, n - 2 ) );
    return false;
  }
  // Insert a new rubber-band vertex before the closing one.
  ring->insertVertex( QgsVertexId( 0, 0, n - 1 ), ring->pointN( n - 2 ) );
  return true;
}

void KadasPolygonAnnotationController::endPart( QgsAnnotationItem * )
{}

KadasAttribDefs KadasPolygonAnnotationController::drawAttribs() const
{
  KadasAttribDefs attributes;
  attributes.insert( AttrX, KadasNumericAttribute { "x" } );
  attributes.insert( AttrY, KadasNumericAttribute { "y" } );
  return attributes;
}

KadasAttribValues KadasPolygonAnnotationController::drawAttribsFromPosition( const QgsAnnotationItem *, const QgsPointXY &pos, const KadasAnnotationItemContext & ) const
{
  KadasAttribValues values;
  values.insert( AttrX, pos.x() );
  values.insert( AttrY, pos.y() );
  return values;
}

QgsPointXY KadasPolygonAnnotationController::positionFromDrawAttribs( const QgsAnnotationItem *, const KadasAttribValues &values, const KadasAnnotationItemContext & ) const
{
  return QgsPointXY( values[AttrX], values[AttrY] );
}

bool KadasPolygonAnnotationController::snapsWhileEditing( const KadasEditContext &editContext ) const
{
  return editContext.vidx.isValid() && ( editContext.vidx.part == 0 || KadasAnnotationVertexEdit::isInsertHandle( editContext.vidx ) );
}

KadasEditContext KadasPolygonAnnotationController::getEditContext( const QgsAnnotationItem *item, const QgsPointXY &pos, const KadasAnnotationItemContext &ctx ) const
{
  const QgsCurvePolygon *poly = asPolygon( item )->geometry();
  if ( !poly )
    return KadasEditContext();
  const QgsCurve *ring = poly->exteriorRing();
  if ( !ring )
    return KadasEditContext();
  // Any hover hit-test means we are no longer mid-rotation; draw the handle at
  // rest again (a drag never calls getEditContext, it goes straight to edit()).
  mRotation.deactivate();
  const int n = ring->numPoints();
  const int last = distinctVertexCount( ring );
  for ( int i = 0; i < last; ++i )
  {
    const QgsPoint p = ring->vertexAt( QgsVertexId( 0, 0, i ) );
    const QgsPointXY mp = toMapPos( QgsPointXY( p.x(), p.y() ), ctx );
    if ( pos.sqrDist( mp ) < pickTolSqr( ctx ) )
    {
      return KadasEditContext( QgsVertexId( 0, 0, i ), mp, drawAttribs() );
    }
  }
  // Midpoint handles. The pick tolerance is well inside the radius that reveals
  // them in nodes(), so nothing invisible can be grabbed. Tested before the body
  // hit below, which covers the boundary they sit on.
  if ( !ctx.digitizing() )
  {
    const int segments = segmentCount( ring );
    for ( int i = 0; i < segments; ++i )
    {
      const QgsPointXY mid = segmentMidpointMap( ring, i, ctx );
      if ( pos.sqrDist( mid ) < pickTolSqr( ctx ) )
      {
        KadasEditContext ec( QgsVertexId( KadasAnnotationVertexEdit::kPartInsert, 0, i ), mid, drawAttribs() );
        ec.appliesOnClick = true;
        return ec;
      }
    }
  }
  // Rotation handle: snapshot the ring (map coords) and pivot for a drift-free drag.
  if ( last >= 3 )
  {
    const QgsPointXY centerMap = centroidMap( poly, ctx );
    const QgsPointXY handle = restHandleMap( poly, ctx );
    if ( pos.sqrDist( handle ) < rotationPickTolSqr( ctx ) )
    {
      QVector<QgsPointXY> verticesMap;
      verticesMap.reserve( n );
      for ( int i = 0; i < n; ++i )
      {
        const QgsPoint p = ring->vertexAt( QgsVertexId( 0, 0, i ) );
        verticesMap.append( toMapPos( QgsPointXY( p.x(), p.y() ), ctx ) );
      }
      mRotation.begin( verticesMap, centerMap, handle );
      KadasAttribDefs rot;
      rot.insert( AttrAngle, KadasNumericAttribute { "angle", KadasNumericAttribute::Type::TypeAngle } );
      return KadasEditContext( QgsVertexId( kPartRotate, 0, 0 ), handle, rot, Qt::CrossCursor );
    }
  }
  // Fall back: a click inside the polygon body selects it for whole-geometry
  // move. Use actual containment, not bbox (a U-shaped polygon's bbox covers
  // the empty gap between its arms).
  if ( last > 0 )
  {
    const QgsPointXY itemPos = toItemPos( pos, ctx );
    std::unique_ptr<QgsCurvePolygon> clone( poly->clone() );
    const QgsGeometry probe( clone.release() );
    if ( probe.contains( &itemPos ) )
    {
      const QgsPoint p0 = ring->vertexAt( QgsVertexId( 0, 0, 0 ) );
      const QgsPointXY refPos = toMapPos( QgsPointXY( p0.x(), p0.y() ), ctx );
      return KadasEditContext( QgsVertexId(), refPos, KadasAttribDefs(), Qt::ArrowCursor );
    }
  }
  return KadasEditContext();
}

void KadasPolygonAnnotationController::beginEdit( const QgsAnnotationItem *, const KadasEditContext &editContext, const KadasAnnotationItemContext & )
{
  // Armed here rather than in getEditContext(), which also runs as the hit test
  // for every other item under the cursor and would keep disarming this one.
  if ( KadasAnnotationVertexEdit::isInsertHandle( editContext.vidx ) )
    mInsert.arm( editContext.vidx.vertex );
  else
    mInsert.disarm();
}

void KadasPolygonAnnotationController::edit( QgsAnnotationItem *item, const KadasEditContext &editContext, const QgsPointXY &newPoint, const KadasAnnotationItemContext &ctx )
{
  if ( editContext.vidx.part == kPartRotate )
  {
    if ( !mRotation.hasSnapshot() )
      return;
    QgsLineString *ring = takeMutableExterior( asPolygon( item ) );
    if ( !ring || ring->numPoints() != mRotation.vertexCount() )
      return;
    const QVector<QgsPointXY> rotated = mRotation.dragTo( newPoint, ctx.modifiers() & Qt::ShiftModifier );
    for ( int i = 0; i < rotated.size(); ++i )
    {
      const QgsPointXY ip = toItemPos( rotated[i], ctx );
      ring->moveVertex( QgsVertexId( 0, 0, i ), QgsPoint( ip.x(), ip.y() ) );
    }
    return;
  }

  QgsLineString *ring = takeMutableExterior( asPolygon( item ) );
  if ( !ring )
    return;
  const int n = ring->numPoints();
  if ( KadasAnnotationVertexEdit::isInsertHandle( editContext.vidx ) )
  {
    // A hover armed the segment; the first step of the drag turns the midpoint
    // handle into a real vertex, every later step only moves that vertex. The
    // new vertex always lands after the first one, so the closing duplicate
    // stays last and needs no fixing up.
    if ( mInsert.segment() != editContext.vidx.vertex )
      mInsert.arm( editContext.vidx.vertex );
    const int segment = mInsert.segment();
    const QgsPointXY ip = toItemPos( newPoint, ctx );
    if ( mInsert.takePending() )
    {
      if ( segment >= 0 && segment + 1 <= n )
        ring->insertVertex( QgsVertexId( 0, 0, segment + 1 ), QgsPoint( ip.x(), ip.y() ) );
    }
    else if ( segment >= 0 && segment + 1 < n )
    {
      ring->moveVertex( QgsVertexId( 0, 0, segment + 1 ), QgsPoint( ip.x(), ip.y() ) );
    }
  }
  else if ( editContext.vidx.vertex >= 0 && editContext.vidx.vertex < n )
  {
    const QgsPointXY ip = toItemPos( newPoint, ctx );
    ring->moveVertex( QgsVertexId( 0, 0, editContext.vidx.vertex ), QgsPoint( ip.x(), ip.y() ) );
    // Keep the closing vertex in sync if we moved the first one.
    if ( editContext.vidx.vertex == 0 && n > 1 && ring->pointN( 0 ) != ring->pointN( n - 1 ) )
    {
      ring->moveVertex( QgsVertexId( 0, 0, n - 1 ), QgsPoint( ip.x(), ip.y() ) );
    }
  }
  else if ( n > 0 )
  {
    const QgsPoint p0 = ring->pointN( 0 );
    const QgsPointXY refMap = toMapPos( QgsPointXY( p0.x(), p0.y() ), ctx );
    const double dxMap = newPoint.x() - refMap.x();
    const double dyMap = newPoint.y() - refMap.y();
    for ( int i = 0; i < n; ++i )
    {
      const QgsPoint pi = ring->pointN( i );
      const QgsPointXY mp = toMapPos( QgsPointXY( pi.x(), pi.y() ), ctx );
      const QgsPointXY shifted = toItemPos( QgsPointXY( mp.x() + dxMap, mp.y() + dyMap ), ctx );
      ring->moveVertex( QgsVertexId( 0, 0, i ), QgsPoint( shifted.x(), shifted.y() ) );
    }
  }
}

void KadasPolygonAnnotationController::edit( QgsAnnotationItem *item, const KadasEditContext &editContext, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx )
{
  if ( editContext.vidx.part == kPartRotate )
  {
    if ( !mRotation.hasSnapshot() )
      return;
    QgsLineString *ring = takeMutableExterior( asPolygon( item ) );
    if ( !ring || ring->numPoints() != mRotation.vertexCount() )
      return;
    const double off = KadasAnnotationRotation::sHandleOffsetPixels * ctx.mapSettings().mapUnitsPerPixel();
    const QVector<QgsPointXY> rotated = mRotation.applyAngle( values[AttrAngle], off );
    for ( int i = 0; i < rotated.size(); ++i )
    {
      const QgsPointXY ip = toItemPos( rotated[i], ctx );
      ring->moveVertex( QgsVertexId( 0, 0, i ), QgsPoint( ip.x(), ip.y() ) );
    }
    return;
  }
  edit( item, editContext, QgsPointXY( values[AttrX], values[AttrY] ), ctx );
}

KadasAttribValues KadasPolygonAnnotationController::editAttribsFromPosition(
  const QgsAnnotationItem *item, const KadasEditContext &editContext, const QgsPointXY &pos, const KadasAnnotationItemContext &ctx
) const
{
  if ( editContext.vidx.part == kPartRotate )
  {
    KadasAttribValues v;
    v.insert( AttrAngle, mRotation.angleFromCursor( pos ) );
    return v;
  }
  return drawAttribsFromPosition( item, pos, ctx );
}

QgsPointXY KadasPolygonAnnotationController::positionFromEditAttribs(
  const QgsAnnotationItem *item, const KadasEditContext &editContext, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx
) const
{
  if ( editContext.vidx.part == kPartRotate )
  {
    const double off = KadasAnnotationRotation::sHandleOffsetPixels * ctx.mapSettings().mapUnitsPerPixel();
    return mRotation.handleForAngle( values[AttrAngle], off );
  }
  return positionFromDrawAttribs( item, values, ctx );
}

void KadasPolygonAnnotationController::populateContextMenu( QgsAnnotationItem *item, QMenu *menu, const KadasEditContext &editContext, const QgsPointXY &, const KadasAnnotationItemContext & )
{
  // Only a right-click on a real vertex offers to remove one; the other parts
  // hold handles, and a midpoint handle is there to add, not to remove.
  if ( editContext.vidx.part != 0 || editContext.vidx.vertex < 0 )
    return;
  const QgsCurvePolygon *poly = asPolygon( item )->geometry();
  if ( !poly )
    return;
  const QgsCurve *ring = poly->exteriorRing();
  if ( !ring )
    return;
  const int vertex = editContext.vidx.vertex;
  QAction *action = menu->addAction( QIcon( QStringLiteral( ":/kadas/icons/delete_node" ) ), QObject::tr( "Delete node" ), [item, vertex]() { deleteVertex( item, vertex ); } );
  action->setEnabled( canDeleteVertex( ring, vertex ) );
}

QgsPointXY KadasPolygonAnnotationController::position( const QgsAnnotationItem *item ) const
{
  const QgsCurvePolygon *poly = asPolygon( item )->geometry();
  if ( !poly || !poly->exteriorRing() || poly->exteriorRing()->numPoints() == 0 )
    return QgsPointXY();
  const QgsPoint p = poly->exteriorRing()->vertexAt( QgsVertexId( 0, 0, 0 ) );
  return QgsPointXY( p.x(), p.y() );
}

void KadasPolygonAnnotationController::setPosition( QgsAnnotationItem *item, const QgsPointXY &pos )
{
  QgsLineString *ring = takeMutableExterior( asPolygon( item ) );
  if ( !ring )
    return;
  const int n = ring->numPoints();
  if ( n == 0 )
    return;
  const QgsPoint p0 = ring->pointN( 0 );
  const double dx = pos.x() - p0.x();
  const double dy = pos.y() - p0.y();
  for ( int i = 0; i < n; ++i )
  {
    const QgsPoint pi = ring->pointN( i );
    ring->moveVertex( QgsVertexId( 0, 0, i ), QgsPoint( pi.x() + dx, pi.y() + dy ) );
  }
}

void KadasPolygonAnnotationController::translate( QgsAnnotationItem *item, double dx, double dy )
{
  QgsLineString *ring = takeMutableExterior( asPolygon( item ) );
  if ( !ring )
    return;
  const int n = ring->numPoints();
  for ( int i = 0; i < n; ++i )
  {
    const QgsPoint pi = ring->pointN( i );
    ring->moveVertex( QgsVertexId( 0, 0, i ), QgsPoint( pi.x() + dx, pi.y() + dy ) );
  }
}

QString KadasPolygonAnnotationController::asKml( const QgsAnnotationItem *item, const QgsCoordinateReferenceSystem &itemCrs, const QgsRenderContext &, QuaZip * ) const
{
  const QgsCurvePolygon *poly = asPolygon( item )->geometry();
  if ( !poly || !poly->exteriorRing() || poly->exteriorRing()->numPoints() == 0 )
    return QString();
  const QgsCurve *ring = poly->exteriorRing();
  QgsCoordinateTransform ct( itemCrs, QgsCoordinateReferenceSystem( "EPSG:4326" ), QgsProject::instance() );

  QString outString;
  QTextStream outStream( &outString );
  outStream << "<Placemark>\n";
  outStream << "<name></name>\n";
  outStream << "<Polygon>\n<outerBoundaryIs><LinearRing>\n<coordinates>";
  const int n = ring->numPoints();
  for ( int i = 0; i < n; ++i )
  {
    QgsPointXY p( ring->vertexAt( QgsVertexId( 0, 0, i ) ) );
    p = ct.transform( p );
    if ( i > 0 )
      outStream << " ";
    outStream << QString::number( p.x(), 'f', 10 ) << "," << QString::number( p.y(), 'f', 10 );
  }
  outStream << "</coordinates>\n</LinearRing></outerBoundaryIs>\n</Polygon>\n";
  outStream << "</Placemark>\n";
  outStream.flush();
  return outString;
}

QList<KadasAnnotationMeasurementLabel> KadasPolygonAnnotationController::measurementLabels( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx ) const
{
  QList<KadasAnnotationMeasurementLabel> labels;
  const QgsCurvePolygon *poly = asPolygon( item )->geometry();
  if ( !poly || !poly->exteriorRing() || poly->exteriorRing()->numPoints() < 3 )
    return labels;

  // Use project ellipsoid for ellipsoidal area.
  QgsDistanceArea da;
  da.setSourceCrs( ctx.itemCrs(), ctx.mapSettings().transformContext() );
  da.setEllipsoid( QgsProject::instance()->ellipsoid() );

  // One length label per exterior-ring edge, laid outside the ring - which side
  // that is depends on how the ring happens to be wound.
  const QgsCurve *ring = poly->exteriorRing();
  const int n = ring->numPoints();
  QVector<QgsPointXY> pts;
  pts.reserve( n );
  for ( int i = 0; i < n; ++i )
  {
    const QgsPoint p = ring->vertexAt( QgsVertexId( 0, 0, i ) );
    pts.append( QgsPointXY( p.x(), p.y() ) );
  }
  const InteriorSide interior = ringInteriorSide( pts );
  for ( int i = 1; i < n; ++i )
  {
    const QgsPointXY &ai = pts.at( i - 1 );
    const QgsPointXY &bi = pts.at( i );
    if ( ai == bi )
      continue; // skip rubber-band trailing duplicate / closing edge of degenerate ring
    labels.append( segmentLabel( ai, bi, formatLengthMeters( da.measureLine( ai, bi ) ), ctx, interior ) );
  }

  std::unique_ptr<QgsCurvePolygon> clone( poly->clone() );
  const QgsGeometry geom( clone.release() );
  const double area = da.measureArea( geom );
  const QgsPointXY centroidItem = geom.centroid().asPoint();

  labels.append( { toMapPos( centroidItem, ctx ), formatAreaSquareMeters( area ), true } );
  return labels;
}

void KadasPolygonAnnotationController::applyPersistedStyle( QgsAnnotationItem *item ) const
{
  auto *poly = dynamic_cast<QgsAnnotationPolygonItem *>( item );
  if ( !poly || !settingsStrokeColor->exists() )
    return;
  std::unique_ptr<QgsFillSymbol> sym( poly->symbol() ? poly->symbol()->clone() : new QgsFillSymbol() );
  if ( sym->symbolLayerCount() == 0 )
    sym->appendSymbolLayer( new QgsSimpleFillSymbolLayer() );
  auto *sl = dynamic_cast<QgsSimpleFillSymbolLayer *>( sym->symbolLayer( 0 ) );
  if ( !sl )
  {
    auto *replacement = new QgsSimpleFillSymbolLayer();
    sym->changeSymbolLayer( 0, replacement );
    sl = replacement;
  }
  sl->setStrokeWidth( settingsStrokeWidth->value() );
  sl->setColor( settingsFillColor->value() );
  sl->setStrokeColor( settingsStrokeColor->value() );
  sl->setStrokeStyle( static_cast<Qt::PenStyle>( settingsStrokeStyle->value() ) );
  sl->setBrushStyle( static_cast<Qt::BrushStyle>( settingsBrushStyle->value() ) );
  poly->setSymbol( sym.release() );
}

void KadasPolygonAnnotationController::persistStyle( const QgsAnnotationItem *item ) const
{
  const auto *poly = dynamic_cast<const QgsAnnotationPolygonItem *>( item );
  if ( !poly || !poly->symbol() || poly->symbol()->symbolLayerCount() == 0 )
    return;
  const auto *sl = dynamic_cast<const QgsSimpleFillSymbolLayer *>( poly->symbol()->symbolLayer( 0 ) );
  if ( !sl )
    return;
  settingsStrokeWidth->setValue( sl->strokeWidth() );
  settingsFillColor->setValue( sl->color() );
  settingsStrokeColor->setValue( sl->strokeColor() );
  settingsStrokeStyle->setValue( static_cast<int>( sl->strokeStyle() ) );
  settingsBrushStyle->setValue( static_cast<int>( sl->brushStyle() ) );
}

KadasAnnotationStyleEditor *KadasPolygonAnnotationController::createStyleEditor( QWidget *parent ) const
{
  return new KadasPolygonStyleEditor( parent );
}

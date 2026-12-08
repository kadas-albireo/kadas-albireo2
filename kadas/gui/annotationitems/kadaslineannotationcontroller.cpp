/***************************************************************************
    kadaslineannotationcontroller.cpp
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

#include <QAction>
#include <QIcon>
#include <QMenu>
#include <QObject>
#include <QPainter>
#include <QTextStream>
#include <memory>

#include <qgis/qgsannotationlineitem.h>
#include <qgis/qgscoordinatereferencesystem.h>
#include <qgis/qgscoordinatetransform.h>
#include <qgis/qgsdistancearea.h>
#include <qgis/qgsgeometryutils_base.h>
#include <qgis/qgslinestring.h>
#include <qgis/qgslinesymbol.h>
#include <qgis/qgslinesymbollayer.h>
#include <qgis/qgsmapsettings.h>
#include <qgis/qgsmarkersymbol.h>
#include <qgis/qgsmarkersymbollayer.h>
#include <qgis/qgspoint.h>
#include <qgis/qgspointxy.h>
#include <qgis/qgsproject.h>
#include <qgis/qgssettingsentryimpl.h>

#include "kadas/gui/annotationitems/kadasannotationrotation.h"
#include "kadas/gui/annotationitems/kadasannotationvertexedit.h"
#include "kadas/gui/annotationitems/kadasannotationzindex.h"
#include "kadas/gui/annotationitems/kadasannotationstyleeditor.h"
#include "kadas/gui/annotationitems/kadaslineannotationcontroller.h"


// ----- Persisted last-used style ----------------------------------------

const QgsSettingsEntryDouble *KadasLineAnnotationController::settingsWidth
  = new QgsSettingsEntryDouble( QStringLiteral( "line-width" ), sTreeAnnotation, 0.5, QStringLiteral( "Last-used line width (mm)." ) );
const QgsSettingsEntryColor *KadasLineAnnotationController::settingsColor
  = new QgsSettingsEntryColor( QStringLiteral( "line-color" ), sTreeAnnotation, QColor( 255, 0, 0 ), QStringLiteral( "Last-used line color." ) );
const QgsSettingsEntryInteger *KadasLineAnnotationController::settingsStyle
  = new QgsSettingsEntryInteger( QStringLiteral( "line-style" ), sTreeAnnotation, static_cast<int>( Qt::SolidLine ), QStringLiteral( "Last-used line style." ) );
const QgsSettingsEntryInteger *KadasLineAnnotationController::settingsHeadStyle
  = new QgsSettingsEntryInteger( QStringLiteral( "line-head-style" ), sTreeAnnotation, sNoEndShape, QStringLiteral( "Last-used line head marker shape (-1: none)." ) );
const QgsSettingsEntryDouble *KadasLineAnnotationController::settingsHeadSize
  = new QgsSettingsEntryDouble( QStringLiteral( "line-head-size" ), sTreeAnnotation, sDefaultEndSize, QStringLiteral( "Last-used line head size (mm)." ) );
const QgsSettingsEntryInteger *KadasLineAnnotationController::settingsTailStyle
  = new QgsSettingsEntryInteger( QStringLiteral( "line-tail-style" ), sTreeAnnotation, sNoEndShape, QStringLiteral( "Last-used line tail marker shape (-1: none)." ) );
const QgsSettingsEntryDouble *KadasLineAnnotationController::settingsTailSize
  = new QgsSettingsEntryDouble( QStringLiteral( "line-tail-size" ), sTreeAnnotation, sDefaultEndSize, QStringLiteral( "Last-used line tail size (mm)." ) );

namespace
{
  inline QgsAnnotationLineItem *asLine( QgsAnnotationItem *item )
  {
    Q_ASSERT( dynamic_cast<QgsAnnotationLineItem *>( item ) );
    return static_cast<QgsAnnotationLineItem *>( item );
  }
  inline const QgsAnnotationLineItem *asLine( const QgsAnnotationItem *item )
  {
    Q_ASSERT( dynamic_cast<const QgsAnnotationLineItem *>( item ) );
    return static_cast<const QgsAnnotationLineItem *>( item );
  }

  // vidx.part sentinel for the rotation handle (real vertices use part 0).
  constexpr int kPartRotate = 1;

  //! Placement the head/tail decoration marker line uses, one marker per line end.
  Qgis::MarkerLinePlacement endPlacement( KadasLineAnnotationController::LineEnd end )
  {
    return end == KadasLineAnnotationController::LineEnd::Head ? Qgis::MarkerLinePlacement::LastVertex : Qgis::MarkerLinePlacement::FirstVertex;
  }

  //! Returns the index of the marker-line layer decorating \a end of \a symbol, or -1 if that end is undecorated.
  int endLayerIndex( const QgsLineSymbol *symbol, KadasLineAnnotationController::LineEnd end )
  {
    for ( int i = 0; i < symbol->symbolLayerCount(); ++i )
    {
      const auto *ml = dynamic_cast<const QgsMarkerLineSymbolLayer *>( symbol->symbolLayer( i ) );
      if ( ml && ml->placements() == Qgis::MarkerLinePlacements( endPlacement( end ) ) )
        return i;
    }
    return -1;
  }

  //! Returns the simple-line layer carrying the line's own color and width, or nullptr.
  const QgsSimpleLineSymbolLayer *baseLineLayer( const QgsLineSymbol *symbol )
  {
    for ( int i = 0; i < symbol->symbolLayerCount(); ++i )
    {
      if ( const auto *sl = dynamic_cast<const QgsSimpleLineSymbolLayer *>( symbol->symbolLayer( i ) ) )
        return sl;
    }
    return nullptr;
  }

  //! Returns a mutable QgsLineString backing the item, cloning it via setGeometry() for in-place edits.
  QgsLineString *takeMutableLine( QgsAnnotationLineItem *item )
  {
    const QgsCurve *curve = item->geometry();
    if ( !curve )
    {
      auto fresh = new QgsLineString();
      item->setGeometry( fresh );
      return fresh;
    }
    QgsLineString *clone = qgsgeometry_cast<QgsLineString *>( curve->clone() );
    Q_ASSERT( clone );
    item->setGeometry( clone );
    return clone;
  }
} // namespace


QString KadasLineAnnotationController::itemType() const
{
  return QStringLiteral( "linestring" );
}

QString KadasLineAnnotationController::itemName() const
{
  return QObject::tr( "Line" );
}

QgsAnnotationItem *KadasLineAnnotationController::createItem() const
{
  auto *item = new QgsAnnotationLineItem( new QgsLineString() );
  item->setZIndex( KadasAnnotationZIndex::Line );
  return item;
}

QList<KadasNode> KadasLineAnnotationController::nodes( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx ) const
{
  QList<KadasNode> result;
  const QgsCurve *curve = asLine( item )->geometry();
  if ( !curve )
    return result;
  const int n = curve->numPoints();
  for ( int i = 0; i < n; ++i )
  {
    const QgsPoint p = curve->vertexAt( QgsVertexId( 0, 0, i ) );
    result.append( { toMapPos( QgsPointXY( p.x(), p.y() ), ctx ) } );
  }
  // Rotation handle above the geometric centroid (needs at least a segment).
  if ( n >= 2 )
  {
    QgsPointXY handle;
    if ( mRotation.active() )
    {
      // Follow the cursor while rotating.
      handle = mRotation.handle();
    }
    else
    {
      const double off = KadasAnnotationRotation::sHandleOffsetPixels * ctx.mapSettings().mapUnitsPerPixel();
      const QgsPointXY centerMap = centroidMap( curve, ctx );
      handle = KadasAnnotationRotation::VertexRotationState::restHandle( centerMap, off );
    }
    result.append( { handle, KadasAnnotationRotation::renderHandle } );
  }
  // Midpoint handles: the only way to grow a line once it is finished, since
  // digitizing cannot be resumed. Left out while digitizing, where the trailing
  // rubber-band segment would sprout one that chases the cursor, and shown only
  // under the pointer, so they do not bury the vertices the rest of the time.
  if ( !ctx.digitizing() )
  {
    const int segments = segmentCount( curve );
    for ( int i = 0; i < segments; ++i )
    {
      const QgsPointXY mid = segmentMidpointMap( curve, i, ctx );
      if ( KadasAnnotationVertexEdit::isRevealed( mid, ctx ) )
        result.append( { mid, KadasAnnotationVertexEdit::renderHandle } );
    }
  }
  return result;
}

int KadasLineAnnotationController::segmentCount( const QgsCurve *curve )
{
  const int n = curve ? curve->numPoints() : 0;
  return n >= 2 ? n - 1 : 0;
}

QgsPointXY KadasLineAnnotationController::segmentMidpointMap( const QgsCurve *curve, int segment, const KadasAnnotationItemContext &ctx )
{
  if ( segment < 0 || segment >= segmentCount( curve ) )
    return QgsPointXY();
  const QgsPoint a = curve->vertexAt( QgsVertexId( 0, 0, segment ) );
  const QgsPoint b = curve->vertexAt( QgsVertexId( 0, 0, segment + 1 ) );
  const QgsPointXY am = toMapPos( QgsPointXY( a.x(), a.y() ), ctx );
  const QgsPointXY bm = toMapPos( QgsPointXY( b.x(), b.y() ), ctx );
  return QgsPointXY( 0.5 * ( am.x() + bm.x() ), 0.5 * ( am.y() + bm.y() ) );
}

bool KadasLineAnnotationController::canDeleteVertex( const QgsCurve *curve, int vertex )
{
  // Two vertices are the least a line can carry; below that it stops being one.
  const int n = curve ? curve->numPoints() : 0;
  return n > 2 && vertex >= 0 && vertex < n;
}

void KadasLineAnnotationController::deleteVertex( QgsAnnotationItem *item, int vertex )
{
  // Checked against the geometry as it stands: taking the mutable copy first
  // would swap the item's geometry for a clone even when the delete is refused,
  // dangling whatever the caller still holds a raw pointer to.
  if ( !canDeleteVertex( asLine( item )->geometry(), vertex ) )
    return;
  QgsLineString *ls = takeMutableLine( asLine( item ) );
  if ( !ls )
    return;
  ls->deleteVertex( QgsVertexId( 0, 0, vertex ) );
}

bool KadasLineAnnotationController::startPart( QgsAnnotationItem *item, const QgsPointXY &firstPoint, const KadasAnnotationItemContext &ctx )
{
  const QgsPointXY ip = toItemPos( firstPoint, ctx );
  // Seed with two coincident points so setCurrentPoint() can rubber-band the trailing one.
  auto *ls = new QgsLineString();
  ls->addVertex( QgsPoint( ip.x(), ip.y() ) );
  ls->addVertex( QgsPoint( ip.x(), ip.y() ) );
  asLine( item )->setGeometry( ls );
  return true;
}

bool KadasLineAnnotationController::startPart( QgsAnnotationItem *item, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx )
{
  return startPart( item, QgsPointXY( values[AttrX], values[AttrY] ), ctx );
}

void KadasLineAnnotationController::setCurrentPoint( QgsAnnotationItem *item, const QgsPointXY &p, const KadasAnnotationItemContext &ctx )
{
  QgsAnnotationLineItem *line = asLine( item );
  QgsLineString *ls = takeMutableLine( line );
  const int n = ls->numPoints();
  if ( n == 0 )
    return;
  const QgsPointXY ip = toItemPos( p, ctx );
  ls->moveVertex( QgsVertexId( 0, 0, n - 1 ), QgsPoint( ip.x(), ip.y() ) );
}

void KadasLineAnnotationController::setCurrentAttributes( QgsAnnotationItem *item, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx )
{
  setCurrentPoint( item, QgsPointXY( values[AttrX], values[AttrY] ), ctx );
}

bool KadasLineAnnotationController::continuePart( QgsAnnotationItem *item, const KadasAnnotationItemContext & )
{
  QgsAnnotationLineItem *line = asLine( item );
  QgsLineString *ls = takeMutableLine( line );
  const int n = ls->numPoints();
  // If current (trailing) point coincides with the previous one, drop it and finish.
  if ( n > 2 && ls->pointN( n - 1 ) == ls->pointN( n - 2 ) )
  {
    ls->deleteVertex( QgsVertexId( 0, 0, n - 1 ) );
    return false;
  }
  if ( n == 0 )
    return true;
  // Append a duplicate of the trailing point as the new rubber-band point.
  ls->addVertex( ls->pointN( n - 1 ) );
  return true;
}

void KadasLineAnnotationController::endPart( QgsAnnotationItem * )
{}

KadasAttribDefs KadasLineAnnotationController::drawAttribs() const
{
  KadasAttribDefs attributes;
  attributes.insert( AttrX, KadasNumericAttribute { "x" } );
  attributes.insert( AttrY, KadasNumericAttribute { "y" } );
  return attributes;
}

KadasAttribValues KadasLineAnnotationController::drawAttribsFromPosition( const QgsAnnotationItem *, const QgsPointXY &pos, const KadasAnnotationItemContext & ) const
{
  KadasAttribValues values;
  values.insert( AttrX, pos.x() );
  values.insert( AttrY, pos.y() );
  return values;
}

QgsPointXY KadasLineAnnotationController::positionFromDrawAttribs( const QgsAnnotationItem *, const KadasAttribValues &values, const KadasAnnotationItemContext & ) const
{
  return QgsPointXY( values[AttrX], values[AttrY] );
}

bool KadasLineAnnotationController::snapsWhileEditing( const KadasEditContext &editContext ) const
{
  return editContext.vidx.isValid() && ( editContext.vidx.part == 0 || KadasAnnotationVertexEdit::isInsertHandle( editContext.vidx ) );
}

KadasEditContext KadasLineAnnotationController::getEditContext( const QgsAnnotationItem *item, const QgsPointXY &pos, const KadasAnnotationItemContext &ctx ) const
{
  const QgsCurve *curve = asLine( item )->geometry();
  if ( !curve )
    return KadasEditContext();
  // Any hover hit-test means we are no longer mid-rotation; draw the handle at
  // rest again (a drag never calls getEditContext, it goes straight to edit()).
  mRotation.deactivate();
  const int n = curve->numPoints();
  for ( int i = 0; i < n; ++i )
  {
    const QgsPoint p = curve->vertexAt( QgsVertexId( 0, 0, i ) );
    const QgsPointXY mp = toMapPos( QgsPointXY( p.x(), p.y() ), ctx );
    if ( pos.sqrDist( mp ) < pickTolSqr( ctx ) )
    {
      return KadasEditContext( QgsVertexId( 0, 0, i ), mp, drawAttribs() );
    }
  }
  // Midpoint handles. The pick tolerance is well inside the radius that reveals
  // them in nodes(), so nothing invisible can be grabbed. Tested before the
  // segment hit below, which covers the same stretch of line.
  if ( !ctx.digitizing() )
  {
    const int segments = segmentCount( curve );
    for ( int i = 0; i < segments; ++i )
    {
      const QgsPointXY mid = segmentMidpointMap( curve, i, ctx );
      if ( pos.sqrDist( mid ) < pickTolSqr( ctx ) )
      {
        KadasEditContext ec( QgsVertexId( KadasAnnotationVertexEdit::kPartInsert, 0, i ), mid, drawAttribs() );
        ec.appliesOnClick = true;
        return ec;
      }
    }
  }
  // Rotation handle: snapshot the line (map coords) and pivot for a drift-free drag.
  if ( n >= 2 )
  {
    const QgsPointXY centerMap = centroidMap( curve, ctx );
    const double off = KadasAnnotationRotation::sHandleOffsetPixels * ctx.mapSettings().mapUnitsPerPixel();
    const QgsPointXY handle = KadasAnnotationRotation::VertexRotationState::restHandle( centerMap, off );
    if ( pos.sqrDist( handle ) < rotationPickTolSqr( ctx ) )
    {
      QVector<QgsPointXY> verticesMap;
      verticesMap.reserve( n );
      for ( int i = 0; i < n; ++i )
      {
        const QgsPoint p = curve->vertexAt( QgsVertexId( 0, 0, i ) );
        verticesMap.append( toMapPos( QgsPointXY( p.x(), p.y() ), ctx ) );
      }
      mRotation.begin( verticesMap, centerMap, handle );
      KadasAttribDefs rot;
      rot.insert( AttrAngle, KadasNumericAttribute { "angle", KadasNumericAttribute::Type::TypeAngle } );
      return KadasEditContext( QgsVertexId( kPartRotate, 0, 0 ), handle, rot, Qt::CrossCursor );
    }
  }
  // Fall back: a hit close to any segment selects the whole line for
  // translation, anchored at the first vertex. A bbox check would be wrong
  // (a diagonal line's bbox covers vast empty space), so require a segment hit.
  if ( n >= 2 )
  {
    const double tolSqr = pickTolSqr( ctx );
    for ( int i = 1; i < n; ++i )
    {
      const QgsPoint a = curve->vertexAt( QgsVertexId( 0, 0, i - 1 ) );
      const QgsPoint b = curve->vertexAt( QgsVertexId( 0, 0, i ) );
      const QgsPointXY am = toMapPos( QgsPointXY( a.x(), a.y() ), ctx );
      const QgsPointXY bm = toMapPos( QgsPointXY( b.x(), b.y() ), ctx );
      double dx = 0;
      double dy = 0;
      const double d2 = QgsGeometryUtilsBase::sqrDistToLine( pos.x(), pos.y(), am.x(), am.y(), bm.x(), bm.y(), dx, dy, 4 * std::numeric_limits<double>::epsilon() );
      if ( d2 < tolSqr )
      {
        const QgsPoint p0 = curve->vertexAt( QgsVertexId( 0, 0, 0 ) );
        const QgsPointXY refPos = toMapPos( QgsPointXY( p0.x(), p0.y() ), ctx );
        // Mark Precise so the canvas picker prefers this stroke hit over a higher-z polygon body.
        KadasEditContext ec( QgsVertexId(), refPos, KadasAttribDefs(), Qt::ArrowCursor );
        ec.precision = KadasEditContext::HitPrecision::Precise;
        return ec;
      }
    }
  }
  return KadasEditContext();
}

void KadasLineAnnotationController::beginEdit( const QgsAnnotationItem *, const KadasEditContext &editContext, const KadasAnnotationItemContext & )
{
  // Armed here rather than in getEditContext(), which also runs as the hit test
  // for every other item under the cursor and would keep disarming this one.
  if ( KadasAnnotationVertexEdit::isInsertHandle( editContext.vidx ) )
    mInsert.arm( editContext.vidx.vertex );
  else
    mInsert.disarm();
}

void KadasLineAnnotationController::edit( QgsAnnotationItem *item, const KadasEditContext &editContext, const QgsPointXY &newPoint, const KadasAnnotationItemContext &ctx )
{
  QgsAnnotationLineItem *line = asLine( item );
  if ( editContext.vidx.part == kPartRotate )
  {
    if ( !mRotation.hasSnapshot() )
      return;
    QgsLineString *ls = takeMutableLine( line );
    if ( !ls || ls->numPoints() != mRotation.vertexCount() )
      return;
    const QVector<QgsPointXY> rotated = mRotation.dragTo( newPoint, ctx.modifiers() & Qt::ShiftModifier );
    for ( int i = 0; i < rotated.size(); ++i )
    {
      const QgsPointXY ip = toItemPos( rotated[i], ctx );
      ls->moveVertex( QgsVertexId( 0, 0, i ), QgsPoint( ip.x(), ip.y() ) );
    }
    return;
  }
  QgsLineString *ls = takeMutableLine( line );
  const int n = ls->numPoints();
  if ( KadasAnnotationVertexEdit::isInsertHandle( editContext.vidx ) )
  {
    // A hover armed the segment; the first step of the drag turns the midpoint
    // handle into a real vertex, every later step only moves that vertex.
    if ( mInsert.segment() != editContext.vidx.vertex )
      mInsert.arm( editContext.vidx.vertex );
    const int segment = mInsert.segment();
    const QgsPointXY ip = toItemPos( newPoint, ctx );
    if ( mInsert.takePending() )
    {
      if ( segment >= 0 && segment + 1 <= n )
        ls->insertVertex( QgsVertexId( 0, 0, segment + 1 ), QgsPoint( ip.x(), ip.y() ) );
    }
    else if ( segment >= 0 && segment + 1 < n )
    {
      ls->moveVertex( QgsVertexId( 0, 0, segment + 1 ), QgsPoint( ip.x(), ip.y() ) );
    }
  }
  else if ( editContext.vidx.vertex >= 0 && editContext.vidx.vertex < n )
  {
    const QgsPointXY ip = toItemPos( newPoint, ctx );
    ls->moveVertex( QgsVertexId( 0, 0, editContext.vidx.vertex ), QgsPoint( ip.x(), ip.y() ) );
  }
  else if ( n > 0 )
  {
    // Whole-geometry move: shift every vertex by (newPoint - refMapPos).
    const QgsPoint p0 = ls->pointN( 0 );
    const QgsPointXY refMap = toMapPos( QgsPointXY( p0.x(), p0.y() ), ctx );
    const double dxMap = newPoint.x() - refMap.x();
    const double dyMap = newPoint.y() - refMap.y();
    for ( int i = 0; i < n; ++i )
    {
      const QgsPoint pi = ls->pointN( i );
      const QgsPointXY mp = toMapPos( QgsPointXY( pi.x(), pi.y() ), ctx );
      const QgsPointXY shifted = toItemPos( QgsPointXY( mp.x() + dxMap, mp.y() + dyMap ), ctx );
      ls->moveVertex( QgsVertexId( 0, 0, i ), QgsPoint( shifted.x(), shifted.y() ) );
    }
  }
}

void KadasLineAnnotationController::edit( QgsAnnotationItem *item, const KadasEditContext &editContext, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx )
{
  if ( editContext.vidx.part == kPartRotate )
  {
    if ( !mRotation.hasSnapshot() )
      return;
    QgsLineString *ls = takeMutableLine( asLine( item ) );
    if ( !ls || ls->numPoints() != mRotation.vertexCount() )
      return;
    const double off = KadasAnnotationRotation::sHandleOffsetPixels * ctx.mapSettings().mapUnitsPerPixel();
    const QVector<QgsPointXY> rotated = mRotation.applyAngle( values[AttrAngle], off );
    for ( int i = 0; i < rotated.size(); ++i )
    {
      const QgsPointXY ip = toItemPos( rotated[i], ctx );
      ls->moveVertex( QgsVertexId( 0, 0, i ), QgsPoint( ip.x(), ip.y() ) );
    }
    return;
  }
  edit( item, editContext, QgsPointXY( values[AttrX], values[AttrY] ), ctx );
}

KadasAttribValues KadasLineAnnotationController::editAttribsFromPosition( const QgsAnnotationItem *item, const KadasEditContext &editContext, const QgsPointXY &pos, const KadasAnnotationItemContext &ctx ) const
{
  if ( editContext.vidx.part == kPartRotate )
  {
    KadasAttribValues v;
    v.insert( AttrAngle, mRotation.angleFromCursor( pos ) );
    return v;
  }
  return drawAttribsFromPosition( item, pos, ctx );
}

QgsPointXY KadasLineAnnotationController::positionFromEditAttribs(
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

void KadasLineAnnotationController::populateContextMenu( QgsAnnotationItem *item, QMenu *menu, const KadasEditContext &editContext, const QgsPointXY &, const KadasAnnotationItemContext & )
{
  // Only a right-click on a real vertex offers to remove one; the other parts
  // hold handles, and a midpoint handle is there to add, not to remove.
  if ( editContext.vidx.part != 0 || editContext.vidx.vertex < 0 )
    return;
  const QgsCurve *curve = asLine( item )->geometry();
  if ( !curve )
    return;
  const int vertex = editContext.vidx.vertex;
  QAction *action = menu->addAction( QIcon( QStringLiteral( ":/kadas/icons/delete_node" ) ), QObject::tr( "Delete node" ), [item, vertex]() { deleteVertex( item, vertex ); } );
  action->setEnabled( canDeleteVertex( curve, vertex ) );
}

QgsPointXY KadasLineAnnotationController::position( const QgsAnnotationItem *item ) const
{
  const QgsCurve *curve = asLine( item )->geometry();
  if ( !curve || curve->numPoints() == 0 )
    return QgsPointXY();
  const QgsPoint p = curve->vertexAt( QgsVertexId( 0, 0, 0 ) );
  return QgsPointXY( p.x(), p.y() );
}

void KadasLineAnnotationController::setPosition( QgsAnnotationItem *item, const QgsPointXY &pos )
{
  QgsAnnotationLineItem *line = asLine( item );
  QgsLineString *ls = takeMutableLine( line );
  const int n = ls->numPoints();
  if ( n == 0 )
    return;
  const QgsPoint p0 = ls->pointN( 0 );
  const double dx = pos.x() - p0.x();
  const double dy = pos.y() - p0.y();
  for ( int i = 0; i < n; ++i )
  {
    const QgsPoint pi = ls->pointN( i );
    ls->moveVertex( QgsVertexId( 0, 0, i ), QgsPoint( pi.x() + dx, pi.y() + dy ) );
  }
}

void KadasLineAnnotationController::translate( QgsAnnotationItem *item, double dx, double dy )
{
  QgsAnnotationLineItem *line = asLine( item );
  QgsLineString *ls = takeMutableLine( line );
  const int n = ls->numPoints();
  for ( int i = 0; i < n; ++i )
  {
    const QgsPoint pi = ls->pointN( i );
    ls->moveVertex( QgsVertexId( 0, 0, i ), QgsPoint( pi.x() + dx, pi.y() + dy ) );
  }
}

QString KadasLineAnnotationController::asKml( const QgsAnnotationItem *item, const QgsCoordinateReferenceSystem &itemCrs, const QgsRenderContext &, QuaZip * ) const
{
  const QgsCurve *curve = asLine( item )->geometry();
  if ( !curve || curve->numPoints() == 0 )
    return QString();

  QgsCoordinateTransform ct( itemCrs, QgsCoordinateReferenceSystem( "EPSG:4326" ), QgsProject::instance() );

  QString outString;
  QTextStream outStream( &outString );
  outStream << "<Placemark>\n";
  outStream << "<name></name>\n";
  outStream << "<LineString>\n<coordinates>";
  const int n = curve->numPoints();
  for ( int i = 0; i < n; ++i )
  {
    QgsPointXY p( curve->vertexAt( QgsVertexId( 0, 0, i ) ) );
    p = ct.transform( p );
    if ( i > 0 )
      outStream << " ";
    outStream << QString::number( p.x(), 'f', 10 ) << "," << QString::number( p.y(), 'f', 10 );
  }
  outStream << "</coordinates>\n</LineString>\n";
  outStream << "</Placemark>\n";
  outStream.flush();
  return outString;
}

QList<KadasAnnotationMeasurementLabel> KadasLineAnnotationController::measurementLabels( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx ) const
{
  QList<KadasAnnotationMeasurementLabel> labels;
  const QgsCurve *curve = asLine( item )->geometry();
  if ( !curve )
    return labels;
  const int n = curve->numPoints();
  if ( n < 2 )
    return labels;

  // Measurement uses the project ellipsoid in the item CRS; anchors are
  // transformed to the map CRS for on-canvas placement.
  QgsDistanceArea da;
  da.setSourceCrs( ctx.itemCrs(), ctx.mapSettings().transformContext() );
  da.setEllipsoid( QgsProject::instance()->ellipsoid() );

  double total = 0.0;
  for ( int i = 1; i < n; ++i )
  {
    const QgsPoint a = curve->vertexAt( QgsVertexId( 0, 0, i - 1 ) );
    const QgsPoint b = curve->vertexAt( QgsVertexId( 0, 0, i ) );
    const QgsPointXY ai( a.x(), a.y() );
    const QgsPointXY bi( b.x(), b.y() );
    if ( ai == bi )
      continue; // skip rubber-band trailing duplicate

    const double seg = da.measureLine( ai, bi );
    total += seg;

    // A line has no inside, so the label simply takes the upper side of its segment.
    labels.append( segmentLabel( ai, bi, formatLengthMeters( seg ), ctx ) );
  }

  const QgsPoint last = curve->vertexAt( QgsVertexId( 0, 0, n - 1 ) );
  labels.append( { toMapPos( QgsPointXY( last.x(), last.y() ), ctx ), QObject::tr( "Tot.: %1" ).arg( formatLengthMeters( total ) ), false } );
  return labels;
}

bool KadasLineAnnotationController::symbolPreviewWhileDrawing( const QgsAnnotationItem *item ) const
{
  const auto *line = dynamic_cast<const QgsAnnotationLineItem *>( item );
  if ( !line || !line->symbol() )
    return false;
  // Only the head/tail decorations are invisible to a rubber band: an undecorated
  // line previews identically either way, and more cheaply.
  return endDecoration( line->symbol(), LineEnd::Head ).shape.has_value() || endDecoration( line->symbol(), LineEnd::Tail ).shape.has_value();
}

void KadasLineAnnotationController::applyPersistedStyle( QgsAnnotationItem *item ) const
{
  auto *line = dynamic_cast<QgsAnnotationLineItem *>( item );
  if ( !line )
    return;
  std::unique_ptr<QgsLineSymbol> sym( line->symbol() ? line->symbol()->clone() : new QgsLineSymbol() );
  if ( sym->symbolLayerCount() == 0 )
    sym->appendSymbolLayer( new QgsSimpleLineSymbolLayer() );
  auto *sl = dynamic_cast<QgsSimpleLineSymbolLayer *>( sym->symbolLayer( 0 ) );
  if ( !sl )
  {
    auto *replacement = new QgsSimpleLineSymbolLayer();
    sym->changeSymbolLayer( 0, replacement );
    sl = replacement;
  }
  // The stroke settings only exist once a line has been styled at least once;
  // until then the item keeps its own defaults. The head/tail settings default
  // to "no decoration", so they can be applied unconditionally, which is what
  // lets the arrow tool preset a head on a fresh profile.
  if ( settingsColor->exists() )
  {
    sl->setWidth( settingsWidth->value() );
    sl->setColor( settingsColor->value() );
    sl->setPenStyle( static_cast<Qt::PenStyle>( settingsStyle->value() ) );
  }
  setEndDecoration( sym.get(), LineEnd::Head, { endShapeFromValue( settingsHeadStyle->value() ), settingsHeadSize->value() } );
  setEndDecoration( sym.get(), LineEnd::Tail, { endShapeFromValue( settingsTailStyle->value() ), settingsTailSize->value() } );
  line->setSymbol( sym.release() );
}

void KadasLineAnnotationController::persistStyle( const QgsAnnotationItem *item ) const
{
  const auto *line = dynamic_cast<const QgsAnnotationLineItem *>( item );
  if ( !line || !line->symbol() || line->symbol()->symbolLayerCount() == 0 )
    return;
  const auto *sl = dynamic_cast<const QgsSimpleLineSymbolLayer *>( line->symbol()->symbolLayer( 0 ) );
  if ( !sl )
    return;
  settingsWidth->setValue( sl->width() );
  settingsColor->setValue( sl->color() );
  settingsStyle->setValue( static_cast<int>( sl->penStyle() ) );

  const EndDecoration head = endDecoration( line->symbol(), LineEnd::Head );
  settingsHeadStyle->setValue( head.shape ? static_cast<int>( *head.shape ) : sNoEndShape );
  settingsHeadSize->setValue( head.size );
  const EndDecoration tail = endDecoration( line->symbol(), LineEnd::Tail );
  settingsTailStyle->setValue( tail.shape ? static_cast<int>( *tail.shape ) : sNoEndShape );
  settingsTailSize->setValue( tail.size );
}


// ----- Head/tail decorations --------------------------------------------

const QList<Qgis::MarkerShape> &KadasLineAnnotationController::endShapeChoices()
{
  // Only shapes that either face right (so the marker line's along-the-line
  // rotation aims them correctly) or are rotation invariant.
  static const QList<Qgis::MarkerShape> sChoices = {
    Qgis::MarkerShape::ArrowHeadFilled,
    Qgis::MarkerShape::ArrowHead,
    Qgis::MarkerShape::Circle,
    Qgis::MarkerShape::Square,
    Qgis::MarkerShape::Diamond,
  };
  return sChoices;
}

std::optional<Qgis::MarkerShape> KadasLineAnnotationController::endShapeFromValue( int value )
{
  const Qgis::MarkerShape shape = static_cast<Qgis::MarkerShape>( value );
  if ( value == sNoEndShape || !endShapeChoices().contains( shape ) )
    return std::nullopt;
  return shape;
}

void KadasLineAnnotationController::setEndDecoration( QgsLineSymbol *symbol, LineEnd end, const EndDecoration &decoration )
{
  if ( !symbol )
    return;

  if ( const int existing = endLayerIndex( symbol, end ); existing >= 0 )
    symbol->deleteSymbolLayer( existing );

  if ( !decoration.shape )
    return;

  // Match the line itself, so the decoration stays in sync with color/width edits.
  const QgsSimpleLineSymbolLayer *base = baseLineLayer( symbol );
  const QColor color = base ? base->color() : QColor( Qt::black );
  const double strokeWidth = base ? base->width() : 0.5;

  auto *marker = new QgsSimpleMarkerSymbolLayer( *decoration.shape, decoration.size );
  marker->setColor( color );
  marker->setStrokeColor( color );
  marker->setStrokeStyle( Qt::SolidLine );
  marker->setStrokeWidth( strokeWidth );
  // The marker-line rotation aims both ends forwards along the line, so the
  // tail has to be flipped to point back out of the line's start.
  marker->setAngle( end == LineEnd::Tail ? 180.0 : 0.0 );

  auto *markerLine = new QgsMarkerLineSymbolLayer( true );
  markerLine->setPlacements( endPlacement( end ) );
  markerLine->setSubSymbol( new QgsMarkerSymbol( QgsSymbolLayerList() << marker ) );
  symbol->appendSymbolLayer( markerLine );
}

KadasLineAnnotationController::EndDecoration KadasLineAnnotationController::endDecoration( const QgsLineSymbol *symbol, LineEnd end )
{
  if ( !symbol )
    return EndDecoration();
  const int idx = endLayerIndex( symbol, end );
  if ( idx < 0 )
    return EndDecoration();
  // QgsSymbolLayer::subSymbol() has no const overload, hence the cast; it is only read from.
  auto *ml = const_cast<QgsMarkerLineSymbolLayer *>( static_cast<const QgsMarkerLineSymbolLayer *>( symbol->symbolLayer( idx ) ) );
  const auto *sub = dynamic_cast<const QgsMarkerSymbol *>( ml->subSymbol() );
  if ( !sub || sub->symbolLayerCount() == 0 )
    return EndDecoration();
  const auto *marker = dynamic_cast<const QgsSimpleMarkerSymbolLayer *>( sub->symbolLayer( 0 ) );
  if ( !marker )
    return EndDecoration();
  return EndDecoration { endShapeFromValue( static_cast<int>( marker->shape() ) ), marker->size() };
}

KadasAnnotationStyleEditor *KadasLineAnnotationController::createStyleEditor( QWidget *parent ) const
{
  return new KadasLineStyleEditor( parent );
}

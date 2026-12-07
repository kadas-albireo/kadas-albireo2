/***************************************************************************
    kadasmaptooleditannotationitem.cpp
    ----------------------------------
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

#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QPushButton>
#include <QVBoxLayout>
#include <cmath>
#include <functional>
#include <limits>
#include <memory>
#include <optional>

#include <qgis/qgsannotationitem.h>
#include <qgis/qgsannotationlayer.h>
#include <qgis/qgscoordinatetransform.h>
#include <qgis/qgsexpressioncontextutils.h>
#include <qgis/qgsgeometry.h>
#include <qgis/qgslayertree.h>
#include <qgis/qgsmapcanvas.h>
#include <qgis/qgsmapcanvasitem.h>
#include <qgis/qgsmapmouseevent.h>
#include <qgis/qgsproject.h>
#include <qgis/qgsrectangle.h>
#include <qgis/qgsrendercontext.h>
#include <qgis/qgsrubberband.h>
#include <qgis/qgssnapindicator.h>
#include <qgis/qgsfeedback.h>
#include <qgis/qgssettings.h>

#include "kadas/core/kadaslayerutils.h"
#include "kadas/gui/annotationitems/kadasannotationcontrollerregistry.h"
#include "kadas/gui/annotationitems/kadasannotationitemcontext.h"
#include "kadas/gui/annotationitems/kadasannotationitemcontroller.h"
#include "kadas/gui/annotationitems/kadasannotationlayerhelpers.h"
#include "kadas/gui/annotationitems/kadasannotationstyleeditor.h"
#include "kadas/gui/kadassidepanel.h"
#include "kadas/gui/kadasfeaturepicker.h"
#include "kadas/gui/kadasfloatinginputwidget.h"
#include "kadas/gui/kadaslayerselectionwidget.h"
#include "kadas/gui/kadasmapitemtooltip.h"
#include "kadas/gui/maptools/kadasmaptooleditannotationitem.h"

class KadasMapToolEditAnnotationItem::HandlesOverlay : public QgsMapCanvasItem
{
  public:
    using NodesProvider = std::function<QList<KadasNode>()>;
    using LabelsProvider = std::function<QList<KadasAnnotationMeasurementLabel>()>;
    using GuideProvider = std::function<QList<QList<QgsPointXY>>()>;

    HandlesOverlay( QgsMapCanvas *canvas, NodesProvider nodesProvider, LabelsProvider labelsProvider, GuideProvider guideProvider )
      : QgsMapCanvasItem( canvas )
      , mNodesProvider( std::move( nodesProvider ) )
      , mLabelsProvider( std::move( labelsProvider ) )
      , mGuideProvider( std::move( guideProvider ) )
    {
      setZValue( std::numeric_limits<double>::max() );
      updateRect();
    }

    void updateRect() { setRect( mMapCanvas->mapSettings().visibleExtent() ); }

    //! Drops the cached measurement labels so the next paint recomputes them; call whenever the item itself changed.
    void invalidateLabels() { mLabels.reset(); }

    //! Optional callback that renders a live preview of the edited item straight
    //! into the overlay painter (in scene coordinates), so an in-progress edit
    //! can appear without waiting for the asynchronous canvas layer repaint.
    void setPreviewRenderer( std::function<void( QPainter * )> renderer ) { mPreviewRenderer = std::move( renderer ); }

    void paint( QPainter *painter ) override
    {
      if ( mPreviewRenderer )
      {
        painter->save();
        // The overlay painter is in item-local coordinates while the item renders
        // in scene coordinates; undo the item's scene offset so it lands correctly.
        painter->translate( -mapToScene( QPointF( 0, 0 ) ) );
        mPreviewRenderer( painter );
        painter->restore();
      }
      paintGuide( painter );
      paintMeasurementLabels( painter );
      paintHandles( painter );
    }

  private:
    void paintGuide( QPainter *painter )
    {
      if ( !mGuideProvider )
        return;
      const QList<QList<QgsPointXY>> polylines = mGuideProvider();
      if ( polylines.isEmpty() )
        return;
      painter->save();
      painter->setRenderHint( QPainter::Antialiasing, true );
      painter->setBrush( Qt::NoBrush );
      // White underlay + dark dashes, so the guide reads on any background.
      for ( const QList<QgsPointXY> &polyline : polylines )
      {
        if ( polyline.size() < 2 )
          continue;
        QPolygonF screen;
        screen.reserve( polyline.size() );
        for ( const QgsPointXY &p : polyline )
          screen.append( toCanvasCoordinates( p ) );
        painter->setPen( QPen( QColor( 255, 255, 255, 180 ), 3 ) );
        painter->drawPolyline( screen );
        QPen dash( QColor( 50, 50, 50, 220 ), 1, Qt::DashLine );
        dash.setDashPattern( { 4.0, 4.0 } );
        painter->setPen( dash );
        painter->drawPolyline( screen );
      }
      painter->restore();
    }

    void paintHandles( QPainter *painter )
    {
      if ( !mNodesProvider )
        return;
      const QList<KadasNode> nodes = mNodesProvider();
      painter->save();
      painter->setRenderHint( QPainter::Antialiasing, false );
      painter->setBrush( QBrush( Qt::white ) );
      painter->setPen( QPen( Qt::black, 1 ) );
      constexpr int sz = 8;
      for ( const KadasNode &n : nodes )
      {
        const QPointF screen = toCanvasCoordinates( n.pos );
        if ( n.render )
        {
          painter->save();
          n.render( painter, screen, sz );
          painter->restore();
        }
        else
        {
          painter->drawRect( QRectF( screen.x() - 0.5 * sz, screen.y() - 0.5 * sz, sz, sz ) );
        }
      }
      painter->restore();
    }

    void paintMeasurementLabels( QPainter *painter )
    {
      if ( !mLabelsProvider )
        return;
      // Computing these means an ellipsoidal length per edge; they depend on the
      // item alone, never on where the pointer is, so a repaint that merely
      // follows the pointer reuses them.
      if ( !mLabels )
        mLabels = mLabelsProvider();
      const QList<KadasAnnotationMeasurementLabel> &labels = *mLabels;
      if ( labels.isEmpty() )
        return;

      const QgsSettings settings;
      const int red = settings.value( QStringLiteral( "/Qgis/default_measure_color_red" ), 255 ).toInt();
      const int green = settings.value( QStringLiteral( "/Qgis/default_measure_color_green" ), 0 ).toInt();
      const int blue = settings.value( QStringLiteral( "/Qgis/default_measure_color_blue" ), 0 ).toInt();
      const QColor textColor( red, green, blue );
      const QColor backgroundColor( 255, 255, 255, 192 );
      constexpr int offsetBelow = 20; // px
      constexpr int padding = 3;
      constexpr double segmentGap = 4; // px between a segment and the label lying alongside it

      QFont font = painter->font();
      font.setPointSizeF( 9.0 );
      font.setBold( true );

      painter->save();
      painter->setFont( font );
      painter->setRenderHint( QPainter::Antialiasing, true );
      const QFontMetrics metrics( font );

      for ( const KadasAnnotationMeasurementLabel &label : labels )
      {
        const QStringList lines = label.text.split( '\n' );
        int width = 0;
        for ( const QString &l : lines )
          width = std::max( width, metrics.horizontalAdvance( l ) );
        const int height = metrics.height() * lines.size();
        // Drawn around the origin, so the placement below is a plain translate
        // (plus a rotation for a label that follows its segment).
        const QRectF box( -0.5 * ( width + 2 * padding ), -0.5 * ( height + 2 * padding ), width + 2 * padding, height + 2 * padding );
        const QPointF screen = toCanvasCoordinates( label.mapPos );

        painter->save();
        if ( !label.segment || !placeAlongSegment( painter, *label.segment, screen, 0.5 * box.height() + segmentGap ) )
          painter->translate( screen.x(), screen.y() + ( label.centered ? 0 : offsetBelow ) );
        painter->fillRect( box, backgroundColor );
        painter->setPen( textColor );
        painter->drawText( box, Qt::AlignCenter, label.text );
        painter->restore();
      }
      painter->restore();
    }

    //! Moves \a painter onto \a anchor, rotated to run along \a segment and pushed \a offset pixels off it, away from the shape's interior. Returns FALSE for a segment too short to give a direction, leaving the painter untouched.
    bool placeAlongSegment( QPainter *painter, const KadasAnnotationMeasurementLabel::Segment &segment, const QPointF &anchor, double offset )
    {
      const QPointF start = toCanvasCoordinates( segment.start );
      const QPointF end = toCanvasCoordinates( segment.end );
      const QPointF delta = end - start;
      const double length = std::hypot( delta.x(), delta.y() );
      if ( length < 1.0 )
        return false;

      QPointF dir = delta / length;
      // Taken from the segment as it runs, before the flip below reverses it.
      const QPointF normal = KadasAnnotationMeasurementLabel::Segment::labelOffsetDirection( dir, segment.interior );
      // Read the segment in whichever of its two directions keeps the text upright:
      // left to right, and bottom to top when it is vertical.
      if ( dir.x() < 0 || ( qgsDoubleNear( dir.x(), 0.0 ) && dir.y() > 0 ) )
        dir = -dir;

      painter->translate( anchor + normal * offset );
      painter->rotate( std::atan2( dir.y(), dir.x() ) * 180.0 / M_PI );
      return true;
    }

    NodesProvider mNodesProvider;
    LabelsProvider mLabelsProvider;
    GuideProvider mGuideProvider;
    std::optional<QList<KadasAnnotationMeasurementLabel>> mLabels;
    std::function<void( QPainter * )> mPreviewRenderer;
};

struct KadasMapToolEditAnnotationItem::ToolState : KadasStateHistory::State
{
    ToolState( QgsAnnotationItem *clone, DrawState ds )
      : itemClone( clone )
      , drawState( ds )
    {}
    std::unique_ptr<QgsAnnotationItem> itemClone;
    DrawState drawState = DrawState::Finished;
};


KadasMapToolEditAnnotationItem::KadasMapToolEditAnnotationItem( QgsMapCanvas *canvas, QgsAnnotationLayer *layer, const QString &itemId )
  : QgsMapTool( canvas )
  , mLayer( layer )
  , mItemId( itemId )
{
  if ( layer )
  {
    mItem = layer->item( itemId );
    if ( mItem )
      mController = KadasAnnotationControllerRegistry::instance()->controllerFor( mItem->type() );
  }
  mDrawState = DrawState::Finished;
  mAllowCreate = false;
}

KadasMapToolEditAnnotationItem::KadasMapToolEditAnnotationItem( QgsMapCanvas *canvas, KadasAnnotationItemController *controller, QgsAnnotationLayer *layer )
  : QgsMapTool( canvas )
  , mController( controller )
  , mLayer( layer )
{
  mDrawState = DrawState::Empty;
  mAllowCreate = true;
}

KadasMapToolEditAnnotationItem::~KadasMapToolEditAnnotationItem()
{
  // The bottom bar adopts the extra widget on activate() and deletes it with itself; free it here if that never happened.
  if ( mExtraTopWidget && !mExtraTopWidget->parent() )
    delete mExtraTopWidget;
}

void KadasMapToolEditAnnotationItem::activate()
{
  QgsMapTool::activate();
  setCursor( Qt::ArrowCursor );
  if ( !mTooltipWidget )
  {
    // Editing is the one time a user most wants to see what an item will look
    // like to a reader, so hovering previews it here too - but as a preview
    // only: it must not swallow the clicks and drags this tool exists for.
    mTooltipWidget = new KadasMapItemTooltip( canvas() );
    mTooltipWidget->setInteractive( false );
    connect( canvas(), &QgsMapCanvas::extentsChanged, mTooltipWidget, &KadasMapItemTooltip::clear );
  }
  if ( !mSnapIndicator )
    mSnapIndicator = new QgsSnapIndicator( canvas() );
  if ( !mController || ( !mLayer && !mAllowCreate ) )
  {
    canvas()->unsetMapTool( this );
    return;
  }

  if ( KadasLayerUtils::isLocked( mLayer ) )
  {
    // Nothing on a locked layer is edited, and nothing new goes into it. Drawing
    // carries on with whatever layer the chooser falls back to, if any.
    if ( !mAllowCreate )
    {
      canvas()->unsetMapTool( this );
      return;
    }
    mLayer = nullptr;
  }

  if ( mAllowCreate && !mItem )
  {
    if ( mLayer )
    {
      createInitialItem();
      if ( !mItem )
      {
        canvas()->unsetMapTool( this );
        return;
      }
    }
  }
  else if ( !mItem )
  {
    canvas()->unsetMapTool( this );
    return;
  }

  mStateHistory = new KadasStateHistory( this );
  if ( mItem )
    mStateHistory->push( new ToolState( mItem->clone(), mDrawState ) );
  connect( mStateHistory, &KadasStateHistory::stateChanged, this, &KadasMapToolEditAnnotationItem::stateChanged );

  mBottomBar = new KadasSidePanel( canvas() );
  // The panel is a child of the canvas, so once the pointer reaches it the
  // canvas sees no more moves. Watch it directly instead, and preview the item
  // being edited for as long as the pointer is in there.
  mBottomBar->installEventFilter( this );
  mBottomBar->setTitle( ( mAllowCreate ? tr( "Draw %1" ) : tr( "Edit %1" ) ).arg( mController->itemName() ) );
  connect( mBottomBar, &KadasSidePanel::closeRequested, this, [this] { canvas()->unsetMapTool( this ); } );

  mBottomBar->addUndoRedoRow();
  connect( mBottomBar, &KadasSidePanel::undoRequested, this, [this] { mStateHistory->undo(); } );
  connect( mBottomBar, &KadasSidePanel::redoRequested, this, [this] { mStateHistory->redo(); } );
  connect( mStateHistory, &KadasStateHistory::canUndoChanged, mBottomBar, &KadasSidePanel::setCanUndo );
  connect( mStateHistory, &KadasStateHistory::canRedoChanged, mBottomBar, &KadasSidePanel::setCanRedo );

  setupLayerSelection();

  if ( mExtraTopWidget )
  {
    mBottomBar->addRow( mExtraTopWidget );
  }

  setupStyleEditor();

  mHandles = new HandlesOverlay(
    canvas(),
    [this]() -> QList<KadasNode> {
      if ( !mItem || !mController || !mLayer )
        return {};
      KadasAnnotationItemContext ctx( mLayer, canvas()->mapSettings() );
      ctx.setDigitizing( mDrawState == DrawState::InProgress );
      ctx.setCursorPos( cursorMapPos() );
      return mController->nodes( mItem, ctx );
    },
    [this]() -> QList<KadasAnnotationMeasurementLabel> {
      if ( !mItem || !mController || !mLayer )
        return {};
      KadasAnnotationItemContext ctx( mLayer, canvas()->mapSettings() );
      return mController->measurementLabels( mItem, ctx );
    },
    [this]() -> QList<QList<QgsPointXY>> {
      if ( !mItem || !mController || !mLayer )
        return {};
      KadasAnnotationItemContext ctx( mLayer, canvas()->mapSettings() );
      return mController->editGuide( mItem, ctx );
    }
  );
  connect( canvas(), &QgsMapCanvas::extentsChanged, this, [this] {
    if ( mHandles )
    {
      mHandles->updateRect();
      mHandles->update();
    }
  } );
  if ( mLayer )
  {
    connect( mLayer.data(), &QgsMapLayer::repaintRequested, this, &KadasMapToolEditAnnotationItem::refreshHandles, Qt::UniqueConnection );
    connect( mLayer.data(), &QgsMapLayer::customPropertyChanged, this, &KadasMapToolEditAnnotationItem::targetLayerPropertyChanged, Qt::UniqueConnection );
  }
  // Watched for the leave event: once the pointer is off the canvas nothing
  // reports where it is any more, and the handles that follow it say so.
  canvas()->viewport()->installEventFilter( this );
  // Queued: this arrives from the middle of QgsMapCanvas::setLayers(), and
  // tearing the tool down from there would be re-entrant.
  connect( canvas(), &QgsMapCanvas::layersChanged, this, &KadasMapToolEditAnnotationItem::closeIfTargetLayerHidden, static_cast<Qt::ConnectionType>( Qt::QueuedConnection | Qt::UniqueConnection ) );

  if ( mStyleEditor || mExtraTopWidget || mLayerSelection )
  {
    mBottomBar->adjustSize();
    mBottomBar->show();
  }
  else
  {
    delete mBottomBar;
    mBottomBar = nullptr;
  }
}

void KadasMapToolEditAnnotationItem::refreshHandles()
{
  if ( !mHandles )
    return;
  mHandles->invalidateLabels();
  mHandles->update();
}

void KadasMapToolEditAnnotationItem::repaintHandles()
{
  if ( mHandles )
    mHandles->update();
}

void KadasMapToolEditAnnotationItem::beginEditOnce()
{
  if ( mEditBegun || !mEditContext.isValid() || !mItem || !mController || !mLayer )
    return;
  mEditBegun = true;
  const KadasAnnotationItemContext ctx( mLayer, canvas()->mapSettings() );
  mController->beginEdit( mItem, mEditContext, ctx );
}

QgsPointXY KadasMapToolEditAnnotationItem::cursorMapPos() const
{
  if ( !mCursorPosValid || !canvas() )
    return QgsPointXY();
  return canvas()->getCoordinateTransform()->toMapCoordinates( mCursorDevicePos );
}

void KadasMapToolEditAnnotationItem::renderItemPreview( QPainter *painter )
{
  if ( !mItem || !mLayer || !canvas() )
    return;
  // Render at a device pixel ratio of 1 because the overlay painter works in
  // logical (scene) pixels, matching how the handles are drawn.
  QgsMapSettings ms = canvas()->mapSettings();
  ms.setDevicePixelRatio( 1.0 );
  QgsRenderContext ctx = QgsRenderContext::fromMapSettings( ms );
  ctx.setPainter( painter );
  ctx.setCoordinateTransform( QgsCoordinateTransform( mLayer->crs(), ms.destinationCrs(), ms.transformContext() ) );
  // The layer scope is what a real render passes down (QgsMapRendererJob does the
  // same), and an item that reads per-layer settings from it - an MSS symbol
  // takes its size and line width that way - would otherwise preview with the
  // global defaults and jump on the first real repaint.
  ctx.expressionContext().appendScope( QgsExpressionContextUtils::layerScope( mLayer ) );
  QgsFeedback feedback;
  mItem->render( ctx, &feedback );
}

void KadasMapToolEditAnnotationItem::setLivePreviewEnabled( bool enabled )
{
  if ( !mHandles )
    return;
  if ( enabled )
    mHandles->setPreviewRenderer( [this]( QPainter *painter ) { renderItemPreview( painter ); } );
  else
    mHandles->setPreviewRenderer( nullptr );
}

void KadasMapToolEditAnnotationItem::updateTempRubberBand()
{
  if ( !mItem || !mController || !mLayer || !canvas() )
  {
    clearTempRubberBand();
    return;
  }
  KadasAnnotationItemContext ctx( mLayer, canvas()->mapSettings() );
  const QgsGeometry geom = mController->representativeGeometry( mItem, ctx );
  if ( geom.isEmpty() )
  {
    clearTempRubberBand();
    return;
  }
  if ( !mTempRubberBand )
  {
    mTempRubberBand = new QgsRubberBand( canvas(), geom.type() );
  }

  const double minWidth = canvas()->fontMetrics().xHeight() * .2;
  // Convert symbol widths the same way the canvas renders them: through the map
  // settings render context (physical/logical screen DPI), then back to the
  // logical pixels the rubber band paints in by undoing the device pixel ratio.
  QgsRenderContext context = QgsRenderContext::fromMapSettings( canvas()->mapSettings() );
  const double dpr = std::max( 1.0, static_cast<double>( context.devicePixelRatio() ) );
  const KadasAnnotationPreviewStyle style = mController->previewStyle( mItem );
  const double widthPx = std::max( minWidth, context.convertToPainterUnits( style.width, style.widthUnit ) / dpr );

  mTempRubberBand->setStrokeColor( style.strokeColor );
  mTempRubberBand->setFillColor( style.fillColor );
  mTempRubberBand->setBrushStyle( style.brushStyle );
  mTempRubberBand->setLineStyle( style.lineStyle );
  mTempRubberBand->setSecondaryStrokeColor( style.secondaryColor );
  mTempRubberBand->setWidth( widthPx );

  mTempRubberBand->setToGeometry( geom, mLayer->crs() );
}

void KadasMapToolEditAnnotationItem::updateDrawPreview()
{
  // The item is hidden on the layer for as long as a part is being drawn, so the
  // preview is all the user sees. A rubber band only traces the geometry, which
  // is enough unless the symbol draws something the geometry does not carry (a
  // line's arrow head); those items render their real symbol in the overlay.
  if ( mItem && mController && mController->symbolPreviewWhileDrawing( mItem ) )
  {
    clearTempRubberBand();
    setLivePreviewEnabled( true );
  }
  else
  {
    setLivePreviewEnabled( false );
    updateTempRubberBand();
  }
}

void KadasMapToolEditAnnotationItem::clearTempRubberBand()
{
  delete mTempRubberBand;
  mTempRubberBand = nullptr;
}

void KadasMapToolEditAnnotationItem::deactivate()
{
  QgsMapTool::deactivate();
  if ( canvas() )
    canvas()->viewport()->removeEventFilter( this );
  mCursorPosValid = false;
  delete mTooltipWidget;
  mTooltipWidget = nullptr;
  mPointerInEditor = false;
  if ( mEditItemHidden && mItem )
  {
    mEditItemHidden = false;
    mItem->setEnabled( true );
    invalidateSnapIndex();
  }
  if ( mAllowCreate && mDrawState != DrawState::Finished )
    clearInProgressItem();
  else if ( mAllowCreate && mItem && mController && mController->isEmpty( mItem ) )
    // A freshly created item the user never gave content to (e.g. a text item
    // with no text): discard it instead of leaving an invisible empty item.
    clearInProgressItem();
  clearTempRubberBand();
  if ( mLayer )
    mLayer->triggerRepaint();
  delete mBottomBar;
  mBottomBar = nullptr;
  mStyleEditor = nullptr;
  mLayerSelection = nullptr;
  if ( mHandles )
  {
    canvas()->scene()->removeItem( mHandles );
    delete mHandles;
    mHandles = nullptr;
  }
  delete mStateHistory;
  mStateHistory = nullptr;
  delete mSnapIndicator;
  mSnapIndicator = nullptr;
  clearNumericInput();
}

QgsPointXY KadasMapToolEditAnnotationItem::snapAndIndicate( const QgsPointXY &mapPoint )
{
  KadasSnapping snapping( canvas() );
  const bool excludeSelf = mDrawState == DrawState::InProgress || mEditContext.isValid();
  const QgsPointLocator::Match match = excludeSelf ? snapping.snapToMap( mapPoint, mLayer, mItemId ) : snapping.snapToMap( mapPoint );
  if ( mSnapIndicator )
    mSnapIndicator->setMatch( match );
  return match.isValid() ? match.point() : mapPoint;
}

void KadasMapToolEditAnnotationItem::clearSnapIndicator()
{
  if ( mSnapIndicator )
    mSnapIndicator->setMatch( QgsPointLocator::Match() );
}

void KadasMapToolEditAnnotationItem::invalidateSnapIndex()
{
  if ( mLayer )
    emit mLayer->itemsChanged();
}

void KadasMapToolEditAnnotationItem::canvasPressEvent( QgsMapMouseEvent *e )
{
  if ( mTooltipWidget )
    mTooltipWidget->clear();
  if ( mAllowCreate && !mLayer )
  {
    // The chooser has nothing to offer, every suitable layer being locked:
    // nothing can be drawn until a new layer is created there.
    if ( e->button() == Qt::LeftButton )
      emit messageEmitted( tr( "No unlocked layer to draw into, create a new one." ) );
    else if ( e->button() == Qt::RightButton )
      canvas()->unsetMapTool( this );
    return;
  }
  if ( !mItem || !mController || !mLayer )
    return;

  if ( mPressedButton != Qt::NoButton )
    return;
  mPressedButton = e->button();
  mDragMoved = false;

  if ( e->button() == Qt::RightButton )
  {
    if ( mAllowCreate && mDrawState == DrawState::InProgress )
    {
      finishPart();
      return;
    }
    const PickedItem hit = pickItemAt( e->mapPoint() );
    if ( !hit.isEmpty() )
      showContextMenu( hit.layer, hit.itemId, e->mapPoint(), e->globalPosition().toPoint() );
    else
      canvas()->unsetMapTool( this );
    return;
  }

  if ( e->button() != Qt::LeftButton )
    return;

  if ( mEditContext.isValid() )
  {
    beginEditOnce();
    return;
  }

  if ( !mAllowCreate && mDrawState != DrawState::InProgress )
  {
    const PickedItem hit = pickItemAt( e->mapPoint() );
    if ( !hit.isEmpty() && !( hit.layer == mLayer.data() && hit.itemId == mItemId ) )
    {
      switchToItem( hit.layer, hit.itemId );
      return;
    }
  }

  if ( !mAllowCreate )
    return;

  addPoint( snapAndIndicate( e->mapPoint() ) );
}

void KadasMapToolEditAnnotationItem::addPoint( const QgsPointXY &pos )
{
  if ( !mAllowCreate || !mItem || !mController || !mLayer )
    return;

  KadasAnnotationItemContext ctx( mLayer, canvas()->mapSettings() );

  switch ( mDrawState )
  {
    case DrawState::Empty:
      startPart( pos );
      break;

    case DrawState::InProgress:
      mController->setCurrentPoint( mItem, pos, ctx );
      if ( !mController->continuePart( mItem, ctx ) )
      {
        finishPart();
      }
      else
      {
        updateDrawPreview();
        pushState();
      }
      break;

    case DrawState::Finished:
      if ( !mMultipart )
      {
        // Drop the just-finished item if it never received content (e.g. a text
        // item left blank) rather than accumulating empty items on the layer.
        if ( mItem && mController->isEmpty( mItem ) && !mItemId.isEmpty() )
          mLayer->removeItem( mItemId );
        mItem = nullptr;
        mItemId.clear();
        createInitialItem();
        if ( !mItem )
          return;
        if ( mStyleEditor )
          mStyleEditor->loadFromItem( mItem );
        emit cleared();
      }
      startPart( pos );
      break;
  }
}

void KadasMapToolEditAnnotationItem::canvasMoveEvent( QgsMapMouseEvent *e )
{
  if ( !mItem || !mController || !mLayer )
    return;
  if ( mIgnoreNextMoveEvent )
  {
    mIgnoreNextMoveEvent = false;
    return;
  }

  // A held button or an unfinished shape means an edit is under way, and a
  // preview would only be in the way of it.
  if ( mTooltipWidget )
  {
    if ( e->buttons() == Qt::NoButton && mDrawState != DrawState::InProgress )
      mTooltipWidget->updateForPos( e->pos() );
    else
      mTooltipWidget->clear();
  }

  KadasAnnotationItemContext ctx( mLayer, canvas()->mapSettings() );
  ctx.setModifiers( e->modifiers() );
  const QgsPointXY pos = e->mapPoint();
  QgsPointXY editPos;
  mCursorDevicePos = e->pos();
  mCursorPosValid = true;

  if ( mAllowCreate && mDrawState == DrawState::InProgress )
  {
    if ( mEditContext.isValid() )
    {
      mEditContext = KadasEditContext();
      setCursor( Qt::ArrowCursor );
      clearNumericInput();
    }
    mController->setCurrentPoint( mItem, snapAndIndicate( pos ), ctx );
    updateDrawPreview();
    refreshHandles();
    return;
  }

  // For a finished single-part item in create mode we still hit-test the item's
  // handles (so the just-placed marker can be rotated/moved). Clicking empty
  // space instead places a new marker (handled in canvasPressEvent, where an
  // invalid edit context falls through to addPoint()).

  if ( e->buttons() == Qt::LeftButton )
  {
    if ( mEditContext.isValid() )
    {
      mDragMoved = true;
      // Snap the dragged vertex itself (offset-corrected), so it lands exactly
      // on the target regardless of where on the handle the drag was grabbed.
      editPos = QgsPointXY( pos.x() - mMoveOffset.x(), pos.y() - mMoveOffset.y() );
      if ( mController->snapsWhileEditing( mEditContext ) )
        editPos = snapAndIndicate( editPos );
      else
        clearSnapIndicator();
      mController->edit( mItem, mEditContext, editPos, ctx );
      if ( mController->liveRepaintOnEdit() )
      {
        // Draw the edited item synchronously in the overlay so the drag stays
        // smooth instead of chasing the asynchronous layer repaint. Hide the
        // real item once (a single repaint) to avoid a lagging duplicate.
        if ( !mEditItemHidden )
        {
          mEditItemHidden = true;
          mItem->setEnabled( false );
          setLivePreviewEnabled( true );
          mLayer->triggerRepaint();
        }
      }
      else if ( !mEditItemHidden )
      {
        // Hide the original so the rubber band is the only preview (no ghost/duplicate).
        mEditItemHidden = true;
        mItem->setEnabled( false );
        mLayer->triggerRepaint();
      }
      updateTempRubberBand();
      refreshHandles();
    }
    else
    {
      clearSnapIndicator();
    }
  }
  else
  {
    // The handles follow the pointer: a midpoint handle only shows once the
    // pointer comes near the segment it belongs to. Only which handles show
    // changes here, so the measurement labels are reused rather than remeasured
    // on every pixel of pointer travel.
    repaintHandles();
    KadasEditContext oldContext = mEditContext;
    mEditContext = mController->getEditContext( mItem, pos, ctx );
    mEditBegun = false;
    if ( mAllowCreate && !mEditContext.isValid() )
      snapAndIndicate( pos );
    else
      clearSnapIndicator();
    if ( !mEditContext.isValid() )
    {
      setCursor( Qt::ArrowCursor );
      clearNumericInput();
    }
    else if ( !mEditContext.isSameTarget( oldContext ) )
    {
      setCursor( mEditContext.cursor );
      mMoveOffset = QgsVector( pos.x() - mEditContext.pos.x(), pos.y() - mEditContext.pos.y() );
      setupNumericInput();
    }
    else
    {
      mMoveOffset = QgsVector( pos.x() - mEditContext.pos.x(), pos.y() - mEditContext.pos.y() );
    }
  }

  if ( mInputWidget && mEditContext.isValid() )
  {
    mInputWidget->ensureFocus();
    if ( e->buttons() != Qt::LeftButton )
      editPos = QgsPointXY( pos.x() - mMoveOffset.x(), pos.y() - mMoveOffset.y() );
    KadasAttribValues values = mController->editAttribsFromPosition( mItem, mEditContext, editPos, ctx );
    for ( auto it = values.begin(), itEnd = values.end(); it != itEnd; ++it )
      mInputWidget->inputField( it.key() )->setValue( it.value() );
    mInputWidget->move( e->position().x(), e->position().y() + 20 );
    mInputWidget->show();
    if ( mInputWidget->focusedInputField() )
    {
      mInputWidget->focusedInputField()->setFocus();
      mInputWidget->focusedInputField()->selectAll();
    }
  }
}

void KadasMapToolEditAnnotationItem::canvasReleaseEvent( QgsMapMouseEvent *e )
{
  mPressedButton = Qt::NoButton;
  if ( e->button() == Qt::LeftButton && mEditContext.isValid() )
  {
    if ( !mDragMoved && mEditContext.appliesOnClick && mItem && mController && mLayer )
    {
      // A midpoint handle exists to add a vertex; clicking one without dragging
      // has to add it at the handle itself rather than silently do nothing.
      KadasAnnotationItemContext ctx( mLayer, canvas()->mapSettings() );
      ctx.setModifiers( e->modifiers() );
      beginEditOnce();
      mController->edit( mItem, mEditContext, mEditContext.pos, ctx );
    }
    if ( mEditItemHidden )
    {
      mEditItemHidden = false;
      mItem->setEnabled( true );
    }
    setLivePreviewEnabled( false );
    clearTempRubberBand();
    clearSnapIndicator();
    invalidateSnapIndex();
    if ( mLayer )
      mLayer->triggerRepaint();
    pushState();
    if ( mStyleEditor )
      mStyleEditor->loadFromItem( mItem );
  }
  // The edit is over either way: the next one captures its own state.
  mEditBegun = false;
}

void KadasMapToolEditAnnotationItem::canvasDoubleClickEvent( QgsMapMouseEvent * )
{
  if ( !mItem || !mController || !mLayer )
    return;
  KadasAnnotationItemContext ctx( mLayer, canvas()->mapSettings() );
  mController->onDoubleClick( mItem, ctx );
  mLayer->triggerRepaint();
}

void KadasMapToolEditAnnotationItem::keyPressEvent( QKeyEvent *e )
{
  if ( e->key() == Qt::Key_Escape )
  {
    if ( mAllowCreate && mDrawState == DrawState::InProgress )
    {
      clearInProgressItem();
      createInitialItem();
      if ( mItem )
      {
        if ( mStyleEditor )
          mStyleEditor->loadFromItem( mItem );
        emit cleared();
      }
    }
    else
    {
      canvas()->unsetMapTool( this );
    }
  }
  else if ( ( e->key() == Qt::Key_Return || e->key() == Qt::Key_Enter ) && mAllowCreate && mDrawState == DrawState::InProgress )
  {
    finishPart();
  }
  else if ( ( e->key() == Qt::Key_Z && e->modifiers() == Qt::ControlModifier ) || e->key() == Qt::Key_Backspace )
  {
    if ( mStateHistory )
      mStateHistory->undo();
  }
  else if ( e->key() == Qt::Key_Y && e->modifiers() == Qt::ControlModifier )
  {
    if ( mStateHistory )
      mStateHistory->redo();
  }
  else if ( e->key() == Qt::Key_Delete )
  {
    deleteItem();
  }
}

void KadasMapToolEditAnnotationItem::pushState()
{
  if ( mStateHistory && mItem )
    mStateHistory->push( new ToolState( mItem->clone(), mDrawState ) );
}

void KadasMapToolEditAnnotationItem::deleteItem()
{
  if ( !mLayer || mItemId.isEmpty() )
    return;
  mLayer->removeItem( mItemId );
  mLayer->triggerRepaint();
  clearTempRubberBand();
  mItem = nullptr;
  mItemId.clear();
  canvas()->unsetMapTool( this );
}

void KadasMapToolEditAnnotationItem::stateChanged( KadasStateHistory::ChangeType, KadasStateHistory::State *state, KadasStateHistory::State * /*prevState*/ )
{
  if ( !mLayer || mItemId.isEmpty() )
    return;
  ToolState *ts = static_cast<ToolState *>( state );
  if ( !ts || !ts->itemClone )
    return;
  QgsAnnotationItem *replacement = ts->itemClone->clone();
  mLayer->replaceItem( mItemId, replacement );
  mItem = mLayer->item( mItemId );
  mDrawState = ts->drawState;
  updateLayerSelectionLock();
  if ( mItem )
    mItem->setEnabled( mDrawState != DrawState::InProgress );
  mLayer->triggerRepaint();
  if ( mDrawState == DrawState::InProgress )
  {
    updateDrawPreview();
  }
  else
  {
    setLivePreviewEnabled( false );
    clearTempRubberBand();
  }
  mEditContext = KadasEditContext();
  clearNumericInput();
  if ( mStyleEditor )
    mStyleEditor->loadFromItem( mItem );
}

void KadasMapToolEditAnnotationItem::setupNumericInput()
{
  clearNumericInput();
  if ( !KadasSettingsTree::settingsShowNumericInput->value() )
    return;
  if ( !mEditContext.isValid() || mEditContext.attributes.isEmpty() )
    return;

  mInputWidget = new KadasFloatingInputWidget( canvas() );
  const KadasAttribDefs &attributes = mEditContext.attributes;
  for ( auto it = attributes.begin(), itEnd = attributes.end(); it != itEnd; ++it )
  {
    const KadasNumericAttribute &attribute = it.value();
    KadasFloatingInputWidgetField *attrEdit = new KadasFloatingInputWidgetField( it.key(), attribute.precision( mCanvas->mapSettings() ), attribute.min, attribute.max );
    connect( attrEdit, &KadasFloatingInputWidgetField::inputChanged, this, &KadasMapToolEditAnnotationItem::inputChanged );
    mInputWidget->addInputField( attribute.name + ":", attrEdit, attribute.suffix( mCanvas->mapSettings() ) );
  }
  mInputWidget->setFocusedInputField( mInputWidget->inputField( attributes.begin().key() ) );
}

void KadasMapToolEditAnnotationItem::clearNumericInput()
{
  delete mInputWidget;
  mInputWidget = nullptr;
}

KadasAttribValues KadasMapToolEditAnnotationItem::collectAttributeValues() const
{
  KadasAttribValues values;
  if ( !mInputWidget )
    return values;
  for ( const KadasFloatingInputWidgetField *field : mInputWidget->inputFields() )
    values.insert( field->id(), field->text().toDouble() );
  return values;
}

void KadasMapToolEditAnnotationItem::inputChanged()
{
  if ( !mItem || !mController || !mLayer || !mInputWidget )
    return;
  if ( !mEditContext.isValid() )
    return;

  KadasAnnotationItemContext ctx( mLayer, canvas()->mapSettings() );
  const KadasAttribValues values = collectAttributeValues();

  mIgnoreNextMoveEvent = true;
  const QgsPointXY newPos = mController->positionFromEditAttribs( mItem, mEditContext, values, ctx );
  mInputWidget->adjustCursorAndExtent( newPos );

  beginEditOnce();
  mController->edit( mItem, mEditContext, values, ctx );
  invalidateSnapIndex();
  mLayer->triggerRepaint();
  pushState();
  // A numeric edit can change a styled property (e.g. the rotation angle), so
  // keep the style editor's fields from going stale.
  if ( mStyleEditor )
    mStyleEditor->loadFromItem( mItem );
}

bool KadasMapToolEditAnnotationItem::eventFilter( QObject *watched, QEvent *event )
{
  if ( canvas() && watched == canvas()->viewport() && event->type() == QEvent::Leave )
  {
    // Nothing will report where the pointer is any more, so the handles that
    // only show near it stop showing rather than staying where it last was.
    mCursorPosValid = false;
    repaintHandles();
  }
  if ( watched == mBottomBar )
  {
    if ( event->type() == QEvent::Enter )
    {
      mPointerInEditor = true;
      previewTooltipForEditedItem();
    }
    else if ( event->type() == QEvent::Leave )
    {
      mPointerInEditor = false;
      if ( mTooltipWidget )
        mTooltipWidget->clear();
    }
  }
  return QgsMapTool::eventFilter( watched, event );
}

void KadasMapToolEditAnnotationItem::previewTooltipForEditedItem()
{
  if ( !mPointerInEditor || !mTooltipWidget || !mItem || !mController || !mLayer || mItemId.isEmpty() )
    return;
  // There is nothing to preview until the item has been placed. An unplaced one
  // still sits at the origin, and the preview would be clamped to a canvas edge,
  // describing a position the user never picked.
  if ( mDrawState != DrawState::Finished || mController->isEmpty( mItem ) )
  {
    mTooltipWidget->clear();
    return;
  }
  const QgsPointXY itemPos = mController->position( mItem );
  QgsPointXY mapPos = itemPos;
  if ( mLayer->crs() != canvas()->mapSettings().destinationCrs() )
  {
    try
    {
      mapPos = QgsCoordinateTransform( mLayer->crs(), canvas()->mapSettings().destinationCrs(), QgsProject::instance() ).transform( itemPos );
    }
    catch ( const QgsCsException & )
    {
      return;
    }
  }
  const QgsPointXY devicePos = canvas()->mapSettings().mapToPixel().transform( mapPos );
  mTooltipWidget->showForItem( mLayer, mItemId, QPoint( static_cast<int>( devicePos.x() ), static_cast<int>( devicePos.y() ) ) );
}

void KadasMapToolEditAnnotationItem::updateLayerSelectionLock()
{
  if ( !mLayerSelection )
    return;
  // Mid-shape the layer is not up for grabs: switching would have to throw the
  // partial geometry away, since it is expressed in the CRS of the layer it was
  // started on. Between shapes it is, and then nothing is at stake.
  mLayerSelection->setEnabled( mDrawState != DrawState::InProgress );
}

void KadasMapToolEditAnnotationItem::closeIfTargetLayerHidden()
{
  if ( !canvas() || canvas()->mapTool() != this )
    return;
  if ( mLayer )
  {
    // Ask the layer tree rather than the canvas' layer list: the bridge feeds
    // that list through a queued call, so it lags right after a layer is added.
    QgsLayerTreeLayer *node = QgsProject::instance()->layerTreeRoot()->findLayer( mLayer );
    if ( node && node->isVisible() )
      return;
  }
  else if ( mAllowCreate )
  {
    // Not drawing into anything yet: waiting for a layer to be created in the chooser.
    return;
  }
  // Once the layer is no longer shown there is nothing left to edit on screen:
  // the item is invisible, the edit handles float over nothing, and picking
  // already skips hidden layers, so the item could not even be reselected.
  // Hiding the layer (or removing it) therefore ends the session.
  canvas()->unsetMapTool( this );
}

void KadasMapToolEditAnnotationItem::targetLayerPropertyChanged( const QString &key )
{
  if ( key != KadasLayerUtils::lockedPropertyKey() || !canvas() || canvas()->mapTool() != this )
    return;
  if ( !KadasLayerUtils::isLocked( mLayer ) )
    return;
  if ( mAllowCreate )
  {
    // The chooser drops the layer from its list and moves on to another, but
    // the shape under way must not wait for that to stop drawing into it.
    setTargetLayer( nullptr );
  }
  else
  {
    emit messageEmitted( KadasLayerUtils::lockedMessage( mLayer ) );
    canvas()->unsetMapTool( this );
  }
}

void KadasMapToolEditAnnotationItem::setupLayerSelection()
{
  if ( !mBottomBar || !mController )
    return;

  KadasAnnotationItemController *controller = mController;
  auto filter = [controller]( QgsMapLayer *layer ) { return controller->supportsLayer( qobject_cast<QgsAnnotationLayer *>( layer ) ) && !KadasLayerUtils::isLocked( layer ); };
  auto creator = [controller]( const QString &name ) -> QgsMapLayer * { return KadasAnnotationLayerHelpers::createLayer( name, controller->preferredLayerCrs() ); };

  // No legend view to hand over: kadas/gui has no handle on the main window.
  // The widget falls back to the project's layer tree for what it needs.
  mLayerSelection = new KadasLayerSelectionWidget( canvas(), nullptr, filter, creator );
  // The side panel labels the row itself.
  mLayerSelection->setLabel( QString() );

  if ( !mAllowCreate )
  {
    // Editing an existing item: the layer it sits on is worth showing, but it
    // is not a choice - moving an item between layers is not what this tool
    // does, and the CRS it is stored in belongs to its layer.
    mLayerSelection->setReadOnly( true );
    mLayerSelection->setSelectedLayer( mLayer );
  }
  else
  {
    // Without a layer of its own - the one it was handed is locked - the tool
    // takes the chooser's default, made current and visible like any choice.
    mLayerSelection->setSelectedLayer( mLayer ? mLayer.data() : mLayerSelection->getSelectedLayer() );
    // The layer the tool was handed may not be on offer (removed from the
    // project, wrong CRS for this item type): follow what the chooser settled on.
    if ( QgsAnnotationLayer *selected = qobject_cast<QgsAnnotationLayer *>( mLayerSelection->getSelectedLayer() ) )
    {
      setTargetLayer( selected );
    }
    connect( mLayerSelection, &KadasLayerSelectionWidget::selectedLayerChanged, this, [this]( QgsMapLayer *layer ) { setTargetLayer( qobject_cast<QgsAnnotationLayer *>( layer ) ); } );
    updateLayerSelectionLock();
  }

  mBottomBar->addRow( tr( "Layer" ), mLayerSelection );
}

void KadasMapToolEditAnnotationItem::setTargetLayer( QgsAnnotationLayer *layer )
{
  if ( !mAllowCreate || layer == mLayer )
    return;

  // The chooser is locked while a shape is being drawn, so the item at this
  // point is mostly either the untouched placeholder for the next one - which
  // just moves along with the choice - or one the user already finished, which
  // stays on the layer it was drawn into. Nothing has to be transformed either
  // way. A shape still being drawn only gets here when its layer is locked or
  // removed under it, and is dropped like an item left empty (a text item with
  // no text, say), which is litter rather than content. A removed layer took
  // its items along, so mItem is not to be looked at then.
  if ( mItem && ( mDrawState != DrawState::Finished || ( mLayer && mController && mController->isEmpty( mItem ) ) ) )
  {
    clearInProgressItem();
  }
  if ( mLayer )
  {
    disconnect( mLayer.data(), &QgsMapLayer::repaintRequested, this, &KadasMapToolEditAnnotationItem::refreshHandles );
    disconnect( mLayer.data(), &QgsMapLayer::customPropertyChanged, this, &KadasMapToolEditAnnotationItem::targetLayerPropertyChanged );
  }

  mItem = nullptr;
  mItemId.clear();
  mDrawState = DrawState::Empty;
  updateLayerSelectionLock();
  mLayer = layer;
  if ( mLayer )
  {
    connect( mLayer.data(), &QgsMapLayer::repaintRequested, this, &KadasMapToolEditAnnotationItem::refreshHandles, Qt::UniqueConnection );
    connect( mLayer.data(), &QgsMapLayer::customPropertyChanged, this, &KadasMapToolEditAnnotationItem::targetLayerPropertyChanged, Qt::UniqueConnection );
  }

  // The recorded states belong to items on the previous layer, so replaying
  // them onto the fresh item would resurrect them in the wrong place.
  if ( mStateHistory )
  {
    mStateHistory->clear();
  }

  // From here on this is the same restart as moving on to the next item on the
  // same layer; see the DrawState::Finished branch of addPoint().
  createInitialItem();
  if ( mItem )
  {
    if ( mStateHistory )
      mStateHistory->push( new ToolState( mItem->clone(), mDrawState ) );
    if ( mStyleEditor )
      mStyleEditor->loadFromItem( mItem );
    emit cleared();
  }
  // Not covered by the repaint above: a createInitialItem() that bailed out
  // leaves the handles of the previous item on screen.
  refreshHandles();
  emit targetLayerChanged( mLayer );
}

void KadasMapToolEditAnnotationItem::setupStyleEditor()
{
  if ( !mController )
    return;
  mStyleEditor = mController->createStyleEditor( mBottomBar );
  if ( !mStyleEditor )
    return;
  mStyleEditor->loadFromItem( mItem );
  mBottomBar->addRow( mStyleEditor );

  connect( mStyleEditor, &KadasAnnotationStyleEditor::previewChanged, this, [this] {
    QgsAnnotationItem *item = mLayer ? mLayer->item( mItemId ) : nullptr;
    if ( !item )
      return;
    mItem = item;
    mStyleEditor->applyToItem( item );
    mLayer->triggerRepaint();
    if ( mTempRubberBand )
      updateTempRubberBand();
    previewTooltipForEditedItem();
  } );

  connect( mStyleEditor, &KadasAnnotationStyleEditor::committed, this, [this] {
    QgsAnnotationItem *item = mLayer ? mLayer->item( mItemId ) : nullptr;
    if ( !item )
      return;
    mItem = item;
    mStyleEditor->applyToItem( item );
    mLayer->triggerRepaint();
    if ( mTempRubberBand )
      updateTempRubberBand();
    if ( mController )
      mController->persistStyle( item );
    previewTooltipForEditedItem();
    pushState();
    emit stylePersisted();
  } );

  connect( mStyleEditor, &KadasAnnotationStyleEditor::externalEditRequested, this, [this] {
    QgsAnnotationItem *item = mLayer ? mLayer->item( mItemId ) : nullptr;
    if ( !item || !mController )
      return;
    mItem = item;
    KadasAnnotationItemContext ctx( mLayer, canvas()->mapSettings() );
    mController->onDoubleClick( mItem, ctx );
    mLayer->triggerRepaint();
    mStyleEditor->loadFromItem( mItem );
    refreshHandles();
    pushState();
  } );
}

void KadasMapToolEditAnnotationItem::refreshStyleEditor()
{
  if ( mStyleEditor && mItem )
    mStyleEditor->loadFromItem( mItem );
}

void KadasMapToolEditAnnotationItem::createInitialItem()
{
  if ( !mLayer || !mController )
    return;
  QgsAnnotationItem *fresh = mItemFactory ? mItemFactory() : mController->createItem();
  if ( !fresh )
    return;
  mController->applyPersistedStyle( fresh );
  mItemId = mLayer->addItem( fresh );
  mItem = mLayer->item( mItemId );
  mDrawState = DrawState::Empty;
  updateLayerSelectionLock();
  mLayer->triggerRepaint();
}

void KadasMapToolEditAnnotationItem::clearInProgressItem()
{
  if ( mLayer && !mItemId.isEmpty() )
  {
    mLayer->removeItem( mItemId );
    mLayer->triggerRepaint();
  }
  setLivePreviewEnabled( false );
  clearTempRubberBand();
  mItem = nullptr;
  mItemId.clear();
  mDrawState = DrawState::Empty;
  updateLayerSelectionLock();
}

void KadasMapToolEditAnnotationItem::startPart( const QgsPointXY &pos )
{
  if ( !mItem || !mController || !mLayer )
    return;
  KadasAnnotationItemContext ctx( mLayer, canvas()->mapSettings() );
  if ( !mController->startPart( mItem, pos, ctx ) )
  {
    finishPart();
  }
  else
  {
    mDrawState = DrawState::InProgress;
    updateLayerSelectionLock();
    mItem->setEnabled( false );
    mLayer->triggerRepaint();
    updateDrawPreview();
    pushState();
  }
}

void KadasMapToolEditAnnotationItem::finishPart()
{
  if ( !mItem || !mController || !mLayer )
    return;
  mController->endPart( mItem );
  mDrawState = DrawState::Finished;
  updateLayerSelectionLock();
  mItem->setEnabled( true );
  invalidateSnapIndex();
  setLivePreviewEnabled( false );
  clearTempRubberBand();
  mLayer->triggerRepaint();
  pushState();
  emit partFinished();
}

KadasMapToolEditAnnotationItem::PickedItem KadasMapToolEditAnnotationItem::pickItemAt( const QgsPointXY &mapPos ) const
{
  PickedItem result;
  if ( !canvas() )
    return result;
  QgsRenderContext rc = QgsRenderContext::fromMapSettings( canvas()->mapSettings() );
  double radiusmm = QgsSettings().value( QStringLiteral( "/Map/searchRadiusMM" ), Qgis::DEFAULT_SEARCH_RADIUS_MM ).toDouble();
  if ( radiusmm <= 0 )
    radiusmm = Qgis::DEFAULT_SEARCH_RADIUS_MM;
  const double radiusmu = radiusmm * rc.scaleFactor() * rc.mapToPixel().mapUnitsPerPixel();
  const QgsRectangle mapBounds( mapPos.x() - radiusmu, mapPos.y() - radiusmu, mapPos.x() + radiusmu, mapPos.y() + radiusmu );

  QList<KadasFeaturePicker::AnnotationPickCandidate> precise;
  QList<KadasFeaturePicker::AnnotationPickCandidate> fallback;

  const auto layers = canvas()->layers();
  for ( QgsMapLayer *ml : layers )
  {
    QgsAnnotationLayer *al = qobject_cast<QgsAnnotationLayer *>( ml );
    if ( !al )
      continue;
    if ( KadasAnnotationLayerHelpers::isParametricLayer( al ) )
      continue;
    // Whatever is picked here gets edited or restacked, neither of which a locked layer allows.
    if ( KadasLayerUtils::isLocked( al ) )
      continue;
    const QgsRectangle layerBounds = canvas()->mapSettings().mapToLayerCoordinates( al, mapBounds );
    QgsFeedback feedback;
    const QStringList hits = al->itemsInBounds( layerBounds, rc, &feedback );
    if ( hits.isEmpty() )
      continue;
    KadasAnnotationItemContext ctx( al, canvas()->mapSettings() );
    for ( const QString &id : hits )
    {
      QgsAnnotationItem *cand = al->item( id );
      if ( !cand )
        continue;
      const QgsRectangle bb = cand->boundingBox();
      KadasFeaturePicker::AnnotationPickCandidate c;
      c.layer = al;
      c.itemId = id;
      c.zIndex = cand->zIndex();
      c.bboxArea = bb.width() * bb.height();

      KadasAnnotationItemController *cc = KadasAnnotationControllerRegistry::instance()->controllerFor( cand->type() );
      if ( cc )
      {
        const KadasEditContext ec = cc->getEditContext( cand, mapPos, ctx );
        if ( !ec.isValid() )
          continue;
        c.precision = ec.precision;
        precise.append( c );
      }
      else
      {
        c.precision = KadasEditContext::HitPrecision::Body;
        fallback.append( c );
      }
    }
  }

  const QList<KadasFeaturePicker::AnnotationPickCandidate> &list = !precise.isEmpty() ? precise : fallback;
  const int bestIdx = KadasFeaturePicker::rankAnnotationCandidates( list );
  if ( bestIdx >= 0 )
  {
    result.layer = list[bestIdx].layer;
    result.itemId = list[bestIdx].itemId;
  }
  return result;
}

void KadasMapToolEditAnnotationItem::switchToItem( QgsAnnotationLayer *layer, const QString &itemId )
{
  if ( !canvas() || !layer || itemId.isEmpty() )
    return;
  canvas()->setMapTool( new KadasMapToolEditAnnotationItem( canvas(), layer, itemId ) );
}

void KadasMapToolEditAnnotationItem::showContextMenu( QgsAnnotationLayer *layer, const QString &itemId, const QgsPointXY &mapPos, const QPoint &globalPos )
{
  if ( !layer )
    return;
  QgsAnnotationItem *target = layer->item( itemId );
  if ( !target )
    return;

  const QMap<QString, QgsAnnotationItem *> all = layer->items();
  QList<int> zs;
  zs.reserve( all.size() );
  for ( auto it = all.constBegin(), itEnd = all.constEnd(); it != itEnd; ++it )
    zs.append( it.value()->zIndex() );
  if ( zs.isEmpty() )
    return;
  std::sort( zs.begin(), zs.end() );
  const int curZ = target->zIndex();
  const int minZ = zs.first();
  const int maxZ = zs.last();

  int nextHigher = curZ;
  bool hasHigher = false;
  for ( int z : zs )
  {
    if ( z > curZ )
    {
      nextHigher = z;
      hasHigher = true;
      break;
    }
  }
  int nextLower = curZ;
  bool hasLower = false;
  for ( int i = zs.size() - 1; i >= 0; --i )
  {
    if ( zs[i] < curZ )
    {
      nextLower = zs[i];
      hasLower = true;
      break;
    }
  }

  QMenu menu;
  QAction *toFront = menu.addAction( tr( "Bring to Front" ) );
  QAction *forward = menu.addAction( tr( "Bring Forward" ) );
  QAction *backward = menu.addAction( tr( "Send Backward" ) );
  QAction *toBack = menu.addAction( tr( "Send to Back" ) );
  toFront->setEnabled( curZ < maxZ );
  forward->setEnabled( hasHigher );
  backward->setEnabled( hasLower );
  toBack->setEnabled( curZ > minZ );

  if ( mController && target == mItem )
  {
    KadasAnnotationItemContext ctx( layer, canvas()->mapSettings() );
    menu.addSeparator();
    mController->populateContextMenu( target, &menu, mEditContext, mapPos, ctx );
  }

  QAction *chosen = menu.exec( globalPos );
  if ( !chosen )
    return;

  if ( chosen != toFront && chosen != toBack && chosen != forward && chosen != backward )
  {
    // A controller action (e.g. "Reset rotation", "Symbol editor...") has already
    // mutated the item: show the new state and record it.
    if ( target == mItem )
    {
      if ( mStyleEditor )
        mStyleEditor->loadFromItem( mItem );
      refreshHandles();
    }
    layer->triggerRepaint();
    if ( layer == mLayer.data() && itemId == mItemId )
      pushState();
    return;
  }

  int newZ = curZ;
  if ( chosen == toFront )
    newZ = maxZ + 1;
  else if ( chosen == toBack )
    newZ = minZ - 1;
  else if ( chosen == forward )
    newZ = nextHigher + 1;
  else if ( chosen == backward )
    newZ = nextLower - 1;
  if ( newZ == curZ )
    return;

  target->setZIndex( newZ );
  layer->triggerRepaint();
  if ( layer == mLayer.data() && itemId == mItemId )
    pushState();
}

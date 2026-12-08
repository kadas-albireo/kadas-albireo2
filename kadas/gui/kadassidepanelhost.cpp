/***************************************************************************
    kadassidepanelhost.cpp
    ----------------------
    copyright            : (C) 2026 by OPENGIS.ch
    email                : info@opengis.ch
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QMainWindow>
#include <QMouseEvent>
#include <QResizeEvent>
#include <QTimer>
#include <QVBoxLayout>

#include <qgis/qgsmapcanvas.h>

#include "kadas/gui/kadassidepanelhost.h"

QString KadasSidePanelHost::objectNameForEdge( Edge edge )
{
  return edge == Edge::Left ? QStringLiteral( "KadasSidePanelHostLeft" ) : QStringLiteral( "KadasSidePanelHostRight" );
}

KadasSidePanelHost::KadasSidePanelHost( Edge edge, QWidget *parent )
  : QgsDockWidget( parent )
  , mEdge( edge )
{
  setObjectName( objectNameForEdge( edge ) );
  // Auto width from the panel size hint, full canvas height.
  setSizePolicy( QSizePolicy::Maximum, QSizePolicy::Expanding );

  setFeatures( QDockWidget::NoDockWidgetFeatures );

  // Even without features, a dock keeps an (empty) title bar that pushes the
  // panel below the top of the map canvas. Replace it with a zero-height
  // widget; the empty layout gives it a valid 0x0 size hint.
  QWidget *titleBar = new QWidget( this );
  QHBoxLayout *titleBarLayout = new QHBoxLayout( titleBar );
  titleBarLayout->setContentsMargins( 0, 0, 0, 0 );
  setTitleBarWidget( titleBar );

  setObjectName( edge == Edge::Left ? QStringLiteral( "KadasSidePanelHostLeft" ) : QStringLiteral( "KadasSidePanelHostRight" ) );

  QWidget *content = new QWidget( this );

  mLayout = new QVBoxLayout( content );
  mLayout->setContentsMargins( 4, 4, 4, 4 );
  mLayout->setSpacing( 4 );

  setWidget( content );

  // Hidden until a panel is added; collapses to zero width when empty.
  hide();

  watchMainWindow();
}

bool KadasSidePanelHost::event( QEvent *event )
{
  // addDockWidget() reparents the host into the main window.
  if ( event->type() == QEvent::ParentChange )
    watchMainWindow();
  return QgsDockWidget::event( event );
}

void KadasSidePanelHost::watchMainWindow()
{
  QMainWindow *mainWindow = qobject_cast<QMainWindow *>( parentWidget() );
  if ( mainWindow == mMainWindow )
    return;
  if ( mMainWindow )
    mMainWindow->removeEventFilter( this );
  mMainWindow = mainWindow;
  mSeparatorDrag = false;
  // The dock separators are painted and dragged by the main window itself.
  if ( mMainWindow )
    mMainWindow->installEventFilter( this );
}

void KadasSidePanelHost::setMapCanvas( QgsMapCanvas *canvas )
{
  if ( mCanvas )
    mCanvas->removeEventFilter( this );
  mCanvas = canvas;
  if ( mCanvas )
  {
    // Watch the canvas so every reflow-driven resize that follows a panel
    // toggle can be re-anchored, not just the first one.
    mCanvas->installEventFilter( this );

    if ( !mSettleTimer )
    {
      // The toggle triggers a short burst of resizes as the layout settles;
      // each one restarts this timer. A zero interval coalesces the burst yet
      // thaws on the very next event-loop turn after the last resize, so the
      // canvas is never left frozen long enough to show a stale/blank strip
      // when a narrower panel grows the canvas.
      mSettleTimer = new QTimer( this );
      mSettleTimer->setSingleShot( true );
      mSettleTimer->setInterval( 0 );
      connect( mSettleTimer, &QTimer::timeout, this, &KadasSidePanelHost::finishCanvasAnchor );
    }
  }
}

void KadasSidePanelHost::addPanel( QWidget *panel )
{
  if ( !panel )
    return;
  // Capture the pre-reflow state and freeze before touching the layout, then
  // defer the visibility/reflow to the next event-loop turn (see
  // scheduleReflow): switching tools destroys one panel and creates another,
  // so coalescing both into a single reflow avoids the host momentarily
  // emptying and the canvas flashing to full width and back.
  scheduleReflow();
  // The host owns its panels. addWidget() would reparent too, but be explicit
  // about it since panels are created without a parent.
  panel->setParent( this );
  // Panels expand vertically to fill the host, so simply append them.
  mLayout->addWidget( panel );
  updateVisibility();
}

void KadasSidePanelHost::removePanel( QWidget *panel )
{
  if ( !panel )
    return;
  scheduleReflow();
  mLayout->removeWidget( panel );
  updateVisibility();
}

void KadasSidePanelHost::beginPanelResize()
{
  if ( !mCanvas || mResizeOverlay )
    return;

  mResizeAnchor = captureCanvasAnchor();
  // No rendering while dragging: freeze the canvas and cover it with a
  // snapshot pinned to the anchored edge, so the map appears fixed while the
  // panel edge slides over (or away from) it.
  mCanvas->freeze( true );
  // Snapshot and cover only the viewport: the widgets laid over the canvas
  // (zoom buttons, elevation slider, ...) are its siblings, so they stay on
  // top and keep following the canvas edge while dragging.
  mResizeSnapshot = mCanvas->viewport()->grab();
  mResizeOverlay = new QLabel( mCanvas->viewport() );
  mResizeOverlay->setAlignment( ( mEdge == Edge::Left ? Qt::AlignRight : Qt::AlignLeft ) | Qt::AlignTop );
  // Fill the strip uncovered when the panel shrinks with the canvas
  // background instead of leaving stale pixels.
  mResizeOverlay->setAutoFillBackground( true );
  QPalette pal = mResizeOverlay->palette();
  pal.setColor( QPalette::Window, mCanvas->canvasColor() );
  mResizeOverlay->setPalette( pal );
  updateResizeOverlay();
  mResizeOverlay->show();
}

void KadasSidePanelHost::updateResizeOverlay()
{
  if ( !mResizeOverlay || !mCanvas )
    return;

  // The canvas' resize event reaches the event filter before the viewport is
  // resized, so take the new viewport size from the canvas' contents rect.
  const QSize viewportSize = mCanvas->contentsRect().size();
  mResizeOverlay->setGeometry( QRect( QPoint( 0, 0 ), viewportSize ) );

  // QLabel anchors an overflowing pixmap to its left edge regardless of the
  // alignment, so crop the side hidden behind the growing panel ourselves to
  // keep the visible part pinned to the anchored edge.
  QPixmap pixmap = mResizeSnapshot;
  const qreal dpr = pixmap.devicePixelRatio();
  const int availableWidth = qRound( viewportSize.width() * dpr );
  if ( availableWidth < pixmap.width() )
  {
    const int x = mEdge == Edge::Left ? pixmap.width() - availableWidth : 0;
    pixmap = pixmap.copy( x, 0, availableWidth, pixmap.height() );
    pixmap.setDevicePixelRatio( dpr );
  }
  mResizeOverlay->setPixmap( pixmap );
}

void KadasSidePanelHost::endPanelResize()
{
  if ( !mResizeOverlay )
    return;

  delete mResizeOverlay;
  mResizeOverlay = nullptr;
  mResizeSnapshot = QPixmap();

  // A resize driven by code (e.g. toggling the catalog column, which sets a
  // new panel width) leaves the geometry change pending, so flush it before
  // measuring -- see applyPendingLayout().
  applyPendingLayout();

  // Re-anchor the extent at the final width, then render once.
  armCanvasAnchor( mResizeAnchor );
  mResizeAnchor = CanvasAnchor();
  if ( !mArmedAnchor.valid && mCanvas )
  {
    // No valid anchor was captured; just thaw.
    mCanvas->freeze( false );
    mCanvas->refresh();
  }
}

void KadasSidePanelHost::scheduleReflow()
{
  if ( mReflowPending )
    return; // Anchor already captured before this burst's first layout change.
  mReflowPending = true;
  // Capture the anchor before any layout change so a remove+add in the same
  // turn is measured against the original, settled extent.
  mPendingAnchor = captureCanvasAnchor();
  if ( mPendingAnchor.valid && mCanvas )
    mCanvas->freeze( true );
  QMetaObject::invokeMethod( this, &KadasSidePanelHost::reconcileReflow, Qt::QueuedConnection );
}

void KadasSidePanelHost::reconcileReflow()
{
  mReflowPending = false;
  // The layout now holds the final set of panels for this burst; toggle
  // visibility once and re-anchor against the captured extent.
  updateVisibility();

  applyPendingLayout();

  armCanvasAnchor( mPendingAnchor );
  mPendingAnchor = CanvasAnchor();
}

void KadasSidePanelHost::applyPendingLayout()
{
  // Apply the pending geometry synchronously so the canvas resize happens now,
  // while the canvas is frozen and the anchor is still armed, rather than on a
  // later event-loop turn. If it were left deferred, the settle timer could
  // thaw and disarm before the resize arrived, leaving QGIS' own resize
  // handling as the last word -- and that keeps the extent, not the scale, so
  // the map zooms out by the width ratio every time the canvas narrows.

  // The caller re-anchors once the layout is applied, so resizeEvent() must not
  // treat the resulting width change as an external one.
  mApplyingLayout = true;

  // Qt posts the layout request for a geometry change deeper in the panel (a
  // new panel width) to whichever ancestor owns the top-level layout, which is
  // not necessarily our direct parent: deliver the posted requests first.
  QCoreApplication::sendPostedEvents( nullptr, QEvent::LayoutRequest );

  // A panel added or removed changes what our parent's layout computes, and
  // that is not covered by a posted request: re-run it explicitly.

  if ( QWidget *parent = parentWidget() )
  {
    if ( QLayout *parentLayout = parent->layout() )
    {
      parentLayout->invalidate();
      parentLayout->activate();
    }
  }

  mApplyingLayout = false;
}

void KadasSidePanelHost::updateVisibility()
{
  // Visible as soon as at least one panel is present.
  setVisible( mLayout->count() > 0 );
}

KadasSidePanelHost::CanvasAnchor KadasSidePanelHost::captureCanvasAnchor() const
{
  CanvasAnchor anchor;
  if ( !mCanvas )
    return anchor;

  const QgsRectangle extent = mCanvas->extent();
  const double mapUnitsPerPixel = mCanvas->mapUnitsPerPixel();
  if ( extent.isEmpty() || mapUnitsPerPixel <= 0.0 )
    return anchor;

  anchor.valid = true;
  anchor.mapUnitsPerPixel = mapUnitsPerPixel;
  anchor.top = extent.yMaximum();
  anchor.bottom = extent.yMinimum();
  // A right-edge panel grows/shrinks the canvas from the right, so the left
  // edge stays put; a left-edge panel anchors the right edge instead.
  anchor.anchorLeft = mEdge == Edge::Right;
  anchor.anchorX = anchor.anchorLeft ? extent.xMinimum() : extent.xMaximum();
  return anchor;
}

void KadasSidePanelHost::armCanvasAnchor( const CanvasAnchor &anchor )
{
  if ( !anchor.valid || !mCanvas )
    return;

  // Freeze rendering for the whole reflow burst so the user never sees the
  // intermediate, rescaled extent, and re-anchor on each resize until it
  // settles (see eventFilter / finishCanvasAnchor). The canvas is already
  // frozen by scheduleReflow.
  mArmedAnchor = anchor;

  // The layout was already applied synchronously in reconcileReflow, so the
  // canvas is at its final size: re-anchor *now*, before the settle timer can
  // run. applyArmedAnchor() starts the timer at its end, so the thaw can never
  // be scheduled ahead of the first anchoring -- a race that previously left
  // the map at the extent QGIS recentred on resize (a visible shift, most
  // often when closing a panel right after switching to a differently sized
  // one). The eventFilter still catches any straggler resize while armed.
  applyArmedAnchor();
}

bool KadasSidePanelHost::eventFilter( QObject *watched, QEvent *event )
{
  if ( watched == mCanvas && event->type() == QEvent::Resize )
  {
    if ( mResizeOverlay )
    {
      // Track the canvas while the drag resizes it; the snapshot is re-cropped
      // so it stays pinned to the anchored edge.
      updateResizeOverlay();
    }
    else if ( mArmedAnchor.valid && !mApplying )
    {
      // Re-anchor after QGIS has handled the resize and updated the output size.
      // Hold the thaw until then: the dock can keep growing over several layout
      // passes, and a settle timer firing first would disarm the anchor and
      // leave the map at the extent QGIS kept, i.e. zoomed out.
      mSettleTimer->stop();
      QMetaObject::invokeMethod( this, &KadasSidePanelHost::applyArmedAnchor, Qt::QueuedConnection );
    }
  }
  else if ( mMainWindow && watched == mMainWindow )
  {
    // Same test QMainWindow uses to start a separator move. The snapshot only
    // starts once the drag actually resizes this host (see resizeEvent).
    if ( event->type() == QEvent::MouseButtonPress )
    {
      QMouseEvent *mouseEvent = static_cast<QMouseEvent *>( event );
      if ( mouseEvent->button() == Qt::LeftButton && mMainWindow->isSeparator( mouseEvent->position().toPoint() ) )
        mSeparatorDrag = true;
    }
    else if ( event->type() == QEvent::MouseButtonRelease && mSeparatorDrag && static_cast<QMouseEvent *>( event )->button() == Qt::LeftButton )
    {
      mSeparatorDrag = false;
      endPanelResize();
    }
  }
  return QWidget::eventFilter( watched, event );
}

void KadasSidePanelHost::applyArmedAnchor()
{
  if ( !mArmedAnchor.valid || !mCanvas )
    return;

  const QSize outputSize = mCanvas->mapSettings().outputSize();
  if ( outputSize.isEmpty() )
  {
    // Nothing to anchor against, but the settle timer may be stopped: thaw.
    mSettleTimer->start();
    return;
  }

  // Keep the scale and the anchored edge fixed; the vertical extent is
  // unchanged because the panel only affects the canvas width.
  const double widthMu = outputSize.width() * mArmedAnchor.mapUnitsPerPixel;
  double xMin;
  double xMax;
  if ( mArmedAnchor.anchorLeft )
  {
    xMin = mArmedAnchor.anchorX;
    xMax = mArmedAnchor.anchorX + widthMu;
  }
  else
  {
    xMax = mArmedAnchor.anchorX;
    xMin = mArmedAnchor.anchorX - widthMu;
  }

  mApplying = true;
  mCanvas->setExtent( QgsRectangle( xMin, mArmedAnchor.bottom, xMax, mArmedAnchor.top ) );
  mApplying = false;

  // Keep the canvas frozen until the resizes stop; restart the settle timer so
  // a later reflow in the same burst is still corrected.
  mSettleTimer->start();
}

void KadasSidePanelHost::finishCanvasAnchor()
{
  mArmedAnchor.valid = false;
  if ( mCanvas )
  {
    mCanvas->freeze( false );
    mCanvas->refresh();
  }
}

void KadasSidePanelHost::resizeEvent( QResizeEvent *event )
{
  QgsDockWidget::resizeEvent( event );

  // Only a width change moves the canvas edge. One caused by our own reflow
  // (panel added or removed, begin/endPanelResize) is re-anchored by its caller.
  // A hidden host takes no space. Until first shown it also holds the pending
  // resize Qt gives every widget; grab() delivers it but clears the flag only
  // once the event returns, so a grab() started from here recurses forever.
  if ( mApplyingLayout || !isVisible() || event->size().width() == event->oldSize().width() )
    return;

  if ( mSeparatorDrag )
  {
    if ( QGuiApplication::mouseButtons() & Qt::LeftButton )
    {
      // The user drags the separator: show the snapshot until the button is
      // released (see eventFilter).
      beginPanelResize();
      return;
    }
    // The release never reached the main window.
    mSeparatorDrag = false;
    endPanelResize();
  }

  // Any other width change, e.g. a panel whose minimum width grows past the
  // dock width, reflows the canvas too. Keep its scale and anchored edge, but
  // without the snapshot, which would hide the live map and swallow input.
  anchorCanvasForResize();
}

void KadasSidePanelHost::anchorCanvasForResize()
{
  // Skip when a toggle, a drag or a previous resize already manages the canvas.
  if ( !mCanvas || mResizeOverlay || mReflowPending || mArmedAnchor.valid )
    return;

  // QMainWindow lays out the dock areas before the central widget, so the
  // canvas still has its previous size and extent here.
  const CanvasAnchor anchor = captureCanvasAnchor();
  if ( !anchor.valid )
    return;
  mArmedAnchor = anchor;
  mCanvas->freeze( true );
  // The canvas resize that follows queues a re-anchor (see eventFilter). Queue
  // one here as well, so the canvas is thawed even if its width did not change.
  QMetaObject::invokeMethod( this, &KadasSidePanelHost::applyArmedAnchor, Qt::QueuedConnection );
}

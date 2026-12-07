/***************************************************************************
    kadasmaptooleditannotationitem.h
    --------------------------------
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

#ifndef KADASMAPTOOLEDITANNOTATIONITEM_H
#define KADASMAPTOOLEDITANNOTATIONITEM_H

#include <QPoint>
#include <QPointer>
#include <QString>
#include <functional>

#include <qgis/qgsmaptool.h>
#include <qgis/qgsvector.h>

#include "kadas/core/kadasstatehistory.h"
#include "kadas/gui/kadas_gui.h"
#include "kadas/gui/kadasattributetypes.h"
#include "kadas/gui/kadassnapping.h"

class KadasAnnotationItemController;
class KadasAnnotationStyleEditor;
class KadasLayerSelectionWidget;
class KadasMapItemTooltip;
class KadasSidePanel;
class KadasFloatingInputWidget;
class QBoxLayout;
class QgsAnnotationItem;
class QgsAnnotationLayer;
class QgsRubberBand;
class QgsSnapIndicator;

/**
 * \ingroup gui
 * \brief Map tool to create/edit a \c QgsAnnotationItem on a \c QgsAnnotationLayer via a \c KadasAnnotationItemController.
 */
class KADAS_GUI_EXPORT KadasMapToolEditAnnotationItem : public QgsMapTool
{
    Q_OBJECT
  public:
    //! Edit an existing annotation item in place.
    KadasMapToolEditAnnotationItem( QgsMapCanvas *canvas, QgsAnnotationLayer *layer, const QString &itemId );
    //! Create a new annotation item via \a controller, then keep editing it.
    KadasMapToolEditAnnotationItem( QgsMapCanvas *canvas, KadasAnnotationItemController *controller, QgsAnnotationLayer *layer );
    ~KadasMapToolEditAnnotationItem() override;

    void activate() override;
    void deactivate() override;

    void canvasPressEvent( QgsMapMouseEvent *e ) override;
    void canvasMoveEvent( QgsMapMouseEvent *e ) override;
    void canvasReleaseEvent( QgsMapMouseEvent *e ) override;
    void canvasDoubleClickEvent( QgsMapMouseEvent *e ) override;
    void keyPressEvent( QKeyEvent *e ) override;

    //! Create-mode: when true, finalized parts accumulate on the same item; default false.
    void setMultipart( bool multipart ) { mMultipart = multipart; }

    //! Create-mode: overrides the controller's createItem() factory.
    void setItemFactory( std::function<QgsAnnotationItem *()> factory ) SIP_SKIP { mItemFactory = std::move( factory ); }

    //! Inserts a custom widget into the bottom-bar top row; call before \c activate(), ownership transfers.
    void setExtraTopWidget( QWidget *widget SIP_TRANSFER ) { mExtraTopWidget = widget; }

    //! The annotation item the tool is currently driving (may be null).
    QgsAnnotationItem *currentItem() const { return mItem; }

    //! Create-mode: place a vertex at \a pos as if left-clicked; no-op in edit mode.
    void addPoint( const QgsPointXY &pos );

    //! Reloads the editor panel from the current item, after something outside the tool changed it.
    void refreshStyleEditor();

  public slots:
    /**
     * Create-mode: redirects subsequent items to \a layer. An item that is not a
     * finished annotation yet is discarded rather than carried over, since it
     * lives in the CRS of the layer it was started on. A null \a layer leaves
     * the tool with nothing to draw into until another layer is set.
     */
    void setTargetLayer( QgsAnnotationLayer *layer );

  signals:
    //! Create-mode: emitted after setTargetLayer() switched to another layer, possibly none.
    void targetLayerChanged( QgsAnnotationLayer *layer );
    //! Create-mode: emitted whenever a part is finalized.
    void partFinished();
    //! Create-mode: emitted after a fresh item replaces the previous one.
    void cleared();
    //! Emitted after a committed style edit has been persisted to settings.
    void stylePersisted();

  protected:
    bool eventFilter( QObject *watched, QEvent *event ) override;

  private:
    enum class DrawState
    {
      Empty,
      InProgress,
      Finished,
    };

    struct ToolState;

    KadasAnnotationItemController *mController = nullptr;
    // mLayer owns the annotation item; mItemId is the authoritative, stable
    // reference to it. mItem is a non-owning cache of mLayer->item( mItemId )
    // and must be re-resolved from the layer after any structural change
    // (replaceItem/addItem/removeItem). It may dangle if the item is removed
    // outside the tool, so it is cleared to nullptr whenever that can happen.
    QPointer<QgsAnnotationLayer> mLayer;
    QString mItemId;
    QgsAnnotationItem *mItem = nullptr;

    bool mAllowCreate = false;
    bool mMultipart = false;
    DrawState mDrawState = DrawState::Finished;
    std::function<QgsAnnotationItem *()> mItemFactory;
    QPointer<QWidget> mExtraTopWidget;

    KadasEditContext mEditContext;
    //! TRUE once beginEdit() has run for mEditContext, so a controller captures what it freezes for an edit exactly once per edit.
    bool mEditBegun = false;
    //! Hands mEditContext to the controller as the edit that is about to run, at most once per edit.
    void beginEditOnce();
    //! TRUE while the pointer is over the editor panel, where the map tooltip previews the edit.
    bool mPointerInEditor = false;
    //! Shows the edited item's tooltip beside it, for as long as the pointer is in the editor.
    void previewTooltipForEditedItem();

    //! Non-interactive preview of the hovered item's tooltip; alive only while the tool is.
    KadasMapItemTooltip *mTooltipWidget = nullptr;
    QgsVector mMoveOffset;
    // Last pointer position on the canvas, in device pixels rather than map
    // coordinates: a pan or a zoom under a motionless pointer leaves it on the
    // same pixel but over a different place on the map, and a map coordinate
    // recorded before such a move points nowhere near the pointer afterwards.
    QPoint mCursorDevicePos;
    bool mCursorPosValid = false;
    //! Pointer position in map coordinates, empty while the pointer is off the canvas. Handed to the controller so handles that only show near the pointer know where it is.
    QgsPointXY cursorMapPos() const;
    Qt::MouseButton mPressedButton = Qt::NoButton;
    //! TRUE once the pointer has moved while the button is held, i.e. the press turned into a drag.
    bool mDragMoved = false;
    bool mEditItemHidden = false;

    KadasSidePanel *mBottomBar = nullptr;
    KadasStateHistory *mStateHistory = nullptr;
    KadasFloatingInputWidget *mInputWidget = nullptr;
    bool mIgnoreNextMoveEvent = false;

    KadasAnnotationStyleEditor *mStyleEditor = nullptr;
    KadasLayerSelectionWidget *mLayerSelection = nullptr;

    // Preview band drawn above all layers; the layer is repainted only at commit points, never per mouse move.
    QgsRubberBand *mTempRubberBand = nullptr;

    // Snap indicator drawn while snapping is active; owned here, cleared on deactivate.
    QgsSnapIndicator *mSnapIndicator = nullptr;

    //! Snaps \a mapPoint to nearby geometry (excluding the edited item) and drives the snap indicator.
    QgsPointXY snapAndIndicate( const QgsPointXY &mapPoint );
    //! Hides the snap indicator (e.g. when not drawing/dragging).
    void clearSnapIndicator();
    //! Invalidates the layer's snap index after in-place item edits.
    void invalidateSnapIndex();

    class HandlesOverlay;
    HandlesOverlay *mHandles = nullptr;

    //! Repaints the handles and remeasures the labels; for when the item itself changed.
    void refreshHandles();
    //! Repaints the handles reusing the measured labels; for when only the pointer moved.
    void repaintHandles();
    void updateTempRubberBand();
    void clearTempRubberBand();
    void updateDrawPreview();
    //! Renders the currently edited item straight into \a painter (scene
    //! coordinates), used for the live in-drag preview of live-repaint items.
    void renderItemPreview( QPainter *painter );
    //! Enables/disables the synchronous overlay preview of the edited item.
    void setLivePreviewEnabled( bool enabled );
    void pushState();
    void deleteItem();
    void setupNumericInput();
    void clearNumericInput();
    KadasAttribValues collectAttributeValues() const;

    void setupStyleEditor();
    //! Locks the layer chooser for as long as a shape is being drawn.
    void updateLayerSelectionLock();
    //! Adds the layer row to the bottom bar: a chooser in create mode, a read-only display when editing.
    void setupLayerSelection();

    void createInitialItem();
    void clearInProgressItem();
    void startPart( const QgsPointXY &pos );
    void finishPart();

    // Result of picking an annotation item across all visible annotation layers.
    struct PickedItem
    {
        QgsAnnotationLayer *layer = nullptr;
        QString itemId;
        bool isEmpty() const { return !layer || itemId.isEmpty(); }
    };
    PickedItem pickItemAt( const QgsPointXY &mapPos ) const;
    void switchToItem( QgsAnnotationLayer *layer, const QString &itemId );
    void showContextMenu( QgsAnnotationLayer *layer, const QString &itemId, const QgsPointXY &mapPos, const QPoint &globalPos );

  private slots:
    void stateChanged( KadasStateHistory::ChangeType, KadasStateHistory::State *state, KadasStateHistory::State *prevState );
    void inputChanged();
    //! Ends the session once the edited item's layer is no longer drawn on the canvas.
    void closeIfTargetLayerHidden();
    //! Stops editing or drawing into the target layer once it gets locked.
    void targetLayerPropertyChanged( const QString &key );
};

#endif // KADASMAPTOOLEDITANNOTATIONITEM_H

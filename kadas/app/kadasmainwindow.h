/***************************************************************************
    kadasmainwindow.h
    -----------------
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

#ifndef KADASMAINWINDOW_H
#define KADASMAINWINDOW_H

#include <optional>

#include <QMainWindow>
#include <QPointer>

#include <qgis/qgsmessagebaritem.h>


#include "ui_kadaswindowbase.h"
#include "ui_kadastopwidget.h"

class QSplashScreen;
class QgsAnnotationLayer;
class QgsDecorationGrid;
class QgsLayerTreeMapCanvasBridge;
class QgsElevationControllerWidget;
class QgsMapLayer;
class QgsMessageBar;
class QgsSettingsEntryInteger;
class QToolButton;
class KadasCoordinateDisplayer;
class KadasGpsIntegration;
class KadasGpxIntegration;
class KadasHelpViewer;
class KadasKmlIntegration;
class KadasMilxIntegration;
class KadasMapWidgetManager;
class KadasProjectTemplateSelectionDialog;
class KadasPluginManager;
class KadasAnnotationIntegration;
class KadasStatusBar;
class KadasTemporalController;
class KadasSidePanelHost;
class KadasCatalogPreview;
class KadasRibbonSplitButton;
struct KadasCatalogLayerSource;


class KadasMainWindow : public QMainWindow, private Ui::KadasWindowBase, private Ui::KadasTopWidget
{
    Q_OBJECT

  public:
    explicit KadasMainWindow();
    ~KadasMainWindow();
    void init();

    QgsMapCanvas *mapCanvas() const { return mMapCanvas; }
    QgsMessageBar *messageBar() const { return mInfoBar; }
    QgsLayerTreeView *layerTreeView() const { return mLayerTreeView; }
    QgsLayerTreeMapCanvasBridge *layerTreeMapCanvasBridge() const { return mLayerTreeCanvasBridge; }
    KadasMapWidgetManager *mapWidgetManager() const { return mMapWidgetManager; }
    void resetMagnification();
    int messageTimeout() const;

    QWidget *addRibbonTab( const QString &name );
    void addActionToTab( QAction *action, QWidget *tabWidget );
    void addMenuButtonToTab( const QString &text, const QIcon &icon, QMenu *menu, QWidget *tabWidget );
    void removeActionFromTab( QAction *action, QWidget *tabWidget );
    void removeMenuButtonFromTab( QMenu *menu, QWidget *tabWidget );
    QMenu *pluginsMenu();

    QTabWidget *ribbonTabWidget() const { return mRibbonWidget; }
    QWidget *mapsTab() const { return mRibbonWidget->widget( 0 ); }
    QWidget *viewTab() const { return mRibbonWidget->widget( 1 ); }
    QWidget *analysisTab() const { return mRibbonWidget->widget( 2 ); }
    QWidget *drawTab() const { return mRibbonWidget->widget( 3 ); }
    QWidget *gpsTab() const { return mRibbonWidget->widget( 4 ); }
    QWidget *mssTab() const { return mRibbonWidget->widget( 5 ); }
    QWidget *settingsTab() const { return mRibbonWidget->widget( 6 ); }
    QWidget *helpTab() const { return mRibbonWidget->widget( 7 ); }

    QAction *actionBullseye() const { return mActionBullseye; }
    QAction *actionGuideGrid() const { return mActionGuideGrid; }
    QAction *actionMapGrid() const { return mActionGrid; }
    QAction *actionDrawWaypoint() const { return mActionDrawWaypoint; }
    QAction *actionDrawRoute() const { return mActionDrawRoute; }
    QAction *actionDeleteItems() const { return mActionDeleteItems; }
    QAction *actionExportGPX() const { return mActionExportGPX; }
    QAction *actionImportGPX() const { return mActionImportGPX; }
    QAction *actionPin() const { return mActionPin; }
    QAction *actionMeasureLine() const { return mActionDistance; }
    QAction *actionMeasureArea() const { return mActionArea; }
    QAction *actionMeasureCircle() const { return mActionCircle; }
    QAction *actionMeasureAzimuth() const { return mActionAzimuth; }
    QAction *actionMeasureHeightProfile() const { return mActionProfile; }
    QAction *actionMeasureMinMax() const { return mActionMinMax; }
    QAction *actionTerrainSlope() const { return mActionSlope; }
    QAction *actionTerrainHillshade() const { return mActionHillshade; }
    QAction *actionTerrainViewshed() const { return mActionViewshed; }

    QAction *actionShowPythonConsole() const { return mActionShowPythonConsole; }

    KadasAnnotationIntegration *annotationIntegration() const { return mAnnotationIntegration; }
    KadasGpxIntegration *gpxIntegration() { return mGpxIntegration; }
    KadasCatalogBrowser *catalogBrowser() { return mCatalogBrowser; }
    KadasPluginManager *pluginManager() { return mPluginManager; }
    void setElevationControllerRangeFromHeightmap();
    void updateElevationControllerVisibility();

    void addCustomDropHandler( QgsCustomDropHandler *handler );
    void removeCustomDropHandler( QgsCustomDropHandler *handler );

    void showAuthenticatedUser( const QString &user );

  signals:
    void closed();

  public slots:
    void zoomFull();
    void zoomIn();
    void zoomNext();
    void zoomOut();
    void zoomPrev();
    void zoomToLayerExtent();

  private slots:
    void addCatalogLayer( const QgsMimeDataUtils::Uri &uri, const QString &metadataUrl, const QVariantList &sublayers, bool atInsertionPoint = false );
    void checkLayerProjection( QgsMapLayer *layer );
    void checkLayerTemporalCapabilities( QgsMapLayer *layer );
    void checkWMSLayerIgnoreReportedExtents( QgsMapLayer *layer );
    void layerTreeViewDoubleClicked( const QModelIndex &index );
    void onDecimalPlacesChanged( int places );
    void onLanguageChanged( int idx );
    void onNumericInputCheckboxToggled( bool checked );
    void onSnappingChanged( bool enabled );
    void onSnappingToleranceChanged( int tolerance );
    void setMapScale();
    void setMapMagnifier( double val );
    void toggleScaleLock( bool active );
    void showFavoriteContextMenu( const QPoint &p );
    void showProjectSelectionWidget();
    void showScale( double scale );
    void switchToTabForTool( QgsMapTool *tool );
    void toggleLayerTree();
    void toggleFullscreen();
    void endFullscreen();
    void checkOnTheFlyProjection();
    void showPluginManager( bool show );
    void addLocalPicture();
    void addRemotePicture();
    void updateBgLayerZoomResolutions() const;
    void showHelp() const;
    void showNewsletter();
    void showFeedback();
    void toggleIgnoreDpiScale();
    void setCanvasZRange( const QgsDoubleRange &range );
    //! Shows or hides the catalog column next to the layer tree, restoring the panel width of that state.
    void setCatalogVisible( bool visible );

  private:
    bool eventFilter( QObject *obj, QEvent *ev ) override;
    void dropEvent( QDropEvent *event ) override;
    void dragEnterEvent( QDragEnterEvent *event ) override;
    void showEvent( QShowEvent * /*event*/ ) override;
    void closeEvent( QCloseEvent * /*event*/ ) override;

    //! Layer the last pin went to, so the tool reopens on the layer the user works in.
    QPointer<QgsAnnotationLayer> mLastPinLayer;

    QgsMapTool *addPinTool();
    KadasRibbonButton *addRibbonButton( QWidget *tabWidget );
    //! Drags a ribbon button's action onto a favorite once a press on the button moves far enough.
    bool handleRibbonButtonDrag( KadasRibbonButton *button, QEvent *ev );
    //! Returns the action dragging the ribbon button puts on a favorite, or NULLPTR if the button can't be dragged.
    QAction *ribbonButtonDragAction( KadasRibbonButton *button ) const;
    void configureButtons();
    void restoreFavoriteButton( QToolButton *button );
    void setActionToButton( QAction *action, QToolButton *button, const QKeySequence &shortcut = QKeySequence(), const std::function<QgsMapTool *()> &toolFactory = nullptr );
    void showSourceSelectDialog( const QString &provider );
    void updateWidgetPositions();
    //! Handles the press/move/release of an interactive layers panel resize, from either the handle or the grab band around it.
    bool handleLayersWidgetResize( QObject *obj, QEvent *ev );
    //! Returns TRUE if globalPos is close enough to the layers panel border to start a resize.
    bool layersWidgetResizeBandContains( const QPoint &globalPos ) const;
    //! Returns the panel width setting matching the current catalog visibility.
    const QgsSettingsEntryInteger *layersWidgetWidthSetting() const;
    //! Returns the widest the layers panel may get without starving the map canvas.
    int maxLayersWidgetWidth() const;
    //! Sets the (clamped) layers panel width, keeping the map anchored.
    void setLayersWidgetWidth( int width );
    //! Restores the remembered catalog/layer tree split of the panel.
    void applyCatalogColumnWidth();
    /**
     * Resolves the single layer a catalog entry maps to, for previewing it.
     * Returns an invalid source for entries which map to more than one layer.
     */
    KadasCatalogLayerSource catalogLayerSource( const QgsMimeDataUtils::Uri &uri, const QVariantList &sublayers ) const;
    //! Adds \a source to the project and returns the created layer.
    QgsMapLayer *addCatalogLayerSource( const KadasCatalogLayerSource &source, bool adjustInsertionPoint );

    QgsMessageBar *mInfoBar = nullptr;
    QPointer<QgsMessageBarItem> mReprojMsgItem;

    QgsLayerTreeMapCanvasBridge *mLayerTreeCanvasBridge = nullptr;
    KadasCoordinateDisplayer *mCoordinateDisplayer = nullptr;
    KadasGpsIntegration *mGpsIntegration = nullptr;
    KadasGpxIntegration *mGpxIntegration = nullptr;
    KadasKmlIntegration *mKmlIntegration = nullptr;
    KadasMilxIntegration *mMilxIntegration = nullptr;
    KadasMapWidgetManager *mMapWidgetManager = nullptr;
    KadasAnnotationIntegration *mAnnotationIntegration = nullptr;
    KadasTemporalController *mKadasTemporalController = nullptr;
    KadasPluginManager *mPluginManager = nullptr;
    KadasCatalogPreview *mCatalogPreview = nullptr;
    KadasSidePanelHost *mLeftPanelHost = nullptr;
    KadasSidePanelHost *mRightPanelHost = nullptr;
    QToolButton *mPluginsToolButton = nullptr;

    KadasStatusBar *mStatusBar = nullptr;
    QAction *mActionShowPythonConsole = nullptr;
    KadasProjectTemplateSelectionDialog *mProjectTemplateDialog = nullptr;
    QgsElevationControllerWidget *mElevationController = nullptr;

    QTimer mLoadingTimer;
    //! True while the layers panel is being resized by a drag.
    bool mResizingLayersWidget = false;
    //! Global x, panel width and width limit when the resize drag started.
    int mResizePressGlobalX = 0;
    int mResizePressWidth = 0;
    int mResizeMaxWidth = 0;
    //! Where the press that may start dragging a ribbon button landed, in button coordinates.
    std::optional<QPoint> mDragStartPos;
    //! True once the current press on a ribbon button turned into a drag, so its release must not reach the button.
    bool mRibbonButtonDragged = false;
    QList<KadasRibbonSplitButton *> mRibbonSplitButtons;
    QMap<QString, QAction *> mAddedActions;
    QList<QgsCustomDropHandler *> mCustomDropHandlers;
    bool mFullscreen = false;

    KadasHelpViewer *mHelpViewer = nullptr;
};

#endif // KADASMAINWINDOW_H

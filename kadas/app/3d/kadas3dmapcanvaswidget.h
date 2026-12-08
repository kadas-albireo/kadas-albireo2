/***************************************************************************
  kadas3dmapcanvaswidget.h
  --------------------------------------
  Date                 : January 2022
  Copyright            : (C) 2022 by Belgacem Nedjima
  Email                : belgacem dot nedjima at gmail dot com
 ***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef KADAS3DMAPCANVASWIDGET_H
#define KADAS3DMAPCANVASWIDGET_H

#include <QMenu>
#include <qobjectuniqueptr.h>
#include <QToolButton>
#include <QPointer>

#include "qgsdockablewidgethelper.h"
#include "qgsrectangle.h"
#include "qgssettingsentryenumflag.h"
#include "qgssettingsentryimpl.h"

#include "kadas/core/kadassettingstree.h"


#define SIP_NO_FILE


class QLabel;
class QProgressBar;
class QTreeView;

class Qgs3DMapCanvas;
class Qgs3DMapSettings;
class QgsDockableWidgetHelper;
class QgsMapCanvas;
class QgsMapTool;
class QgsMapToolExtent;
class QgsMessageBar;
class QgsRubberBand;

class Kadas3DNavigationWidget;


class Kadas3DMapCanvasWidget : public QWidget
{
    Q_OBJECT
  public:
    static inline QgsSettingsTreeNode *sTree3D = KadasSettingsTree::sTreeKadas->createChildNode( QStringLiteral( "3d" ) );

    static const inline QgsSettingsEntryBool *sSettingCanvasDocked = new QgsSettingsEntryBool( QStringLiteral( "canvas-docked" ), sTree3D, true );
    static const inline QgsSettingsEntryBool *sSettingLayerTreeVisible = new QgsSettingsEntryBool( QStringLiteral( "layer-tree-visible" ), sTree3D, false );
    static const inline QgsSettingsEntryBool *sSettingNavigationVisible = new QgsSettingsEntryBool( QStringLiteral( "navigation-visible" ), sTree3D, false );

    // Default 3D view settings, under the QgsSettings App section where QGIS keeps them
    static inline QgsSettingsTreeNode *sTreeMap3D = KadasSettingsTree::sTreeApp->createChildNode( QStringLiteral( "map3d" ) );
    static const inline QgsSettingsEntryEnumFlag<Qgis::NavigationMode> *sSettingDefaultNavigation = new QgsSettingsEntryEnumFlag<
      Qgis::NavigationMode>( QStringLiteral( "defaultNavigation" ), sTreeMap3D, Qgis::NavigationMode::TerrainBased, QStringLiteral( "Camera navigation mode of new 3D views." ) );
    static const inline QgsSettingsEntryDouble *sSettingDefaultMovementSpeed
      = new QgsSettingsEntryDouble( QStringLiteral( "defaultMovementSpeed" ), sTreeMap3D, 5, QStringLiteral( "Camera movement speed of new 3D views." ) );
    static const inline QgsSettingsEntryEnumFlag<Qgis::Map3DProjectionType> *sSettingDefaultProjection = new QgsSettingsEntryEnumFlag<
      Qgis::Map3DProjectionType>( QStringLiteral( "defaultProjection" ), sTreeMap3D, Qgis::Map3DProjectionType::Perspective, QStringLiteral( "Camera projection of new 3D views." ) );
    static const inline QgsSettingsEntryInteger *sSettingDefaultFieldOfView
      = new QgsSettingsEntryInteger( QStringLiteral( "defaultFieldOfView" ), sTreeMap3D, 45, QStringLiteral( "Camera field of view of new 3D views, in degrees." ) );
    static const inline QgsSettingsEntryEnumFlag<Qgis::VerticalAxisInversion> *sSettingAxisInversion = new QgsSettingsEntryEnumFlag<
      Qgis::VerticalAxisInversion>( QStringLiteral( "axisInversion" ), sTreeMap3D, Qgis::VerticalAxisInversion::WhenDragging, QStringLiteral( "When the vertical camera axis is inverted." ) );
    static const inline QgsSettingsEntryDouble *sSettingGpuMemoryLimit
      = new QgsSettingsEntryDouble( QStringLiteral( "gpuMemoryLimit" ), sTreeMap3D, 500.0, QStringLiteral( "Graphics memory a 3D layer may use, in MB." ) );

    Kadas3DMapCanvasWidget( const QString &name, bool isDocked );

    //! takes ownership
    void setMapSettings( Qgs3DMapSettings *map );

    void setMainCanvas( QgsMapCanvas *canvas );

    Qgs3DMapCanvas *mapCanvas3D() { return mCanvas; }

#if 0
    Qgs3DAnimationWidget *animationWidget() { return mAnimationWidget; }
#endif

#if 0
    Qgs3DMapToolMeasureLine *measurementLineTool() { return mMapToolMeasureLine; }
#endif

    QgsDockableWidgetHelper *dockableWidgetHelper() { return mDockableWidgetHelper; }

    void setCanvasName( const QString &name );
    QString canvasName() const { return mCanvasName; }

    void showAnimationWidget() { mActionAnim->trigger(); }

  private slots:
    void resetView();
    void configure();
    void saveAsImage();
    //void toggleAnimations();
    void cameraControl();
    // void identify();
    // void measureLine();
    // void exportScene();
    void toggleNavigationWidget( bool visibility );
    void toggleLayerTreeWidget( bool visibility );
    void toggleFpsCounter( bool visibility );
    // void setSceneExtentOn2DCanvas();
    void setSceneExtent( const QgsRectangle &extent );

    void onMainCanvasColorChanged();
    void onTotalPendingJobsCountChanged();
    void updateFpsCount( float fpsCount );
    void cameraNavigationSpeedChanged( double speed );

    void onMainMapCanvasExtentChanged();
    void onViewed2DExtentFrom3DChanged( QVector<QgsPointXY> extent );
    void onViewFrustumVisualizationEnabledChanged();
    void onExtentChanged();
    void onGpuMemoryLimitReached();

  private:
    QString mCanvasName;
    Qgs3DMapCanvas *mCanvas = nullptr;
    // Qgs3DAnimationWidget *mAnimationWidget = nullptr;
    QgsMapCanvas *mMainCanvas = nullptr;
    QProgressBar *mProgressPendingJobs = nullptr;
    QLabel *mLabelPendingJobs = nullptr;
    QLabel *mLabelFpsCounter = nullptr;
    QLabel *mLabelNavigationSpeed = nullptr;
    QTimer *mLabelNavSpeedHideTimeout = nullptr;
    // Qgs3DMapToolIdentify *mMapToolIdentify = nullptr;
    // Qgs3DMapToolMeasureLine *mMapToolMeasureLine = nullptr;
    // std::unique_ptr<QgsMapToolExtent> mMapToolExtent;
    QgsMapTool *mMapToolPrevious = nullptr;
    QMenu *mExportMenu = nullptr;
    // QMenu *mMapThemeMenu = nullptr;
    QMenu *mCameraMenu = nullptr;
    QMenu *mEffectsMenu = nullptr;
    QList<QAction *> mMapThemeMenuPresetActions;
    QAction *mActionEnableShadows = nullptr;
    QAction *mActionEnableEyeDome = nullptr;
    QAction *mActionEnableAmbientOcclusion = nullptr;
    QAction *mActionSync2DNavTo3D = nullptr;
    QAction *mActionSync3DNavTo2D = nullptr;
    QAction *mShowFrustumPolyogon = nullptr;
    QAction *mActionAnim = nullptr;
    QAction *mActionExport = nullptr;
    QAction *mActionMapThemes = nullptr;
    QAction *mActionCamera = nullptr;
    QAction *mActionEffects = nullptr;
    QAction *mActionOptions = nullptr;
    QAction *mActionSetSceneExtent = nullptr;
    QToolButton *mMapThemesButton = nullptr;
    QTreeView *mLayerTreeView = nullptr;
    QgsDockableWidgetHelper *mDockableWidgetHelper;
    QObjectUniquePtr<QgsRubberBand> mViewFrustumHighlight;
    QObjectUniquePtr<QgsRubberBand> mViewExtentHighlight;
    QPointer<QDialog> mConfigureDialog;
    QgsMessageBar *mMessageBar = nullptr;
    bool mGpuMemoryLimitReachedReported = false;

    //! Container QWidget that encapsulates 3D QWindow
    QWidget *mContainer = nullptr;
    //! On-Screen Navigation widget.
    Kadas3DNavigationWidget *mNavigationWidget = nullptr;
};

#endif // KADAS3DMAPCANVASWIDGET_H

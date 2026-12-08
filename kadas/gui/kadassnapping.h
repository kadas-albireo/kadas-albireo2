/***************************************************************************
    kadassnapping.h
    ---------------
    copyright            : (C) 2026 by Aloha Churchill
    email                : churchill.aloha at gmail dot com
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef KADASSNAPPING_H
#define KADASSNAPPING_H

#include <QString>

#include <qgis/qgis.h>
#include <qgis/qgspointlocator.h>

#include "kadas/gui/kadas_gui.h"

class QgsAnnotationLayer;
class QgsMapCanvas;

/**
 * \ingroup gui
 * \brief Simple on/off snapping used while drawing/editing annotations.
 *
 * Snaps to all vector and annotation layers through the canvas \c QgsSnappingUtils.
 *
 * The on/off state is a user setting, toggled in the settings tab. The snapping
 * types, tolerance and intersection snapping are application settings, set in
 * the [kadas] section of settings_full.ini.
 */
class KADAS_GUI_EXPORT KadasSnapping
{
  public:
    //! Whether snapping-while-drawing is enabled (QgsSettings /kadas/snapping_enabled, default on).
    static bool enabled();
    static void setEnabled( bool enabled );

    /**
     * What to snap to (QgsSettings /kadas/snapping_type, default Vertex).
     *
     * The value holds Qgis::SnappingType names joined by "|", e.g. "Vertex|Segment".
     */
    static Qgis::SnappingTypes snappingTypes();

    //! Snapping tolerance in screen pixels (QgsSettings /kadas/snapping_tolerance, default 10).
    static int tolerancePixels();

    //! Whether to also snap to the intersections of segments (QgsSettings /kadas/snapping_intersection, default off).
    static bool intersectionSnapping();

    //! Applies the snapping application settings (types, tolerance, intersection) to \a canvas.
    static void applyCanvasConfig( QgsMapCanvas *canvas );

    explicit KadasSnapping( QgsMapCanvas *canvas );

    /**
     * Returns the best snap match for map position \a mapPoint, or an invalid
     * match when snapping is disabled or nothing is within tolerance.
     *
     * The annotation item identified by \a excludeLayer / \a excludeItemId is
     * ignored so the tool never snaps the geometry being drawn onto itself.
     */
    QgsPointLocator::Match snapToMap( const QgsPointXY &mapPoint, const QgsAnnotationLayer *excludeLayer = nullptr, const QString &excludeItemId = QString() ) const;

  private:
    static const QString sEnabledKey;
    static const QString sTypeKey;
    static const QString sToleranceKey;
    static const QString sIntersectionKey;
    static constexpr bool sDefaultEnabled = true;
    static constexpr Qgis::SnappingType sDefaultType = Qgis::SnappingType::Vertex;
    static constexpr int sDefaultTolerancePixels = 10;
    static constexpr bool sDefaultIntersection = false;

#ifndef SIP_RUN
    //! Rejects the item being drawn and parametric overlays (guide grid, bullseye, ...)
    class AnnotationFilter : public QgsPointLocator::MatchFilter
    {
      public:
        AnnotationFilter( const QgsAnnotationLayer *excludeLayer, const QString &excludeItemId );
        bool acceptMatch( const QgsPointLocator::Match &match ) override;

      private:
        const QgsAnnotationLayer *mExcludeLayer = nullptr;
        QString mExcludeItemId;
    };
#endif

    QgsMapCanvas *mCanvas = nullptr;
};

#endif // KADASSNAPPING_H

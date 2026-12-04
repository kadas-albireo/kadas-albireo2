/***************************************************************************
    kadasmilx3dbillboards.h
    -----------------------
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

#ifndef KADASMILX3DBILLBOARDS_H
#define KADASMILX3DBILLBOARDS_H

#define SIP_NO_FILE

#include <QHash>
#include <QImage>
#include <QObject>
#include <QSet>
#include <QTimer>

#include "kadas/gui/kadas_gui.h"

class QPen;
class QPoint;
class QgsAnnotationLayer;
class QgsMapLayer;
class Qgs3DMapSettings;

/**
 * \ingroup gui
 * \brief Shows single point MilX symbols as billboards in a 3D map view.
 *
 * QGIS's annotation 3D renderer draws billboards only for its own item types, and leaves any
 * layer carrying a 3D renderer out of the map draped onto the terrain. So each annotation layer
 * of the 3D map gets a companion layer, which exists only in that map. It holds a picture item
 * for each single point MilX symbol, rendered by the MSS server, and an annotation 3D renderer
 * that shows them as billboards.
 *
 * The annotation layer itself stays draped: multi point symbols cover an area and belong on the
 * terrain, and KadasMilxAnnotationItem leaves single point symbols out of 3D renders.
 */
class KADAS_GUI_EXPORT KadasMilx3DBillboards : public QObject
{
    Q_OBJECT

  public:
    /**
     * Keeps the layers of \a mapSettings in step: each annotation layer it shows is followed by
     * its companion layer. Becomes a child of \a mapSettings.
     *
     * Create it before the 3D scene, so that the scene connects to Qgs3DMapSettings::layersChanged
     * after it and only ever sees layer lists that already include the companion layers.
     */
    explicit KadasMilx3DBillboards( Qgs3DMapSettings *mapSettings );
    ~KadasMilx3DBillboards() override;

    //! Returns the companion layer that shows the MilX symbols of \a layer, or nullptr.
    QgsAnnotationLayer *companionLayer( const QgsAnnotationLayer *layer ) const;

    /**
     * Returns the billboard image of a symbol \a graphic, which libmss places at \a graphicOffset
     * from the symbol's position. That position is the center of the image, where a billboard is
     * anchored. A graphic reaching below the position is raised until its lowest point is level
     * with it, so the ground in front of the position does not hide its lower part.
     *
     * As in 2D, a \a userOffset moves the graphic away from the position, joined to it by a line
     * drawn with \a leaderLinePen, and \a rotation turns the graphic clockwise about its moved
     * position. Returns a null image for a null \a graphic.
     */
    static QImage billboardImage( const QImage &graphic, const QPoint &graphicOffset, const QPoint &userOffset, double rotation, const QPen &leaderLinePen );

  private:
    void syncLayers();
    QgsAnnotationLayer *createCompanion( QgsAnnotationLayer *layer );
    void removeSource( QgsAnnotationLayer *layer );
    bool isCompanion( const QgsMapLayer *layer ) const;
    void scheduleUpdate( QgsAnnotationLayer *layer );
    void updatePendingCompanions();
    void updateCompanion( QgsAnnotationLayer *layer, QgsAnnotationLayer *companion ) const;

    Qgs3DMapSettings *mMapSettings = nullptr;
    //! Companion layers, owned, by the annotation layer whose symbols they show.
    QHash<const QgsAnnotationLayer *, QgsAnnotationLayer *> mCompanions;
    QSet<QgsAnnotationLayer *> mPendingUpdates;
    QTimer mUpdateTimer;
};

#endif // KADASMILX3DBILLBOARDS_H

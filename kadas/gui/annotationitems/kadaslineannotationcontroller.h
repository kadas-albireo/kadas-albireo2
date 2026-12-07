/***************************************************************************
    kadaslineannotationcontroller.h
    -------------------------------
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

#ifndef KADASLINEANNOTATIONCONTROLLER_H
#define KADASLINEANNOTATIONCONTROLLER_H

#include <optional>

#include <qgis/qgis.h>
#include <qgis/qgspointxy.h>

#include "kadas/gui/annotationitems/kadasannotationitemcontroller.h"
#include "kadas/gui/annotationitems/kadasannotationrotation.h"
#include "kadas/gui/annotationitems/kadasannotationvertexedit.h"

class QgsCurve;
class QgsLineSymbol;
class QMenu;

/**
 * \ingroup gui
 * \brief Controller for stock \c QgsAnnotationLineItem (type id \c "linestring").
 */
class KADAS_GUI_EXPORT KadasLineAnnotationController : public KadasAnnotationItemController
{
  public:
    KadasLineAnnotationController() = default;

    QString itemType() const override;
    QString itemName() const override;
    QgsAnnotationItem *createItem() const override SIP_FACTORY;

    QList<KadasNode> nodes( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx ) const override;

    bool startPart( QgsAnnotationItem *item, const QgsPointXY &firstPoint, const KadasAnnotationItemContext &ctx ) override;
    bool startPart( QgsAnnotationItem *item, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx ) override;
    void setCurrentPoint( QgsAnnotationItem *item, const QgsPointXY &p, const KadasAnnotationItemContext &ctx ) override;
    void setCurrentAttributes( QgsAnnotationItem *item, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx ) override;
    bool continuePart( QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx ) override;
    void endPart( QgsAnnotationItem *item ) override;

    KadasAttribDefs drawAttribs() const override;
    KadasAttribValues drawAttribsFromPosition( const QgsAnnotationItem *item, const QgsPointXY &pos, const KadasAnnotationItemContext &ctx ) const override;
    QgsPointXY positionFromDrawAttribs( const QgsAnnotationItem *item, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx ) const override;

    KadasEditContext getEditContext( const QgsAnnotationItem *item, const QgsPointXY &pos, const KadasAnnotationItemContext &ctx ) const override;
    bool snapsWhileEditing( const KadasEditContext &editContext ) const override;
    void beginEdit( const QgsAnnotationItem *item, const KadasEditContext &editContext, const KadasAnnotationItemContext &ctx ) override;
    void edit( QgsAnnotationItem *item, const KadasEditContext &editContext, const QgsPointXY &newPoint, const KadasAnnotationItemContext &ctx ) override;
    void edit( QgsAnnotationItem *item, const KadasEditContext &editContext, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx ) override;
    KadasAttribValues editAttribsFromPosition( const QgsAnnotationItem *item, const KadasEditContext &editContext, const QgsPointXY &pos, const KadasAnnotationItemContext &ctx ) const override;
    QgsPointXY positionFromEditAttribs( const QgsAnnotationItem *item, const KadasEditContext &editContext, const KadasAttribValues &values, const KadasAnnotationItemContext &ctx ) const override;
    void populateContextMenu( QgsAnnotationItem *item, QMenu *menu, const KadasEditContext &editContext, const QgsPointXY &clickPos, const KadasAnnotationItemContext &ctx ) override;

    QgsPointXY position( const QgsAnnotationItem *item ) const override;
    void setPosition( QgsAnnotationItem *item, const QgsPointXY &pos ) override;
    void translate( QgsAnnotationItem *item, double dx, double dy ) override;

#ifndef SIP_RUN
    QString asKml( const QgsAnnotationItem *item, const QgsCoordinateReferenceSystem &itemCrs, const QgsRenderContext &renderContext, QuaZip *kmzZip = nullptr ) const override;

    QList<KadasAnnotationMeasurementLabel> measurementLabels( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx ) const override;
#endif

    bool symbolPreviewWhileDrawing( const QgsAnnotationItem *item ) const override;

    void applyPersistedStyle( QgsAnnotationItem *item ) const override;
    void persistStyle( const QgsAnnotationItem *item ) const override;
    KadasAnnotationStyleEditor *createStyleEditor( QWidget *parent = nullptr ) const override;

#ifndef SIP_RUN

    //! Which end of a line a head decoration sits on.
    enum class LineEnd
    {
      Head, //!< Last vertex, decoration facing along the line
      Tail  //!< First vertex, decoration facing back along the line
    };

    //! A line-end decoration: a marker shape and its size, or no decoration at all.
    struct EndDecoration
    {
        //! Marker shape to draw at the end, or `std::nullopt` for an undecorated end.
        std::optional<Qgis::MarkerShape> shape;
        //! Marker size, in millimeters.
        double size = sDefaultEndSize;
    };

    //! Default size (mm) of a line-end decoration.
    static constexpr double sDefaultEndSize = 4.0;

    //! Marker shapes offered as line-end decorations, in editor order.
    static const QList<Qgis::MarkerShape> &endShapeChoices();

    /**
     * Replaces the \a end decoration of \a symbol with \a decoration, dropping any
     * previous decoration on that end. Colors and stroke width are taken from the
     * symbol's simple-line layer, so the decoration always matches the line itself.
     */
    static void setEndDecoration( QgsLineSymbol *symbol, LineEnd end, const EndDecoration &decoration );

    //! Returns the current \a end decoration of \a symbol.
    static EndDecoration endDecoration( const QgsLineSymbol *symbol, LineEnd end );

    static const QgsSettingsEntryDouble *settingsWidth;
    static const QgsSettingsEntryColor *settingsColor;
    static const QgsSettingsEntryInteger *settingsStyle;
    static const QgsSettingsEntryInteger *settingsHeadStyle;
    static const QgsSettingsEntryDouble *settingsHeadSize;
    static const QgsSettingsEntryInteger *settingsTailStyle;
    static const QgsSettingsEntryDouble *settingsTailSize;

    //! Sentinel for an undecorated end, in the int encoding shared by the head/tail style settings and the style editor.
    static constexpr int sNoEndShape = -1;

    //! Maps a value in that int encoding to an offered shape, or `std::nullopt` for #sNoEndShape and for unsupported shapes.
    static std::optional<Qgis::MarkerShape> endShapeFromValue( int value );
#endif

  private:
    enum AttribIds
    {
      AttrX,
      AttrY,
      AttrAngle
    };

    // Per-drag rotation state, captured when the rotation handle is grabbed.
    // Shared with the polygon controller so rotation behaves identically.
    mutable KadasAnnotationRotation::VertexRotationState mRotation;

    // Per-edit midpoint-handle state, armed by beginEdit() when such a handle is grabbed.
    KadasAnnotationVertexEdit::VertexInsertState mInsert;

    //! Midpoint (map CRS) of the segment starting at vertex \a segment, or an invalid point when the segment does not exist.
    static QgsPointXY segmentMidpointMap( const QgsCurve *curve, int segment, const KadasAnnotationItemContext &ctx );

    //! Number of segments that carry a midpoint handle; 0 unless the line has at least two vertices.
    static int segmentCount( const QgsCurve *curve );

    //! TRUE when \a vertex exists on \a curve and removing it would still leave a line behind. The single source of the rule, shared by the menu entry and by deleteVertex().
    static bool canDeleteVertex( const QgsCurve *curve, int vertex );

    //! Removes vertex \a vertex; a no-op unless canDeleteVertex() allows it.
    static void deleteVertex( QgsAnnotationItem *item, int vertex );
};

#endif // KADASLINEANNOTATIONCONTROLLER_H

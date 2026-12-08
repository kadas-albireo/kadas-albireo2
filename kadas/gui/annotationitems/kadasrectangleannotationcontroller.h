/***************************************************************************
    kadasrectangleannotationcontroller.h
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

#ifndef KADASRECTANGLEANNOTATIONCONTROLLER_H
#define KADASRECTANGLEANNOTATIONCONTROLLER_H

#include "kadas/gui/annotationitems/kadasannotationitemcontroller.h"

//! Controller for KadasRectangleAnnotationItem (type id "kadas:rectangle").
class KADAS_GUI_EXPORT KadasRectangleAnnotationController : public KadasAnnotationItemController
{
  public:
    KadasRectangleAnnotationController() = default;

    QString itemType() const override;
    QString itemName() const override;
    QgsAnnotationItem *createItem() const override SIP_FACTORY;

    QList<KadasNode> nodes( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx ) const override;
#ifndef SIP_RUN
    QList<KadasAnnotationMeasurementLabel> measurementLabels( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx ) const override;
#endif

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

    QgsPointXY position( const QgsAnnotationItem *item ) const override;
    void setPosition( QgsAnnotationItem *item, const QgsPointXY &pos ) override;
    void translate( QgsAnnotationItem *item, double dx, double dy ) override;

#ifndef SIP_RUN
    QString asKml( const QgsAnnotationItem *item, const QgsCoordinateReferenceSystem &itemCrs, const QgsRenderContext &renderContext, QuaZip *kmzZip = nullptr ) const override;
#endif

    void applyPersistedStyle( QgsAnnotationItem *item ) const override;
    void persistStyle( const QgsAnnotationItem *item ) const override;
    KadasAnnotationStyleEditor *createStyleEditor( QWidget *parent = nullptr ) const override;

    QList<QgsAnnotationItem *> generateShadows( const QgsAnnotationItem *item, const KadasAnnotationItemContext &ctx ) const override SIP_FACTORY;
    QStringList shadowIds( const QgsAnnotationItem *item ) const override;
    void setShadowIds( QgsAnnotationItem *item, const QStringList &ids ) const override;

#ifndef SIP_RUN
    static const QgsSettingsEntryDouble *settingsStrokeWidth;
    static const QgsSettingsEntryColor *settingsFillColor;
    static const QgsSettingsEntryColor *settingsStrokeColor;
    static const QgsSettingsEntryInteger *settingsStrokeStyle;
    static const QgsSettingsEntryInteger *settingsBrushStyle;
#endif

  private:
    enum AttribIds
    {
      AttrX,
      AttrY
    };

    //! Vertex 4 is the rotation handle; vertices 0..3 are the corners.
    static constexpr int RotationHandleVertex = 4;

    QgsPointXY mDrawAnchor;
    bool mDrawAnchorValid = false;

    //! Opposite corner (map CRS) captured when a corner drag begins; the whole drag pivots around it.
    QgsPointXY mResizeAnchor;
    bool mResizeAnchorValid = false;
};

#endif // KADASRECTANGLEANNOTATIONCONTROLLER_H

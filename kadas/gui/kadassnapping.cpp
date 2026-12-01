/***************************************************************************
    kadassnapping.cpp
    -----------------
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

#include "kadas/gui/kadassnapping.h"

#include <qgis/qgsannotationlayer.h>
#include <qgis/qgsmapcanvas.h>
#include <qgis/qgssettings.h>
#include <qgis/qgssnappingconfig.h>
#include <qgis/qgssnappingutils.h>

#include "kadas/gui/annotationitems/kadasannotationlayerhelpers.h"

namespace
{
  const QString sEnabledKey = QStringLiteral( "/kadas/snapping_enabled" );
  const QString sToleranceKey = QStringLiteral( "/kadas/snapping_radius" );
  constexpr int sDefaultTolerancePixels = 10;

  //! Rejects the item being drawn and parametric overlays (guide grid, bullseye, ...)
  class AnnotationFilter : public QgsPointLocator::MatchFilter
  {
    public:
      AnnotationFilter( const QgsAnnotationLayer *excludeLayer, const QString &excludeItemId )
        : mExcludeLayer( excludeLayer )
        , mExcludeItemId( excludeItemId )
      {}

      bool acceptMatch( const QgsPointLocator::Match &match ) override
      {
        const QgsAnnotationLayer *layer = qobject_cast<const QgsAnnotationLayer *>( match.layer() );
        if ( !layer )
          return true;
        if ( KadasAnnotationLayerHelpers::isParametricLayer( layer ) )
          return false;
        return !( layer == mExcludeLayer && match.itemId() == mExcludeItemId );
      }

    private:
      const QgsAnnotationLayer *mExcludeLayer = nullptr;
      QString mExcludeItemId;
  };
} //namespace

bool KadasSnapping::enabled()
{
  return QgsSettings().value( sEnabledKey, false ).toBool();
}

void KadasSnapping::setEnabled( bool enabled )
{
  QgsSettings().setValue( sEnabledKey, enabled );
}

int KadasSnapping::tolerancePixels()
{
  return QgsSettings().value( sToleranceKey, sDefaultTolerancePixels ).toInt();
}

void KadasSnapping::setTolerancePixels( int pixels )
{
  QgsSettings().setValue( sToleranceKey, pixels );
}

void KadasSnapping::applyCanvasConfig( QgsMapCanvas *canvas )
{
  if ( !canvas )
    return;

  // The config is kept permanently "capable" (enabled, all requested types);
  // the on/off toggle is enforced per snap in snapToMap() so flipping it never
  // has to rebuild the point-locator indexes.
  QgsSnappingConfig config = canvas->snappingUtils()->config();
  config.setMode( Qgis::SnappingMode::AllLayers );
  config.setTypeFlag( Qgis::SnappingType::Vertex | Qgis::SnappingType::Segment );
  config.setUnits( Qgis::MapToolUnit::Pixels );
  config.setTolerance( tolerancePixels() );
  config.setIntersectionSnapping( true );
  config.setEnabled( true );
  canvas->snappingUtils()->setConfig( config );
}

KadasSnapping::KadasSnapping( QgsMapCanvas *canvas )
  : mCanvas( canvas )
{}

QgsPointLocator::Match KadasSnapping::snapToMap( const QgsPointXY &mapPoint, const QgsAnnotationLayer *excludeLayer, const QString &excludeItemId ) const
{
  if ( !mCanvas || !enabled() )
    return QgsPointLocator::Match();

  AnnotationFilter filter( excludeLayer, excludeItemId );
  return mCanvas->snappingUtils()->snapToMap( mapPoint, &filter );
}

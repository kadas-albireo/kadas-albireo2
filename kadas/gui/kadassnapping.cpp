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
#include <qgis/qgssettingstreenode.h>
#include <qgis/qgssnappingconfig.h>
#include <qgis/qgssnappingutils.h>

#include "kadas/core/kadassettingstree.h"
#include "kadas/gui/annotationitems/kadasannotationlayerhelpers.h"

QgsSettingsTreeNode *KadasSnapping::sTreeSnapping = KadasSettingsTree::sTreeKadas->createChildNode( QStringLiteral( "snapping" ) );

const QgsSettingsEntryBool *KadasSnapping::settingsEnabled = new QgsSettingsEntryBool( QStringLiteral( "enabled" ), sTreeSnapping, true, QStringLiteral( "Whether to snap while drawing." ) );

const QgsSettingsEntryEnumFlag<Qgis::SnappingTypes> *KadasSnapping::settingsType
  = new QgsSettingsEntryEnumFlag<Qgis::SnappingTypes>( QStringLiteral( "type" ), sTreeSnapping, Qgis::SnappingTypes( Qgis::SnappingType::Vertex ), QStringLiteral( "What to snap to while drawing." ) );

const QgsSettingsEntryInteger *KadasSnapping::settingsTolerance
  = new QgsSettingsEntryInteger( QStringLiteral( "tolerance" ), sTreeSnapping, 10, QStringLiteral( "Snapping tolerance in screen pixels." ), Qgis::SettingsOptions(), 1 );

const QgsSettingsEntryBool *KadasSnapping::settingsIntersection
  = new QgsSettingsEntryBool( QStringLiteral( "intersection" ), sTreeSnapping, false, QStringLiteral( "Whether to also snap to the intersections of segments." ) );

KadasSnapping::AnnotationFilter::AnnotationFilter( const QgsAnnotationLayer *excludeLayer, const QString &excludeItemId )
  : mExcludeLayer( excludeLayer )
  , mExcludeItemId( excludeItemId )
{}

bool KadasSnapping::AnnotationFilter::acceptMatch( const QgsPointLocator::Match &match )
{
  const QgsAnnotationLayer *layer = qobject_cast<const QgsAnnotationLayer *>( match.layer() );
  if ( !layer )
    return true;
  if ( KadasAnnotationLayerHelpers::isParametricLayer( layer ) )
    return false;
  return !( layer == mExcludeLayer && match.itemId() == mExcludeItemId );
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
  config.setTypeFlag( settingsType->value() );
  config.setUnits( Qgis::MapToolUnit::Pixels );
  config.setTolerance( settingsTolerance->value() );
  config.setIntersectionSnapping( settingsIntersection->value() );
  config.setEnabled( true );
  canvas->snappingUtils()->setConfig( config );
}

KadasSnapping::KadasSnapping( QgsMapCanvas *canvas )
  : mCanvas( canvas )
{}

QgsPointLocator::Match KadasSnapping::snapToMap( const QgsPointXY &mapPoint, const QgsAnnotationLayer *excludeLayer, const QString &excludeItemId ) const
{
  if ( !mCanvas || !settingsEnabled->value() )
    return QgsPointLocator::Match();

  AnnotationFilter filter( excludeLayer, excludeItemId );
  return mCanvas->snappingUtils()->snapToMap( mapPoint, &filter, true );
}

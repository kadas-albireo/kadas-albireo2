/***************************************************************************
    kadasworldlocationsearchprovider.cpp
    ------------------------------------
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

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QUrlQuery>
#include <QElapsedTimer>
#include <QEventLoop>

#include <qgis/qgsannotationlayer.h>
#include <qgis/qgsannotationlineitem.h>
#include <qgis/qgsannotationmarkeritem.h>
#include <qgis/qgsannotationpolygonitem.h>
#include <qgis/qgsblockingnetworkrequest.h>
#include <qgis/qgscoordinatetransform.h>
#include <qgis/qgscurve.h>
#include <qgis/qgscurvepolygon.h>
#include <qgis/qgsfeedback.h>
#include <qgis/qgsfillsymbol.h>
#include <qgis/qgsfillsymbollayer.h>
#include <qgis/qgsjsonutils.h>
#include <qgis/qgslinesymbol.h>
#include <qgis/qgslinesymbollayer.h>
#include <qgis/qgslogger.h>
#include <qgis/qgsmapcanvas.h>
#include <qgis/qgsmarkersymbol.h>
#include <qgis/qgsmarkersymbollayer.h>
#include <qgis/qgsmultisurface.h>
#include <qgis/qgsnetworkaccessmanager.h>
#include <qgis/qgssettingsentryimpl.h>

#include "kadas/core/kadaslogger.h"
#include "kadas/core/kadassettingstree.h"
#include "kadas/gui/search/kadaslocationsearchprovider.h"
#include "kadas/gui/search/kadasworldlocationsearchprovider.h"

const QgsSettingsEntryString *KadasWorldLocationSearchProvider::settingsServiceUrl
  = new QgsSettingsEntryString( QStringLiteral( "worldlocationsearchurl" ), KadasSettingsTree::sTreeSearch, QString(), QStringLiteral( "URL of the world location search service used when online." ) );
const QgsSettingsEntryString *KadasWorldLocationSearchProvider::settingsOfflineServiceUrl
  = new QgsSettingsEntryString( QStringLiteral( "worldlocationofflinesearchurl" ), KadasSettingsTree::sTreeSearch, QStringLiteral( "http://localhost:5000/SearchServerWld" ), QStringLiteral( "URL of the world location search service used when offline." ) );

const int KadasWorldLocationSearchProvider::sResultCountLimit = 50;


KadasWorldLocationSearchProvider::KadasWorldLocationSearchProvider( QgsMapCanvas *mapCanvas )
  : QgsLocatorFilter()
  , mMapCanvas( mapCanvas )
{
  setFetchResultsDelay( 300 );
  mCategoryMap.insert( "geonames", qMakePair( tr( "World Places" ), 30 ) );
}

QgsLocatorFilter *KadasWorldLocationSearchProvider::clone() const
{
  return new KadasWorldLocationSearchProvider( mMapCanvas );
}

void KadasWorldLocationSearchProvider::fetchResults( const QString &string, const QgsLocatorContext &context, QgsFeedback *feedback )
{
  if ( string.length() < 3 )
    return;

  QString serviceUrl;
  if ( KadasSettingsTree::settingsIsOffline->value() )
  {
    serviceUrl = settingsOfflineServiceUrl->value();
  }
  else
  {
    serviceUrl = settingsServiceUrl->value();
  }

  if ( serviceUrl.isEmpty() )
    return;

  QUrl url( serviceUrl );
  QUrlQuery query( url );
  query.removeAllQueryItems( "type" );
  query.removeAllQueryItems( "searchText" );
  query.removeAllQueryItems( "sr" );
  query.addQueryItem( "type", "locations" );
  query.addQueryItem( "searchText", string );
  query.addQueryItem( "sr", "4326" );
  if ( !query.hasQueryItem( "limit" ) )
  {
    query.addQueryItem( "limit", QString::number( sResultCountLimit ) );
  }
  url.setQuery( query );

  QNetworkRequest req( url );
  req.setRawHeader( "Referer", KadasSettingsTree::settingsSearchReferer->value().toUtf8() );

  // same pattern as kadaslocationsearchprovider.cpp
  QgsBlockingNetworkRequest blockingRequest;
  const QgsBlockingNetworkRequest::ErrorCode errorCode = blockingRequest.get( req, false, feedback );

  if ( feedback && feedback->isCanceled() )
    return;
  if ( errorCode != QgsBlockingNetworkRequest::NoError )
  {
    KadasDebugMsgLevel( QString( "World location search request failed: %1" ).arg( blockingRequest.errorMessage() ), 2 );
    return;
  }

  parseReply( blockingRequest.reply().content(), feedback );
}

void KadasWorldLocationSearchProvider::parseReply( const QByteArray &replyContent, QgsFeedback *feedback )
{
  QJsonParseError err;
  QJsonDocument doc = QJsonDocument::fromJson( replyContent, &err );
  if ( doc.isNull() )
  {
    KadasDebugMsgLevel( QString( "Parsing error: %1" ).arg( err.errorString() ), 2 );
    return;
  }
  QJsonObject resultMap = doc.object();
  const QJsonArray constResults = resultMap["results"].toArray();
  for ( const QJsonValue &item : constResults )
  {
    if ( feedback && feedback->isCanceled() )
      return;
    QJsonObject itemMap = item.toObject();
    QJsonObject itemAttrsMap = itemMap["attrs"].toObject();
    QString origin = itemAttrsMap["origin"].toString();
    QgsLocatorResult result;
    QVariantMap resultData;
    resultData[QStringLiteral( "pos" )] = QgsPointXY( itemAttrsMap["lon"].toDouble(), itemAttrsMap["lat"].toDouble() );
    result.group = mCategoryMap.contains( origin ) ? mCategoryMap[origin].first : origin;
    result.groupScore = mCategoryMap.contains( origin ) ? mCategoryMap[origin].second : 1;
    QString label = itemAttrsMap["label"].toString();
    label.replace( QRegularExpression( "<[^>]+>" ), "" ); // Remove HTML tags
    result.displayString = label;
    if ( itemAttrsMap.contains( "geometryGeoJSON" ) )
    {
      resultData[QStringLiteral( "geometry" )] = QJsonDocument( itemAttrsMap["geometryGeoJSON"].toObject() ).toJson( QJsonDocument::Compact );
    }
    if ( itemAttrsMap.contains( "boundingBox" ) )
    {
      static const thread_local QRegularExpression bboxRe( "BOX\\s*\\(\\s*(-?\\d+\\.?\\d*)\\s+(-?\\d+\\.?\\d*)\\s*,\\s*(-?\\d+\\.?\\d*)\\s+(-?\\d+\\.?\\d*)\\s*\\)", QRegularExpression::CaseInsensitiveOption );
      QRegularExpressionMatch match = bboxRe.match( itemAttrsMap["boundingBox"].toString() );
      if ( match.isValid() )
      {
        resultData[QStringLiteral( "bbox" )] = QgsRectangle( match.captured( 1 ).toDouble(), match.captured( 2 ).toDouble(), match.captured( 3 ).toDouble(), match.captured( 4 ).toDouble() );
      }
    }
    result.setUserData( resultData );
    emit resultFetched( result );
  }
}

void KadasWorldLocationSearchProvider::triggerResult( const QgsLocatorResult &result )
{
  QgsCoordinateTransform mapCanvasTransform( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ), mMapCanvas->mapSettings().destinationCrs(), QgsProject::instance() );
  QgsCoordinateTransform annotationLayerTransform;
  if ( QgsProject::instance()->mainAnnotationLayer()->crs().isValid() && QgsProject::instance()->mainAnnotationLayer()->crs() != mMapCanvas->mapSettings().destinationCrs() )
  {
    annotationLayerTransform = QgsCoordinateTransform( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ), QgsProject::instance()->mainAnnotationLayer()->crs(), QgsProject::instance() );
  }
  else
  {
    annotationLayerTransform = mapCanvasTransform;
  }

  QVariantMap data = result.userData().value<QVariantMap>();
  QgsPointXY pos = data.value( QStringLiteral( "pos" ) ).value<QgsPointXY>();
  QString geometry = data.value( QStringLiteral( "geometry" ) ).toString();
  QgsRectangle bbox = data.value( QStringLiteral( "bbox" ) ).value<QgsRectangle>();

  if ( !geometry.isEmpty() )
  {
    QString feature = QString( "{\"type\": \"FeatureCollection\", \"features\": [{\"type\": \"Feature\", \"geometry\": %1}]}" ).arg( geometry );
    QgsFeatureList features = QgsJsonUtils::stringToFeatureList( feature );
    if ( !features.isEmpty() && !features[0].geometry().isEmpty() )
    {
      QgsGeometry geometry = features[0].geometry();
      geometry.transform( annotationLayerTransform );
      switch ( features[0].geometry().type() )
      {
        case Qgis::GeometryType::Point:
        {
          QgsPoint pt = *qgsgeometry_cast<const QgsPoint *>( geometry.constGet() );
          QgsAnnotationMarkerItem *item = new QgsAnnotationMarkerItem( pt );

          QgsSvgMarkerSymbolLayer *symbolLayer = new QgsSvgMarkerSymbolLayer( QStringLiteral( ":/kadas/icons/pin_blue" ), 25 );
          symbolLayer->setVerticalAnchorPoint( Qgis::VerticalAnchorPoint::Bottom );
          item->setSymbol( new QgsMarkerSymbol( { symbolLayer } ) );
          item->setZIndex( 1 );
          mGeometryItemIds << QgsProject::instance()->mainAnnotationLayer()->addItem( item );
          break;
        }
        case Qgis::GeometryType::Line:
        {
          QgsCurve *curve = qgsgeometry_cast<QgsCurve *>( geometry.constGet()->clone() );
          QgsAnnotationLineItem *item = new QgsAnnotationLineItem( curve );
          item->setZIndex( 0 );
          mGeometryItemIds << QgsProject::instance()->mainAnnotationLayer()->addItem( item );
          break;
        }
        case Qgis::GeometryType::Polygon:
        {
          QgsCurvePolygon *poly = nullptr;
          if ( geometry.isMultipart() )
          {
            const QgsMultiSurface *ms = qgsgeometry_cast<const QgsMultiSurface *>( geometry.constGet() );
            for ( int p = 0; p < ms->numGeometries(); p++ )
            {
              poly = qgsgeometry_cast<QgsCurvePolygon *>( ms->geometryN( p )->clone() );
              QgsAnnotationPolygonItem *item = new QgsAnnotationPolygonItem( poly );
              item->setSymbol( KadasLocationSearchFilter::createPolygonSymbol() );
              item->setZIndex( 0 );
              mGeometryItemIds << QgsProject::instance()->mainAnnotationLayer()->addItem( item );
            }
          }
          else
          {
            poly = qgsgeometry_cast<QgsCurvePolygon *>( geometry.constGet()->clone() );
            QgsAnnotationPolygonItem *item = new QgsAnnotationPolygonItem( poly );
            item->setSymbol( KadasLocationSearchFilter::createPolygonSymbol() );
            item->setZIndex( 0 );
            mGeometryItemIds << QgsProject::instance()->mainAnnotationLayer()->addItem( item );
          }
          break;
        }
        case Qgis::GeometryType::Unknown:
        case Qgis::GeometryType::Null:
          break;
      }
    }
  }

  QgsPointXY itemPos = annotationLayerTransform.transform( pos );
  QgsAnnotationMarkerItem *item = new QgsAnnotationMarkerItem( QgsPoint( itemPos ) );
  QgsSvgMarkerSymbolLayer *symbolLayer = new QgsSvgMarkerSymbolLayer( QStringLiteral( ":/kadas/icons/pin_blue" ), 25 );
  symbolLayer->setVerticalAnchorPoint( Qgis::VerticalAnchorPoint::Bottom );
  item->setSymbol( new QgsMarkerSymbol( { symbolLayer } ) );
  item->setZIndex( 1 );
  mPinItemId = QgsProject::instance()->mainAnnotationLayer()->addItem( item );

  if ( !bbox.isNull() )
  {
    bbox = mapCanvasTransform.transform( bbox );
    mMapCanvas->setExtent( bbox );
  }
  else
  {
    QgsPointXY mapPos = mapCanvasTransform.transform( pos );
    mMapCanvas->setCenter( mapPos );
  }
}


void KadasWorldLocationSearchProvider::clearPreviousResults()
{
  if ( !mPinItemId.isEmpty() )
  {
    QgsProject::instance()->mainAnnotationLayer()->removeItem( mPinItemId );
    mPinItemId = QString();
  }
  for ( const QString &itemId : std::as_const( mGeometryItemIds ) )
  {
    QgsProject::instance()->mainAnnotationLayer()->removeItem( itemId );
  }
  mGeometryItemIds.clear();
}

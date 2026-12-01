/***************************************************************************
    kadasvbscatalogprovider.cpp
    ---------------------------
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

#include <QDir>
#include <QDomDocument>
#include <QDomNode>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QUrlQuery>

#include <qgis/qgscoordinatereferencesystem.h>
#include <qgis/qgsnetworkaccessmanager.h>
#include <qgis/qgsmimedatautils.h>
#include <qgis/qgssettings.h>

#include "kadas/core/kadaslogger.h"
#include "kadas/core/kadas.h"
#include "kadas/gui/kadascatalogbrowser.h"
#include "kadas/gui/catalog/kadasvbscatalogprovider.h"

KadasVBSCatalogProvider::KadasVBSCatalogProvider( const QString &baseUrl, KadasCatalogBrowser *browser, const QMap<QString, QString> & /*params*/ )
  : KadasCatalogProvider( browser )
  , mBaseUrl( baseUrl )
{}

void KadasVBSCatalogProvider::load()
{
  QString lang = Kadas::locale( true );
  mPendingTasks = 1;
  QString baseUrl = mBaseUrl;
  baseUrl.replace( "{lang}", lang );
  QUrl url( baseUrl );
  if ( QFileInfo( url.path() ).isRelative() )
  {
    url.setPath( QDir( Kadas::pkgDataPath() ).filePath( url.path() ) );
  }
  QUrlQuery query( url );
  query.addQueryItem( "lang", lang );
  query.addQueryItem( "timestamp", QString::number( QDateTime::currentSecsSinceEpoch() ) );
  url.setQuery( query );
  QNetworkRequest req( url );
  req.setRawHeader( "Referer", QgsSettings().value( "search/referer", "http://localhost" ).toByteArray() );
  KadasDebugMsgLevel( QString( "Requesting catalog from %1" ).arg( redactedUrl( url ) ), 1 );
  QNetworkReply *reply = QgsNetworkAccessManager::instance()->get( req );
  connect( reply, &QNetworkReply::finished, this, &KadasVBSCatalogProvider::replyFinished );
}

void KadasVBSCatalogProvider::replyFinished()
{
  QNetworkReply *reply = qobject_cast<QNetworkReply *>( QObject::sender() );
  if ( reply->error() != QNetworkReply::NoError )
  {
    KadasDebugError( QString( "Error retrieving catalog from %1: %2" ).arg( redactedUrl( reply->request().url() ), redactedErrorString( reply ) ) );
    mBrowser->reportLoadError( QString( "%1 (%2)" ).arg( redactedErrorString( reply ), reply->request().url().host() ) );
  }
  else
  {
    QVariantMap listData = QJsonDocument::fromJson( reply->readAll() ).object().toVariantMap();
    KadasDebugMsgLevel( QString( "Received %1 catalog entries from %2" ).arg( QString::number( listData["results"].toList().size() ), redactedUrl( reply->request().url() ) ), 1 );
    QMap<QString, EntryMap> wmtsLayers;
    QMap<QString, EntryMap> wmsLayers;
    QMap<QString, EntryMap> amsLayers;
    for ( const QVariant &resultData : listData["results"].toList() )
    {
      QVariantMap resultMap = resultData.toMap();
      if ( resultMap["type"].toString() == "wmts" )
      {
        wmtsLayers[resultMap["serviceUrl"].toString()]
          .insert( resultMap["layerName"].toString(), ResultEntry( resultMap["category"].toString(), resultMap["title"].toString(), resultMap["position"].toString(), resultMap["metadataUrl"].toString() ) );
      }
      else if ( resultMap["type"].toString() == "wms" )
      {
        wmsLayers[resultMap["serviceUrl"].toString()]
          .insert( resultMap["layerName"].toString(), ResultEntry( resultMap["category"].toString(), resultMap["title"].toString(), resultMap["position"].toString(), resultMap["metadataUrl"].toString() ) );
      }
      else if ( resultMap["type"].toString() == "ams" )
      {
        amsLayers[resultMap["serviceUrl"].toString()].insert(
          resultMap["layerName"].toString(),
          ResultEntry( resultMap["category"].toString(), resultMap["title"].toString(), resultMap["position"].toString(), resultMap["metadataUrl"].toString(), resultMap["flatten"].toBool() )
        );
      }
    }

    for ( const QString &wmtsUrl : wmtsLayers.keys() )
    {
      readWMTSCapabilities( wmtsUrl, wmtsLayers[wmtsUrl] );
    }
    for ( const QString &wmsUrl : wmsLayers.keys() )
    {
      readWMSCapabilities( wmsUrl, wmsLayers[wmsUrl] );
    }
    for ( const QString &amsUrl : amsLayers.keys() )
    {
      readAMSCapabilities( amsUrl, amsLayers[amsUrl] );
    }
  }
  reply->deleteLater();
  endTask();
}

void KadasVBSCatalogProvider::endTask()
{
  mPendingTasks -= 1;
  if ( mPendingTasks == 0 )
  {
    emit finished();
  }
}

void KadasVBSCatalogProvider::readWMTSCapabilities( const QString &wmtsUrl, const EntryMap &entries )
{
  mPendingTasks += 1;
  QNetworkRequest req( ( QUrl( wmtsUrl ) ) );
  QNetworkReply *reply = QgsNetworkAccessManager::instance()->get( req );
  reply->setProperty( "entries", QVariant::fromValue<void *>( reinterpret_cast<void *>( new EntryMap( entries ) ) ) );
  connect( reply, &QNetworkReply::finished, this, &KadasVBSCatalogProvider::readWMTSCapabilitiesDo );
}

void KadasVBSCatalogProvider::readWMTSCapabilitiesDo()
{
  QNetworkReply *reply = qobject_cast<QNetworkReply *>( QObject::sender() );
  reply->deleteLater();
  EntryMap *entries = reinterpret_cast<EntryMap *>( reply->property( "entries" ).value<void *>() );
  QString referer = QgsSettings().value( "search/referer", "http://localhost" ).toString();

  if ( reply->error() != QNetworkReply::NoError )
  {
    KadasDebugError( QString( "Error retrieving catalog capabilities from %1: %2" ).arg( redactedUrl( reply->request().url() ), redactedErrorString( reply ) ) );
    mBrowser->reportLoadError( QString( "%1 (%2)" ).arg( redactedErrorString( reply ), reply->request().url().host() ) );
  }
  else
  {
    QDomDocument doc;
    const QDomDocument::ParseResult parseResult = doc.setContent( reply->readAll() );
    if ( !parseResult )
    {
      // Only logged: the partially parsed document is still used, it contains all layers i.e. if there is content after the root element
      KadasDebugError( QString( "Error parsing catalog capabilities from %1: %2 (line %3, column %4)" )
                         .arg( redactedUrl( reply->request().url() ), parseResult.errorMessage )
                         .arg( parseResult.errorLine )
                         .arg( parseResult.errorColumn ) );
    }
    if ( !doc.isNull() )
    {
      QMap<QString, QString> tileMatrixSetMap = parseWMTSTileMatrixSets( doc );
      for ( const QDomNode &layerItem : childrenByTagName( doc.firstChildElement( "Capabilities" ).firstChildElement( "Contents" ), "Layer" ) )
      {
        QString layerid = layerItem.firstChildElement( "ows:Identifier" ).text();
        if ( entries->contains( layerid ) )
        {
          QString title;
          QMimeData *mimeData;
          const ResultEntry &entry = ( *entries )[layerid];
          parseWMTSLayerCapabilities( layerItem, tileMatrixSetMap, reply->request().url().toString(), entry.metadataUrl, QString( "&referer=%1" ).arg( referer ), title, layerid, QString(), mimeData );
          QStringList sortIndices = entry.sortIndices.split( "/" );
          mBrowser->addItem( getCategoryItem( entry.category.split( "/" ), sortIndices ), entry.title, sortIndices.isEmpty() ? -1 : sortIndices.last().toInt(), true, mimeData );
        }
      }
    }
  }

  delete entries;
  endTask();
}

void KadasVBSCatalogProvider::readWMSCapabilities( const QString &wmsUrl, const EntryMap &entries )
{
  mPendingTasks += 1;
  QNetworkRequest req( QUrl( wmsUrl + "?SERVICE=WMS&REQUEST=GetCapabilities&VERSION=1.3.0" ) );
  QNetworkReply *reply = QgsNetworkAccessManager::instance()->get( req );
  reply->setProperty( "url", wmsUrl );
  reply->setProperty( "entries", QVariant::fromValue<void *>( reinterpret_cast<void *>( new EntryMap( entries ) ) ) );
  connect( reply, &QNetworkReply::finished, this, &KadasVBSCatalogProvider::readWMSCapabilitiesDo );
}

void KadasVBSCatalogProvider::readWMSCapabilitiesDo()
{
  QNetworkReply *reply = qobject_cast<QNetworkReply *>( QObject::sender() );
  reply->deleteLater();
  EntryMap *entries = reinterpret_cast<EntryMap *>( reply->property( "entries" ).value<void *>() );
  QString url = reply->property( "url" ).toString();

  if ( reply->error() != QNetworkReply::NoError )
  {
    KadasDebugError( QString( "Error retrieving catalog capabilities from %1: %2" ).arg( redactedUrl( reply->request().url() ), redactedErrorString( reply ) ) );
    mBrowser->reportLoadError( QString( "%1 (%2)" ).arg( redactedErrorString( reply ), reply->request().url().host() ) );
  }
  else
  {
    QDomDocument doc;
    const QDomDocument::ParseResult parseResult = doc.setContent( reply->readAll() );
    if ( !parseResult )
    {
      // Only logged: the partially parsed document is still used, it contains all layers i.e. if there is content after the root element
      KadasDebugError( QString( "Error parsing catalog capabilities from %1: %2 (line %3, column %4)" )
                         .arg( redactedUrl( reply->request().url() ), parseResult.errorMessage )
                         .arg( parseResult.errorLine )
                         .arg( parseResult.errorColumn ) );
    }
    QStringList imgFormats = parseWMSFormats( doc );
    QStringList parentCrs;
    for ( const QDomNode &layerItem : childrenByTagName( doc.firstChildElement( "WMS_Capabilities" ).firstChildElement( "Capability" ), "Layer" ) )
    {
      searchMatchingWMSLayer( layerItem, *entries, url, imgFormats, parentCrs );
    }
  }

  delete entries;
  endTask();
}

void KadasVBSCatalogProvider::readAMSCapabilities( const QString &amsUrl, const EntryMap &entries )
{
  mPendingTasks += 1;
  QgsNetworkAccessManager *nam = QgsNetworkAccessManager::instance();
  QUrl url( amsUrl + "?f=json" );

  QNetworkRequest req( url );
  QNetworkReply *reply = nam->get( req );
  reply->setProperty( "url", amsUrl );
  reply->setProperty( "entries", QVariant::fromValue<void *>( reinterpret_cast<void *>( new EntryMap( entries ) ) ) );
  connect( reply, &QNetworkReply::finished, this, &KadasVBSCatalogProvider::readAMSCapabilitiesDo );
}

void KadasVBSCatalogProvider::readAMSCapabilitiesDo()
{
  QNetworkReply *reply = qobject_cast<QNetworkReply *>( QObject::sender() );
  reply->deleteLater();
  EntryMap *entries = reinterpret_cast<EntryMap *>( reply->property( "entries" ).value<void *>() );
  QString url = reply->property( "url" ).toString();

  if ( reply->error() != QNetworkReply::NoError )
  {
    KadasDebugError( QString( "Error retrieving catalog map service capabilities from %1: %2" ).arg( redactedUrl( reply->request().url() ), redactedErrorString( reply ) ) );
    mBrowser->reportLoadError( QString( "%1 (%2)" ).arg( redactedErrorString( reply ), reply->request().url().host() ) );
  }
  else
  {
    QVariantMap serviceInfoMap = QJsonDocument::fromJson( reply->readAll() ).object().toVariantMap();

    if ( !serviceInfoMap["error"].isNull() )
    {
      KadasDebugError( QString( "Error retrieving catalog map service capabilities from %1: %2" ).arg( redactedUrl( reply->request().url() ), serviceInfoMap["error"].toMap()["message"].toString() ) );
      mBrowser->reportLoadError( QString( "%1 (%2)" ).arg( serviceInfoMap["error"].toMap()["message"].toString(), reply->request().url().host() ) );
      delete entries;
      endTask();
      return;
    }

    // Parse spatial reference
    QVariantMap spatialReferenceMap = serviceInfoMap["spatialReference"].toMap();
    QString spatialReference = spatialReferenceMap["latestWkid"].toString();
    if ( spatialReference.isEmpty() )
    {
      spatialReference = spatialReferenceMap["wkid"].toString();
    }
    if ( spatialReference.isEmpty() )
    {
      spatialReference = spatialReferenceMap["wkt"].toString();
    }
    else
    {
      spatialReference = QString( "EPSG:%1" ).arg( spatialReference );
    }
    QgsCoordinateReferenceSystem crs;
    crs.createFromString( spatialReference );
    if ( crs.authid().startsWith( "USER:" ) )
    {
      crs.createFromString( "EPSG:4326" ); // If we can't recognize the SRS, fall back to WGS84
    }

    // Parse formats
    QSet<QString> filteredEncodings;
    QList<QByteArray> supportedFormats = QImageReader::supportedImageFormats();
    for ( const QString &encoding : serviceInfoMap["supportedImageFormatTypes"].toString().split( "," ) )
    {
      for ( const QByteArray &fmt : supportedFormats )
      {
        if ( encoding.startsWith( fmt, Qt::CaseInsensitive ) )
        {
          filteredEncodings.insert( encoding.toLower() );
        }
      }
    }

    // Parse sublayers
    QList<QVariantMap> sublayers;
    bool typeVector = true;
    for ( QVariant variant : serviceInfoMap["layers"].toList() )
    {
      QVariantMap entry = variant.toMap();
      QVariantMap sublayer;
      sublayer["id"] = entry["id"];
      sublayer["parentLayerId"] = entry["parentLayerId"];
      sublayer["name"] = entry["name"];
      sublayers.append( sublayer );

      // No mixing allowed: if one layer of the group is Raster -> use only raster
      if ( entry["type"] == "Raster Layer" )
      {
        typeVector = false;
      }
    }

    for ( const QString &layerName : entries->keys() )
    {
      QgsMimeDataUtils::Uri mimeDataUri;

      if ( typeVector && !KadasCatalogBrowser::sSettingLoadArcgiseatureserverLayersAsRaster->value() )
      {
        mimeDataUri.layerType = "vector";
        mimeDataUri.providerKey = "arcgisfeatureserver";
        mimeDataUri.uri = QString( "crs='%1' url='%2/0' layer='%3'" ).arg( crs.authid(), url, layerName );
      }
      else
      {
        mimeDataUri.layerType = "raster";
        mimeDataUri.providerKey = "arcgismapserver";
        QString format = filteredEncodings.isEmpty() || filteredEncodings.contains( "png" ) ? "png" : filteredEncodings.values().front();
        mimeDataUri.uri = QString( "crs='%1' format='%2' url='%3' layer='%4'" ).arg( crs.authid(), format, url, layerName );
      }

      const ResultEntry &entry = ( *entries )[layerName];
      mimeDataUri.name = entry.title;

      QMimeData *mimeData = QgsMimeDataUtils::encodeUriList( QgsMimeDataUtils::UriList() << mimeDataUri );
      mimeData->setProperty( "metadataUrl", entry.metadataUrl );
      if ( !entry.flatten )
      {
        QVariantList entrySublayers;
        for ( const QVariantMap &sublayer : sublayers )
        {
          if ( sublayer["id"].toInt() >= ( layerName.isEmpty() ? -1 : layerName.toInt() ) )
          {
            entrySublayers.append( sublayer );
          }
        }
        mimeData->setProperty( "sublayers", entrySublayers );
      }
      QStringList sortIndices = entry.sortIndices.split( "/" );
      mBrowser->addItem( getCategoryItem( entry.category.split( "/" ), sortIndices ), mimeDataUri.name, sortIndices.isEmpty() ? -1 : sortIndices.last().toInt(), true, mimeData );
    }
  }

  delete entries;
  endTask();
}

void KadasVBSCatalogProvider::searchMatchingWMSLayer( const QDomNode &layerItem, const EntryMap &entries, const QString &url, const QStringList &imgFormats, QStringList parentCrs )
{
  QString layerid = layerItem.firstChildElement( "Name" ).text();
  if ( entries.contains( layerid ) )
  {
    QMimeData *mimeData;
    const ResultEntry &entry = entries[layerid];
    QString title = layerItem.firstChildElement( "Title" ).text();
    if ( parseWMSLayerCapabilities( layerItem, title, imgFormats, parentCrs, url, entry.metadataUrl, QString(), mimeData ) )
    {
      QStringList sortIndices = entry.sortIndices.split( "/" );
      mBrowser->addItem( getCategoryItem( entry.category.split( "/" ), sortIndices ), entries[layerid].title, sortIndices.isEmpty() ? -1 : sortIndices.last().toInt(), true, mimeData );
    }
  }
  for ( const QDomNode &crsItem : childrenByTagName( layerItem.toElement(), "CRS" ) )
  {
    parentCrs.append( crsItem.toElement().text() );
  }
  QDomElement srsElement = layerItem.firstChildElement( "SRS" );
  if ( !srsElement.isNull() )
  {
    for ( const QString &authId : srsElement.text().split( "", Qt::SkipEmptyParts ) )
    {
      parentCrs.append( authId );
    }
  }
  for ( const QDomNode &subLayerItem : childrenByTagName( layerItem.toElement(), "Layer" ) )
  {
    searchMatchingWMSLayer( subLayerItem, entries, url, imgFormats, parentCrs );
  }
}

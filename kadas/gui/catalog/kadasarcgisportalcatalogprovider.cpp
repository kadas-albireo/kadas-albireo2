/***************************************************************************
    kadasarcgisportalcatalogprovider.cpp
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

#include <QDir>
#include <QDomDocument>
#include <QDomNode>
#include <QImageReader>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkRequest>
#include <QNetworkReply>
#include <QUrlQuery>
#include <QDebug>

#include <qgis/qgsapplication.h>
#include <qgis/qgsauthmanager.h>
#include <qgis/qgscoordinatereferencesystem.h>
#include <qgis/qgsnetworkaccessmanager.h>
#include <qgis/qgsmimedatautils.h>
#include <qgis/qgssettings.h>

#include "kadas/core/kadaslogger.h"
#include "kadas/core/kadas.h"
#include "kadas/gui/kadascatalogbrowser.h"
#include "kadas/gui/catalog/kadasarcgisportalcatalogprovider.h"

KadasArcGisPortalCatalogProvider::KadasArcGisPortalCatalogProvider( const QString &baseUrl, KadasCatalogBrowser *browser, const QMap<QString, QString> &params, const QString &authId )
  : KadasCatalogProvider( browser )
  , mBaseUrl( baseUrl )
  , mServicePreference( params.value( "preferred", "wms" ) )
  , mCatalogTag( params.value( "tag", "milcatalog" ) )
  , mAuthId( authId )
{
  QString lang = Kadas::locale( true );
  QFile isoTopics( QDir( Kadas::pkgDataPath() ).absoluteFilePath( QString( "catalog/isoTopics_%1.csv" ).arg( lang ) ) );
  if ( isoTopics.open( QIODevice::ReadOnly ) )
  {
    QStringList lines = QString::fromUtf8( isoTopics.readAll() ).replace( "\r", "" ).split( "\n" );
    for ( int line = 1, nLines = lines.size(); line < nLines; ++line ) // Skip first line (header)
    {
      QStringList fields = lines[line].split( ";" );
      if ( fields.length() >= 4 )
      {
        mIsoTopics.insert( fields[0], { fields[1] + "/" + fields[2], fields[3] } );
      }
    }
  }
}

//! Returns the url as string for logging, without the token parameter and password
static QString redactedUrl( const QUrl &url )
{
  QUrl redacted( url );
  QUrlQuery query( redacted );
  if ( query.hasQueryItem( "token" ) )
  {
    query.removeAllQueryItems( "token" );
    query.addQueryItem( "token", "xxx" );
    redacted.setQuery( query );
  }
  return redacted.toString( QUrl::RemovePassword );
}

//! Returns the text for logging, with the token parameter and password of the urls replaced, i.e. in a Qt error string which embeds the request url
static QString redactedText( QString text, const QList<QUrl> &urls )
{
  QSet<QString> secrets;
  for ( const QUrl &url : urls )
  {
    const QUrlQuery query( url );
    for ( QUrl::ComponentFormattingOptions format : { QUrl::FullyEncoded, QUrl::PrettyDecoded, QUrl::FullyDecoded } )
    {
      secrets.insert( query.queryItemValue( "token", format ) );
      secrets.insert( url.password( format ) );
    }
  }
  secrets.remove( QString() );
  for ( const QString &secret : std::as_const( secrets ) )
  {
    text.replace( secret, QStringLiteral( "xxx" ) );
  }
  return text;
}

void KadasArcGisPortalCatalogProvider::load()
{
  mLayers.clear();

  mPendingTasks = 1;
  QUrl url( mBaseUrl );
  QString lang = Kadas::locale( true ).toUpper();
  QUrlQuery query( url );
  query.addQueryItem( "lang", lang );
  query.addQueryItem( "timestamp", QString::number( QDateTime::currentSecsSinceEpoch() ) );
  url.setQuery( query );
  QNetworkRequest req( url );
  req.setRawHeader( "Referer", QgsSettings().value( "search/referer", "http://localhost" ).toByteArray() );
  updateNetworkRequest( req );
  KadasDebugMsgLevel( QString( "Requesting catalog from %1" ).arg( redactedUrl( req.url() ) ), 1 );
  QNetworkReply *reply = QgsNetworkAccessManager::instance()->get( req );
  connect( reply, &QNetworkReply::finished, this, &KadasArcGisPortalCatalogProvider::replyFinished );
}

void KadasArcGisPortalCatalogProvider::updateNetworkRequest( QNetworkRequest &req ) const
{
  if ( !mAuthId.isEmpty() && !QgsApplication::authManager()->updateNetworkRequest( req, mAuthId ) )
  {
    KadasDebugError( QString( "Could not add the authentication of auth config %1 to the request to %2, the request is sent unauthenticated" ).arg( mAuthId, redactedUrl( req.url() ) ) );
  }
}

bool KadasArcGisPortalCatalogProvider::replySucceeded( QNetworkReply *reply, const QString &what, bool reportError )
{
  if ( reply->error() == QNetworkReply::NoError )
  {
    return true;
  }

  // Details needed to tell apart why a server refuses a request, never the credentials themselves
  // Only the scheme of the Authorization header is logged, a header without scheme is the credential itself
  const QByteArray authHeader = reply->request().rawHeader( "Authorization" );
  const int authSchemeEnd = authHeader.indexOf( ' ' );
  const QString sentAuth = authHeader.isEmpty() ? QStringLiteral( "none" ) : authSchemeEnd > 0 ? QString::fromLatin1( authHeader.left( authSchemeEnd ) ) : QStringLiteral( "present (no scheme)" );
  const QString sentToken = QUrlQuery( reply->request().url() ).hasQueryItem( "token" ) ? QStringLiteral( "yes" ) : QStringLiteral( "no" );
  const QString challenge = QString::fromLatin1( reply->rawHeader( "WWW-Authenticate" ) );
  const QString protocol = reply->attribute( QNetworkRequest::Http2WasUsedAttribute ).toBool() ? QStringLiteral( "HTTP/2" ) : QStringLiteral( "HTTP/1.1" );
  // Qt error strings embed the full request url (i.e. "Error transferring <url> - server replied: ..."), servers may echo it in the body
  const QList<QUrl> urls { reply->request().url(), reply->url() };
  const QString errorString = redactedText( reply->errorString(), urls );
  const QString body = redactedText( QString::fromUtf8( reply->readAll().left( 300 ) ).simplified(), urls );
  KadasDebugError(
    QString( "Error retrieving %1 from %2: %3 (HTTP status %4, %5, sent Authorization: %6, sent token parameter: %7, WWW-Authenticate: '%8', reply: '%9')" )
      .arg( what, redactedUrl( reply->request().url() ), errorString, reply->attribute( QNetworkRequest::HttpStatusCodeAttribute ).toString(), protocol, sentAuth, sentToken, challenge, body )
  );
  if ( reportError )
  {
    mBrowser->reportLoadError( QString( "%1 (%2)" ).arg( errorString, reply->request().url().host() ) );
  }
  return false;
}

bool KadasArcGisPortalCatalogProvider::jsonReplySucceeded( const QVariantMap &json, QNetworkReply *reply, const QString &what, bool reportError )
{
  // ArcGIS reports errors (i.e. invalid token) with HTTP status 200 and an error object in the body
  if ( !json.value( "error" ).isNull() )
  {
    const QVariantMap error = json["error"].toMap();
    KadasDebugError( QString( "Error retrieving %1 from %2: server replied with error %3: %4 %5" )
                       .arg( what, redactedUrl( reply->request().url() ), error["code"].toString(), error["message"].toString(), error["details"].toStringList().join( ", " ) ) );
    if ( reportError )
    {
      mBrowser->reportLoadError( QString( "%1 %2 (%3)" ).arg( error["code"].toString(), error["message"].toString(), reply->request().url().host() ) );
    }
    return false;
  }
  return true;
}

void KadasArcGisPortalCatalogProvider::replyFinished()
{
  QNetworkReply *reply = qobject_cast<QNetworkReply *>( QObject::sender() );
  QUrl reqUrl = reply->request().url();
  QString detailBaseUrl = reqUrl.toString().replace( QRegularExpression( "/rest/search/?\?.*$" ), "/rest/content/items/" );
  bool lastRequest = true;
  QString nextStart;
  QString num;

  if ( replySucceeded( reply, QStringLiteral( "catalog" ) ) )
  {
    const QByteArray data = reply->readAll();
    QJsonParseError parseError;
    QVariantMap rootMap = QJsonDocument::fromJson( data, &parseError ).object().toVariantMap();
    if ( parseError.error != QJsonParseError::NoError )
    {
      KadasDebugError( QString( "Error parsing catalog from %1: %2. Reply starts with: %3" )
                         .arg( redactedUrl( reqUrl ), parseError.errorString(), redactedText( QString::fromUtf8( data.left( 500 ) ), { reqUrl, reply->url() } ) ) );
      mBrowser->reportLoadError( QString( "%1 (%2)" ).arg( parseError.errorString(), reqUrl.host() ) );
    }
    else if ( jsonReplySucceeded( rootMap, reply, QStringLiteral( "catalog" ) ) )
    {
      KadasDebugMsgLevel(
        QString( "Received %1 catalog entries from %2 (total %3)" ).arg( QString::number( rootMap["results"].toList().size() ), redactedUrl( reqUrl ), QString::number( rootMap["total"].toInt() ) ), 1
      );
    }

    for ( const QVariant &resultData : rootMap["results"].toList() )
    {
      QVariantMap resultMap = resultData.toMap();
      QString category;
      QString position;
      QString categoryId;
      for ( const QVariant &tagv : resultMap["tags"].toList() )
      {
        QString tag = tagv.toString();
        if ( tag.startsWith( mCatalogTag + ":", Qt::CaseInsensitive ) )
        {
          categoryId = tag;
          auto it = mIsoTopics.find( tag.mid( mCatalogTag.length() + 1 ).toUpper() );
          if ( it != mIsoTopics.end() )
          {
            category = it.value().category;
            position = it.value().sortIndices;
          }
          break;
        }
      }

      bool flatten = false;
      QString detailUrl = QString( "%1%2/data?f=json" ).arg( detailBaseUrl, resultMap["id"].toString() );
      ResultEntry entry( resultMap["url"].toString(), resultMap["id"].toString(), category, resultMap["title"].toString(), position, "", detailUrl, flatten );
      QString id = categoryId + ":" + resultMap["title"].toString();
      mLayers[id] = mLayers.value( id );
      mLayers[id][resultMap["type"].toString().toLower()] = entry;
    }

    // nextStart is -1 on the last page. It is missing on error replies, which must not be paged further.
    if ( rootMap.contains( "nextStart" ) && rootMap.contains( "num" ) && rootMap["nextStart"].toInt() >= 0 && rootMap["num"].toInt() >= 0 )
    {
      lastRequest = false;
      nextStart = rootMap["nextStart"].toString();
      num = rootMap["num"].toString();
    }
  }
  reply->deleteLater();
  if ( lastRequest )
  {
    KadasDebugMsgLevel( QString( "Catalog listing complete, loading details of %1 layers" ).arg( mLayers.size() ), 1 );
    QStringList typeOrder = { "vector tile service", "wmts", "map service", "wms" };
    int pos = 0;
    for ( const QString &entry : mServicePreference.split( "," ) )
    {
      int index = typeOrder.indexOf( entry.toLower() );
      if ( index != -1 )
      {
        typeOrder.removeAt( index );
        typeOrder.insert( pos, entry.toLower() );
      }
      ++pos;
    }
    QMap<QString, std::function<void( const ResultEntry & )>> typeHandlers;
    typeHandlers.insert( "vector tile service", [this]( const ResultEntry &entry ) { addVTSlayer( entry ); } );
    typeHandlers.insert( "map service", [this]( const ResultEntry &entry ) { readAMSCapabilities( entry ); } );
    typeHandlers.insert( "wmts", [this]( const ResultEntry &entry ) { readWMTSDetail( entry ); } );
    typeHandlers.insert( "wms", [this]( const ResultEntry &entry ) { readWMSDetail( entry ); } );

    for ( const auto &layerTypeMap : std::as_const( mLayers ) )
    {
      for ( const QString &type : typeOrder )
      {
        if ( layerTypeMap.contains( type ) )
        {
          const ResultEntry &entry = layerTypeMap[type];
          typeHandlers[type]( entry );
          break;
        }
      }
    }

    mLayers.clear();

    endTask();
  }
  else
  {
    QUrlQuery query( reqUrl );
    query.removeAllQueryItems( "start" );
    query.removeAllQueryItems( "num" );
    query.addQueryItem( "start", nextStart );
    query.addQueryItem( "num", num );
    reqUrl.setQuery( query );
    QNetworkRequest req( reqUrl );
    req.setRawHeader( "Referer", QgsSettings().value( "search/referer", "http://localhost" ).toByteArray() );
    updateNetworkRequest( req );
    KadasDebugMsgLevel( QString( "Requesting next catalog page from %1" ).arg( redactedUrl( reqUrl ) ), 2 );
    QNetworkReply *reply = QgsNetworkAccessManager::instance()->get( req );
    connect( reply, &QNetworkReply::finished, this, &KadasArcGisPortalCatalogProvider::replyFinished );
  }
}

void KadasArcGisPortalCatalogProvider::endTask()
{
  mPendingTasks -= 1;
  if ( mPendingTasks == 0 )
  {
    emit finished();
  }
}

void KadasArcGisPortalCatalogProvider::readWMTSDetail( const ResultEntry &entry )
{
  mPendingTasks += 1;
  QNetworkRequest req( entry.detailUrl );
  updateNetworkRequest( req );
  QNetworkReply *reply = QgsNetworkAccessManager::instance()->get( req );
  reply->setProperty( "entry", QVariant::fromValue<void *>( reinterpret_cast<void *>( new ResultEntry( entry ) ) ) );
  connect( reply, &QNetworkReply::finished, this, &KadasArcGisPortalCatalogProvider::readWMTSCapabilities );
}

void KadasArcGisPortalCatalogProvider::readWMTSCapabilities()
{
  QNetworkReply *reply = qobject_cast<QNetworkReply *>( QObject::sender() );
  reply->deleteLater();
  ResultEntry *entry = reinterpret_cast<ResultEntry *>( reply->property( "entry" ).value<void *>() );
  const QString what = QString( "WMTS details of catalog entry '%1'" ).arg( entry->title );
  if ( !replySucceeded( reply, what ) )
  {
    delete entry;
    endTask();
    return;
  }
  const QVariantMap rootMap = QJsonDocument::fromJson( reply->readAll() ).object().toVariantMap();
  if ( !jsonReplySucceeded( rootMap, reply, what ) )
  {
    delete entry;
    endTask();
    return;
  }
  QString layerIdentifier = rootMap["wmtsInfo"].toMap()["layerIdentifier"].toString();

  QString WMTSCapUrl = QString( entry->url ).replace( QRegularExpression( "/WMTS/.*$" ), "/WMTS/WMTSCapabilities.xml" );
  QNetworkRequest req( ( QUrl( WMTSCapUrl ) ) );
  updateNetworkRequest( req );
  QNetworkReply *capReply = QgsNetworkAccessManager::instance()->get( req );
  capReply->setProperty( "entry", QVariant::fromValue<void *>( reinterpret_cast<void *>( entry ) ) );
  capReply->setProperty( "layeridentifier", layerIdentifier );
  KadasDebugMsgLevel( QString( "Reading WMTS capabilities %1 for layer %2" ).arg( redactedUrl( QUrl( WMTSCapUrl ) ), layerIdentifier ), 2 );
  connect( capReply, &QNetworkReply::finished, this, &KadasArcGisPortalCatalogProvider::readWMTSCapabilitiesDo );
}

void KadasArcGisPortalCatalogProvider::readWMTSCapabilitiesDo()
{
  QNetworkReply *reply = qobject_cast<QNetworkReply *>( QObject::sender() );
  reply->deleteLater();
  ResultEntry *entry = reinterpret_cast<ResultEntry *>( reply->property( "entry" ).value<void *>() );
  QString layerIdentifier = reply->property( "layeridentifier" ).toString();
  QString referer = QgsSettings().value( "search/referer", "http://localhost" ).toString();

  if ( replySucceeded( reply, QString( "WMTS capabilities of catalog entry '%1'" ).arg( entry->title ) ) )
  {
    QDomDocument doc;
    const QDomDocument::ParseResult parseResult = doc.setContent( reply->readAll() );
    if ( !parseResult )
    {
      // Only logged: the partially parsed document is still used, it contains all layers i.e. if there is content after the root element
      KadasDebugError( QString( "Error parsing WMTS capabilities from %1 for catalog entry '%2': %3 (line %4, column %5)" )
                         .arg( redactedUrl( reply->request().url() ), entry->title, parseResult.errorMessage )
                         .arg( parseResult.errorLine )
                         .arg( parseResult.errorColumn ) );
    }
    if ( !doc.isNull() )
    {
      QDomNodeList layerItems = doc.firstChildElement( "Capabilities" ).firstChildElement( "Contents" ).elementsByTagName( "Layer" );
      QDomElement layerItem;
      for ( int i = 0, n = layerItems.size(); i < n; ++i )
      {
        if ( layerItems.at( i ).firstChildElement( "ows:Identifier" ).text() == layerIdentifier )
        {
          layerItem = layerItems.at( i ).toElement();
        }
      }
      if ( !layerItem.isNull() )
      {
        QMap<QString, QString> tileMatrixSetMap = parseWMTSTileMatrixSets( doc );
        QMimeData *mimeData = nullptr;
        parseWMTSLayerCapabilities( layerItem, tileMatrixSetMap, reply->request().url().toString(), "", QString( "&referer=%1" ).arg( referer ), entry->title, layerIdentifier, mAuthId, mimeData );
        QStringList sortIndices = entry->sortIndices.split( "/" );
        mBrowser->addItem( getCategoryItem( entry->category.split( "/" ), sortIndices ), entry->title, sortIndices.isEmpty() ? -1 : sortIndices.last().toInt(), true, mimeData );
      }
      else
      {
        KadasDebugMsgLevel( QString( "Layer '%1' of catalog entry '%2' not found in WMTS capabilities %3" ).arg( layerIdentifier, entry->title, redactedUrl( reply->request().url() ) ), 1 );
      }
    }
  }

  delete entry;
  endTask();
}

void KadasArcGisPortalCatalogProvider::readWMSDetail( const ResultEntry &entry )
{
  mPendingTasks += 1;
  QNetworkRequest req( entry.detailUrl );
  updateNetworkRequest( req );
  QNetworkReply *reply = QgsNetworkAccessManager::instance()->get( req );
  reply->setProperty( "entry", QVariant::fromValue<void *>( reinterpret_cast<void *>( new ResultEntry( entry ) ) ) );
  connect( reply, &QNetworkReply::finished, this, &KadasArcGisPortalCatalogProvider::readWMSCapabilities );
}

void KadasArcGisPortalCatalogProvider::readWMSCapabilities()
{
  QNetworkReply *reply = qobject_cast<QNetworkReply *>( QObject::sender() );
  reply->deleteLater();
  ResultEntry *entry = reinterpret_cast<ResultEntry *>( reply->property( "entry" ).value<void *>() );
  const QString what = QString( "WMS details of catalog entry '%1'" ).arg( entry->title );
  // Without details the root layer of the service is listed, so a failure here is only logged and does not make the catalog incomplete
  QString layerName;
  if ( replySucceeded( reply, what, false ) )
  {
    const QVariantMap rootMap = QJsonDocument::fromJson( reply->readAll() ).object().toVariantMap();
    if ( jsonReplySucceeded( rootMap, reply, what, false ) )
    {
      const QVariantList layers = rootMap["layers"].toList();
      if ( !layers.isEmpty() )
      {
        layerName = layers[0].toMap()["name"].toString();
      }
    }
  }
  if ( layerName.isEmpty() )
  {
    KadasDebugMsgLevel( QString( "No layer name in the WMS details of catalog entry '%1', using the root layer of the service" ).arg( entry->title ), 1 );
  }

  QNetworkRequest req( QUrl( entry->url + "?SERVICE=WMS&REQUEST=GetCapabilities&VERSION=1.3.0" ) );
  updateNetworkRequest( req );
  QNetworkReply *capReply = QgsNetworkAccessManager::instance()->get( req );
  capReply->setProperty( "entry", QVariant::fromValue<void *>( reinterpret_cast<void *>( entry ) ) );
  capReply->setProperty( "layername", layerName );
  KadasDebugMsgLevel( QString( "Reading WMS capabilities %1 for layer %2" ).arg( redactedUrl( req.url() ), layerName ), 2 );
  connect( capReply, &QNetworkReply::finished, this, &KadasArcGisPortalCatalogProvider::readWMSCapabilitiesDo );
}

void KadasArcGisPortalCatalogProvider::readWMSCapabilitiesDo()
{
  QNetworkReply *reply = qobject_cast<QNetworkReply *>( QObject::sender() );
  reply->deleteLater();
  ResultEntry *entry = reinterpret_cast<ResultEntry *>( reply->property( "entry" ).value<void *>() );
  QString layerName = reply->property( "layername" ).toString();
  QString url = entry->url;

  if ( replySucceeded( reply, QString( "WMS capabilities of catalog entry '%1'" ).arg( entry->title ) ) )
  {
    QDomDocument doc;
    const QDomDocument::ParseResult parseResult = doc.setContent( reply->readAll() );
    if ( !parseResult )
    {
      // Only logged: the partially parsed document is still used, it contains all layers i.e. if there is content after the root element
      KadasDebugError( QString( "Error parsing WMS capabilities from %1 for catalog entry '%2': %3 (line %4, column %5)" )
                         .arg( redactedUrl( reply->request().url() ), entry->title, parseResult.errorMessage )
                         .arg( parseResult.errorLine )
                         .arg( parseResult.errorColumn ) );
    }
    QStringList imgFormats = parseWMSFormats( doc );
    QStringList parentCrs;

    QDomElement layerItem;
    if ( layerName.isEmpty() )
    {
      layerItem = doc.firstChildElement( "WMS_Capabilities" ).firstChildElement( "Capability" ).firstChildElement( "Layer" );
      layerName = layerItem.firstChildElement( "Name" ).text();
    }
    else
    {
      QDomNodeList layerItems = doc.firstChildElement( "WMS_Capabilities" ).firstChildElement( "Capability" ).elementsByTagName( "Layer" );
      for ( int i = 0, n = layerItems.size(); i < n; ++i )
      {
        if ( layerItems.at( i ).firstChildElement( "Name" ).text() == layerName )
        {
          layerItem = layerItems.at( i ).toElement();
        }
      }
    }

    QMimeData *mimeData = nullptr;
    if ( !layerItem.isNull() && parseWMSLayerCapabilities( layerItem, entry->title, imgFormats, parentCrs, url, "", mAuthId, mimeData ) )
    {
      // Parse sublayers
      QVariantList sublayers;
      readWMSSublayers( layerItem, "-1", sublayers );
      mimeData->setProperty( "sublayers", sublayers );
      QStringList sortIndices = entry->sortIndices.split( "/" );
      mBrowser->addItem( getCategoryItem( entry->category.split( "/" ), sortIndices ), entry->title, sortIndices.isEmpty() ? -1 : sortIndices.last().toInt(), true, mimeData );
    }
    else
    {
      KadasDebugMsgLevel( QString( "Layer '%1' of catalog entry '%2' not found in WMS capabilities %3, or it has no CRS" ).arg( layerName, entry->title, redactedUrl( reply->request().url() ) ), 1 );
    }
  }

  delete entry;
  endTask();
}

void KadasArcGisPortalCatalogProvider::readWMSSublayers( const QDomElement &layerItem, const QString &parentName, QVariantList &sublayers )
{
  for ( const QDomNode &subLayerItem : childrenByTagName( layerItem, "Layer" ) )
  {
    QVariantMap sublayer;
    QString layerId = subLayerItem.firstChildElement( "Name" ).text();
    sublayer["id"] = layerId;
    sublayer["parentLayerId"] = parentName;
    sublayer["name"] = subLayerItem.firstChildElement( "Title" ).text();
    sublayers.prepend( sublayer );
    readWMSSublayers( subLayerItem.toElement(), layerId, sublayers );
  }
}

void KadasArcGisPortalCatalogProvider::readAMSCapabilities( const ResultEntry &entry )
{
  mPendingTasks += 1;
  QgsNetworkAccessManager *nam = QgsNetworkAccessManager::instance();
  QUrl url( entry.url + "?f=json" );

  QNetworkRequest req( url );
  updateNetworkRequest( req );
  KadasDebugMsgLevel( QString( "Reading map service capabilities %1 for catalog entry '%2'" ).arg( redactedUrl( req.url() ), entry.title ), 2 );
  QNetworkReply *reply = nam->get( req );
  reply->setProperty( "entry", QVariant::fromValue<void *>( reinterpret_cast<void *>( new ResultEntry( entry ) ) ) );
  connect( reply, &QNetworkReply::finished, this, &KadasArcGisPortalCatalogProvider::readAMSCapabilitiesDo );
}

void KadasArcGisPortalCatalogProvider::readAMSCapabilitiesDo()
{
  QNetworkReply *reply = qobject_cast<QNetworkReply *>( QObject::sender() );
  reply->deleteLater();
  ResultEntry *entry = reinterpret_cast<ResultEntry *>( reply->property( "entry" ).value<void *>() );
  QString url = entry->url;

  if ( replySucceeded( reply, QString( "map service capabilities of catalog entry '%1'" ).arg( entry->title ) ) )
  {
    QVariantMap serviceInfoMap = QJsonDocument::fromJson( reply->readAll() ).object().toVariantMap();

    if ( !jsonReplySucceeded( serviceInfoMap, reply, QString( "map service capabilities of catalog entry '%1'" ).arg( entry->title ) ) )
    {
      delete entry;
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
    QVariantList sublayers;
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

    QgsMimeDataUtils::Uri mimeDataUri;
    mimeDataUri.name = entry->title;

    if ( typeVector && !KadasCatalogBrowser::sSettingLoadArcgiseatureserverLayersAsRaster->value() )
    {
      mimeDataUri.layerType = "vector";
      mimeDataUri.providerKey = "arcgisfeatureserver";
      mimeDataUri.uri = QString( "crs='%1' url='%2' authcfg=%3" ).arg( crs.authid(), url, mAuthId );
    }
    else
    {
      mimeDataUri.layerType = "raster";
      mimeDataUri.providerKey = "arcgismapserver";
      QString format = filteredEncodings.isEmpty() || filteredEncodings.contains( "png32" ) ? "png32" : filteredEncodings.values().front();
      mimeDataUri.uri = QString( "crs='%1' format='%2' url='%3' layer='0' authcfg=%4" ).arg( crs.authid(), format, url, mAuthId );
    }

    QMimeData *mimeData = QgsMimeDataUtils::encodeUriList( QgsMimeDataUtils::UriList() << mimeDataUri );
    if ( !entry->flatten )
    {
      mimeData->setProperty( "sublayers", sublayers );
    }
    QStringList sortIndices = entry->sortIndices.split( "/" );
    mBrowser->addItem( getCategoryItem( entry->category.split( "/" ), sortIndices ), mimeDataUri.name, sortIndices.isEmpty() ? -1 : sortIndices.last().toInt(), true, mimeData );
  }

  delete entry;
  endTask();
}

void KadasArcGisPortalCatalogProvider::addVTSlayer( const ResultEntry &entry )
{
  QString gdiBaseUrl = QgsSettings().value( "kadas/gdiBaseUrl" ).toString();
  QString styleUrl = QString( "%1/sharing/rest/content/items/%2/resources/styles/root.json" ).arg( gdiBaseUrl, entry.id );
  QString metadataUrl = QStringLiteral( "%1/home/item.html?id=%2" ).arg( gdiBaseUrl, entry.id );
  QgsMimeDataUtils::Uri mimeDataUri;
  mimeDataUri.layerType = "vector";
  mimeDataUri.providerKey = "arcgisvectortileservice";
  mimeDataUri.name = entry.title;
  mimeDataUri.uri = QStringLiteral( "serviceType=arcgis&styleUrl=%1&type=xyz&url=%2" ).arg( styleUrl, entry.url );
  QMimeData *mimeData = QgsMimeDataUtils::encodeUriList( QgsMimeDataUtils::UriList() << mimeDataUri );
  mimeData->setProperty( "metadataUrl", metadataUrl );
  mimeData->setProperty( "authcfg", mAuthId );

  QStringList sortIndices = entry.sortIndices.split( "/" );
  mBrowser->addItem( getCategoryItem( entry.category.split( "/" ), sortIndices ), entry.title, sortIndices.isEmpty() ? -1 : sortIndices.last().toInt(), true, mimeData );
}

/***************************************************************************
    kadascatalogprovider.cpp
    ------------------------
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

#include <QDomDocument>
#include <QDomElement>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QNetworkReply>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <QUrlQuery>
#include <QXmlStreamReader>

#include <qgis/qgscoordinatereferencesystem.h>
#include <qgis/qgsmimedatautils.h>
#include <qgis/qgsnetworkaccessmanager.h>
#include <qgis/qgslogger.h>

#include "kadas/core/kadaslogger.h"
#include "kadas/gui/kadascatalogbrowser.h"
#include "kadas/gui/kadascatalogprovider.h"


KadasCatalogProvider::KadasCatalogProvider( KadasCatalogBrowser *browser )
  : QObject( browser ), mBrowser( browser )
{}

bool KadasCatalogProvider::isCredentialQueryKey( const QString &key )
{
  static const QStringList sCredentialKeys { "token", "access_token", "refresh_token", "apikey", "api_key", "key", "password", "pwd", "client_secret" };
  return sCredentialKeys.contains( key, Qt::CaseInsensitive );
}

QString KadasCatalogProvider::redactedUrl( const QUrl &url )
{
  QUrl redacted( url );
  QUrlQuery query( redacted );
  QStringList credentialKeys;
  for ( const QPair<QString, QString> &item : query.queryItems() )
  {
    if ( isCredentialQueryKey( item.first ) && !credentialKeys.contains( item.first ) )
    {
      credentialKeys.append( item.first );
    }
  }
  if ( !credentialKeys.isEmpty() )
  {
    for ( const QString &key : std::as_const( credentialKeys ) )
    {
      query.removeAllQueryItems( key );
      query.addQueryItem( key, "xxx" );
    }
    redacted.setQuery( query );
  }
  return redacted.toString( QUrl::RemovePassword );
}

QString KadasCatalogProvider::redactedText( QString text, const QList<QUrl> &urls )
{
  QSet<QString> secrets;
  for ( const QUrl &url : urls )
  {
    const QUrlQuery query( url );
    for ( QUrl::ComponentFormattingOptions format : { QUrl::FullyEncoded, QUrl::PrettyDecoded, QUrl::FullyDecoded } )
    {
      for ( const QPair<QString, QString> &item : query.queryItems() )
      {
        if ( isCredentialQueryKey( item.first ) )
        {
          for ( const QString &value : query.allQueryItemValues( item.first, format ) )
          {
            secrets.insert( value );
          }
        }
      }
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

QString KadasCatalogProvider::redactedErrorString( QNetworkReply *reply )
{
  return redactedText( reply->errorString(), { reply->request().url(), reply->url() } );
}

QNetworkReply *KadasCatalogProvider::sendRequest( const QNetworkRequest &request )
{
  QNetworkReply *reply = QgsNetworkAccessManager::instance()->get( request );
  // Qt5 doesn't tell when the request was sent (QNetworkReply::requestSent is Qt >= 6.3).
  // A completed TLS handshake proves that the connection was established, plain HTTP requests are never marked as sent.
  connect( reply, &QNetworkReply::encrypted, reply, [reply] { reply->setProperty( REQUEST_SENT_PROPERTY, true ); } );
  return reply;
}

bool KadasCatalogProvider::isHostUnreachable( QNetworkReply *reply )
{
  switch ( reply->error() )
  {
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::ConnectionRefusedError:
    // The connection could not be established in time
    case QNetworkReply::TimeoutError:
      return true;
    // Aborted by QgsNetworkAccessManager on timeout: unreachable only if the connection was never established
    case QNetworkReply::OperationCanceledError:
      return !reply->property( REQUEST_SENT_PROPERTY ).toBool();
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError:
    // i.e. network unreachable
    case QNetworkReply::UnknownNetworkError:
    case QNetworkReply::ProxyConnectionRefusedError:
    case QNetworkReply::ProxyNotFoundError:
    case QNetworkReply::ProxyTimeoutError:
      return true;
    default:
      return false;
  }
}

void KadasCatalogProvider::reportReplyError( QNetworkReply *reply )
{
  mBrowser->reportLoadError( QString( "%1 (%2)" ).arg( redactedErrorString( reply ), reply->request().url().host() ), isHostUnreachable( reply ) );
}

QString KadasCatalogProvider::replyStart( QNetworkReply *reply, const QByteArray &data )
{
  return redactedText( QString::fromUtf8( data.left( 300 ) ).simplified(), { reply->request().url(), reply->url() } );
}

bool KadasCatalogProvider::parseJsonReply( QNetworkReply *reply, const QString &what, QVariantMap &json, bool reportError )
{
  const QByteArray data = reply->readAll();
  QJsonParseError parseError;
  const QJsonDocument doc = QJsonDocument::fromJson( data, &parseError );
  QString error;
  if ( parseError.error != QJsonParseError::NoError )
  {
    error = parseError.errorString();
  }
  else if ( !doc.isObject() )
  {
    error = QStringLiteral( "reply is not a JSON object" );
  }
  if ( !error.isEmpty() )
  {
    KadasDebugError( QString( "Error parsing %1 from %2: %3 (content type '%4', reply: '%5')" )
                       .arg( what, redactedUrl( reply->request().url() ), error, reply->header( QNetworkRequest::ContentTypeHeader ).toString(), replyStart( reply, data ) ) );
    if ( reportError )
    {
      mBrowser->reportLoadError( QString( "%1 (%2)" ).arg( tr( "Invalid reply: %1" ).arg( error ), reply->request().url().host() ) );
    }
    json.clear();
    return false;
  }
  json = doc.object().toVariantMap();
  return true;
}

bool KadasCatalogProvider::jsonReplySucceeded( const QVariantMap &json, QNetworkReply *reply, const QString &what, bool reportError )
{
  if ( json.value( "error" ).isNull() )
  {
    return true;
  }
  // The message and details may echo the request url
  const QList<QUrl> urls { reply->request().url(), reply->url() };
  const QVariantMap error = json["error"].toMap();
  const QString code = error["code"].toString();
  const QString message = redactedText( error["message"].toString(), urls );
  const QString details = redactedText( error["details"].toStringList().join( ", " ), urls );
  KadasDebugError( QString( "Error retrieving %1 from %2: server replied with error %3: %4 %5" ).arg( what, redactedUrl( reply->request().url() ), code, message, details ) );
  if ( reportError )
  {
    mBrowser->reportLoadError( QString( "%1 %2 (%3)" ).arg( code, message, reply->request().url().host() ) );
  }
  return false;
}

bool KadasCatalogProvider::rootElementComplete( const QByteArray &data )
{
  QXmlStreamReader reader( data );
  // Like QDomDocument::setContent without namespace processing
  reader.setNamespaceProcessing( false );
  int depth = 0;
  while ( !reader.atEnd() )
  {
    const QXmlStreamReader::TokenType token = reader.readNext();
    if ( token == QXmlStreamReader::StartElement )
    {
      depth += 1;
    }
    else if ( token == QXmlStreamReader::EndElement )
    {
      depth -= 1;
      if ( depth == 0 )
      {
        return true;
      }
    }
  }
  return false;
}

bool KadasCatalogProvider::parseCapabilitiesReply( QNetworkReply *reply, const QString &what, const QString &rootElement, QDomDocument &doc, bool reportError )
{
  const QByteArray data = reply->readAll();
  QString errorMessage;
  int errorLine = 0;
  int errorColumn = 0;
  const bool parseResult = doc.setContent( data, &errorMessage, &errorLine, &errorColumn );
  if ( !parseResult )
  {
    KadasDebugError( QString( "Error parsing %1 from %2: %3 (line %4, column %5)" )
                       .arg( what, redactedUrl( reply->request().url() ), errorMessage, QString::number( errorLine ), QString::number( errorColumn ) ) );
  }
  if ( doc.firstChildElement( rootElement ).isNull() )
  {
    const QString rootName = doc.documentElement().tagName();
    KadasDebugError( QString( "Error parsing %1 from %2: expected root element '%3', got '%4' (content type '%5', reply: '%6')" )
                       .arg( what, redactedUrl( reply->request().url() ), rootElement, rootName, reply->header( QNetworkRequest::ContentTypeHeader ).toString(), replyStart( reply, data ) ) );
    if ( reportError )
    {
      mBrowser->reportLoadError( QString( "%1 (%2)" ).arg( tr( "Invalid capabilities" ), reply->request().url().host() ) );
    }
    return false;
  }
  // Content after the root element (i.e. a warning appended by the server) leaves all layers parsed, it is only logged.
  // An error within the root element cuts the document: the layers before it are still listed, the ones after it are missing.
  if ( !parseResult && !rootElementComplete( data ) && reportError )
  {
    mBrowser->reportLoadError( QString( "%1 (%2)" ).arg( tr( "Invalid capabilities" ), reply->request().url().host() ) );
  }
  return true;
}

QList<QDomNode> KadasCatalogProvider::childrenByTagName( const QDomElement &element, const QString &tagName ) const
{
  QDomElement el = element.firstChildElement( tagName );
  QList<QDomNode> children;
  while ( !el.isNull() )
  {
    children.append( el );
    el = el.nextSiblingElement( tagName );
  }
  return children;
}

QMap<QString, QString> KadasCatalogProvider::parseWMTSTileMatrixSets( const QDomDocument &doc ) const
{
  QMap<QString, QString> tileMatrixSetMap;
  for ( const QDomNode &tileMatrixSet : childrenByTagName( doc.firstChildElement( "Capabilities" ).firstChildElement( "Contents" ), "TileMatrixSet" ) )
  {
    QString identifier = tileMatrixSet.firstChildElement( "ows:Identifier" ).text();
    QgsCoordinateReferenceSystem crs;
    crs.createFromOgcWmsCrs( tileMatrixSet.firstChildElement( "ows:SupportedCRS" ).text() );
    tileMatrixSetMap.insert( identifier, crs.authid() );
  }
  return tileMatrixSetMap;
}

void KadasCatalogProvider::parseWMTSLayerCapabilities( const QDomNode &layerItem, const QMap<QString, QString> &tileMatrixSetMap, const QString &url, const QString &layerInfoUrl, const QString &extraParams, QString &title, QString &layerid, const QString &authCfg, QMimeData *&mimeData ) const
{
  layerid = layerItem.firstChildElement( "ows:Identifier" ).text();
  QString imgFormat = layerItem.firstChildElement( "Format" ).text();
  QString tileMatrixSet = layerItem.firstChildElement( "TileMatrixSetLink" ).firstChildElement( "TileMatrixSet" ).text();
  QString styleId = layerItem.firstChildElement( "Style" ).firstChildElement( "ows:Identifier" ).text();
  QString supportedCrs = tileMatrixSetMap[tileMatrixSet];
  QString dimensionParams = "";

  for ( const QDomNode &dim : childrenByTagName( layerItem.toElement(), "Dimension" ) )
  {
    QString dimId = dim.firstChildElement( "ows:Identifier" ).text();
    QString dimVal = dim.firstChildElement( "Default" ).text();
    dimensionParams += dimId + "%3D" + dimVal;
  }

  QgsMimeDataUtils::Uri mimeDataUri;
  mimeDataUri.layerType = "raster";
  mimeDataUri.providerKey = "wms";
  mimeDataUri.name = title;
  mimeDataUri.supportedCrs.append( supportedCrs );
  mimeDataUri.supportedFormats.append( imgFormat );
  mimeDataUri.uri = QString(
                      "contextualWMSLegend=0&featureCount=10&dpiMode=7&SmoothPixmapTransform=1"
                      "&authCfg=%8"
                      "&layers=%1&crs=%2&format=%3&tileMatrixSet=%4"
                      "&styles=%5&url=%6%7"
  )
                      .arg( layerid, supportedCrs, imgFormat, tileMatrixSet, styleId, url, extraParams, authCfg );
  mimeDataUri.uri += "&tileDimensions=" + dimensionParams; // Add this last because it contains % (from %3D) which confuses .arg
  mimeData = QgsMimeDataUtils::encodeUriList( QgsMimeDataUtils::UriList() << mimeDataUri );
  mimeData->setProperty( "metadataUrl", layerInfoUrl );
}

QStringList KadasCatalogProvider::parseWMSFormats( const QDomDocument &doc ) const
{
  QStringList formats;
  QDomElement getMapItem = doc.firstChildElement( "WMS_Capabilities" )
                             .firstChildElement( "Capability" )
                             .firstChildElement( "Request" )
                             .firstChildElement( "GetMap" );
  for ( const QDomNode &formatItem : childrenByTagName( getMapItem, "Format" ) )
  {
    formats.append( formatItem.toElement().text() );
  }
  return formats;
}

QString KadasCatalogProvider::parseWMSNestedLayer( const QDomNode &layerItem ) const
{
  QString subLayerParams;
  for ( const QDomNode &subLayerItem : childrenByTagName( layerItem.toElement(), "Layer" ) )
  {
    QString subLayerName = subLayerItem.firstChildElement( "Name" ).toElement().text();
    subLayerParams += "&layers=" + subLayerName;
    subLayerParams += "&styles=";
    subLayerParams += parseWMSNestedLayer( subLayerItem );
  }
  return subLayerParams;
}

QStringList KadasCatalogProvider::parseWMSLayerCrs( const QDomElement &layerItem )
{
  QStringList crs;
  for ( QDomElement element = layerItem.firstChildElement(); !element.isNull(); element = element.nextSiblingElement() )
  {
    if ( element.tagName() == QLatin1String( "CRS" ) || element.tagName() == QLatin1String( "SRS" ) )
    {
      crs.append( element.text().split( QRegularExpression( QStringLiteral( "\\s+" ) ), Qt::SkipEmptyParts ) );
    }
  }
  return crs;
}

bool KadasCatalogProvider::parseWMSLayerCapabilities(
  const QDomNode &layerItem, const QString &title, const QStringList &imgFormats, const QStringList &parentCrs, const QString &url, const QString &layerInfoUrl, const QString &authCfg, QMimeData *&mimeData
) const
{
  QString layerid = layerItem.firstChildElement( "Name" ).text();
  QString subLayerParams = QString( "&layers=%1&styles=" ).arg( layerid );
  QStringList supportedCrs = parseWMSLayerCrs( layerItem.toElement() );
  if ( supportedCrs.isEmpty() )
  {
    supportedCrs.append( parentCrs );
  }
  if ( supportedCrs.isEmpty() )
  {
    // WMS layers inherit the CRS of their ancestors, i.e. the coordinate grid layers of wms.geo.admin.ch only have the CRS of the root layer
    for ( QDomElement ancestor = layerItem.parentNode().toElement(); ancestor.tagName() == QLatin1String( "Layer" ); ancestor = ancestor.parentNode().toElement() )
    {
      supportedCrs.append( parseWMSLayerCrs( ancestor ) );
    }
    supportedCrs.removeDuplicates();
  }
  if ( supportedCrs.isEmpty() )
  {
    // Don't list layer if not crs is found
    return false;
  }

  // Prefer png or jpeg. Without any GetMap format in the capabilities (i.e. partially parsed)
  QString imgFormat = imgFormats.value( 0, QStringLiteral( "image/png" ) );
  if ( imgFormats.contains( "image/png" ) )
  {
    imgFormat = "image/png";
  }
  else if ( imgFormats.contains( "image/jpeg" ) )
  {
    imgFormat = "image/jpeg";
  }

  QgsMimeDataUtils::Uri mimeDataUri;
  mimeDataUri.layerType = "raster";
  mimeDataUri.providerKey = "wms";
  mimeDataUri.name = title;
  mimeDataUri.supportedCrs = supportedCrs;
  mimeDataUri.supportedFormats = imgFormats;
  mimeDataUri.uri = QString(
                      "contextualWMSLegend=0&featureCount=10&dpiMode=7"
                      "&authCfg=%5"
                      "&IgnoreReportedLayerExtents=1&crs=%1&format=%2"
                      "%3&url=%4"
  )
                      .arg( supportedCrs[0], imgFormat, subLayerParams, url, authCfg );
  mimeData = QgsMimeDataUtils::encodeUriList( QgsMimeDataUtils::UriList() << mimeDataUri );
  mimeData->setProperty( "metadataUrl", layerInfoUrl );
  return true;
}

QStandardItem *KadasCatalogProvider::getCategoryItem( const QStringList &titles, const QStringList &sortIndices )
{
  QStandardItem *cat = 0;
  int n = titles.size();
  int m = sortIndices.size();
  for ( int i = 0; i < n; ++i )
  {
    cat = mBrowser->addItem( cat, titles[i], i < m ? sortIndices[i].toInt() : -1 );
  }
  return cat;
}

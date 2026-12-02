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

#include <qgis/qgscoordinatereferencesystem.h>
#include <qgis/qgsmimedatautils.h>
#include <qgis/qgslogger.h>

#include "kadas/core/kadaslogger.h"
#include "kadas/gui/kadascatalogbrowser.h"
#include "kadas/gui/kadascatalogprovider.h"


KadasCatalogProvider::KadasCatalogProvider( KadasCatalogBrowser *browser )
  : QObject( browser )
  , mBrowser( browser )
{}

QString KadasCatalogProvider::redactedUrl( const QUrl &url )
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

QString KadasCatalogProvider::redactedText( QString text, const QList<QUrl> &urls )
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

QString KadasCatalogProvider::redactedErrorString( QNetworkReply *reply )
{
  return redactedText( reply->errorString(), { reply->request().url(), reply->url() } );
}

bool KadasCatalogProvider::isHostUnreachable( QNetworkReply *reply )
{
  switch ( reply->error() )
  {
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::TimeoutError:
    // QgsNetworkAccessManager aborts requests on timeout
    case QNetworkReply::OperationCanceledError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError:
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

static QString replyStart( QNetworkReply *reply, const QByteArray &data )
{
  return KadasCatalogProvider::redactedText( QString::fromUtf8( data.left( 300 ) ).simplified(), { reply->request().url(), reply->url() } );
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

bool KadasCatalogProvider::parseCapabilitiesReply( QNetworkReply *reply, const QString &what, const QString &rootElement, QDomDocument &doc, bool reportError )
{
  const QByteArray data = reply->readAll();
  const QDomDocument::ParseResult parseResult = doc.setContent( data );
  if ( !parseResult )
  {
    // Only logged: the partially parsed document is still used, it contains all layers i.e. if there is content after the root element
    KadasDebugError( QString( "Error parsing %1 from %2: %3 (line %4, column %5)" )
                       .arg( what, redactedUrl( reply->request().url() ), parseResult.errorMessage, QString::number( parseResult.errorLine ), QString::number( parseResult.errorColumn ) ) );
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

void KadasCatalogProvider::parseWMTSLayerCapabilities(
  const QDomNode &layerItem,
  const QMap<QString, QString> &tileMatrixSetMap,
  const QString &url,
  const QString &layerInfoUrl,
  const QString &extraParams,
  QString &title,
  QString &layerid,
  const QString &authCfg,
  QMimeData *&mimeData
) const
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
                      .arg( layerid )
                      .arg( supportedCrs )
                      .arg( imgFormat )
                      .arg( tileMatrixSet )
                      .arg( styleId )
                      .arg( url )
                      .arg( extraParams )
                      .arg( authCfg );
  mimeDataUri.uri += "&tileDimensions=" + dimensionParams; // Add this last because it contains % (from %3D) which confuses .arg
  mimeData = QgsMimeDataUtils::encodeUriList( QgsMimeDataUtils::UriList() << mimeDataUri );
  mimeData->setProperty( "metadataUrl", layerInfoUrl );
}

QStringList KadasCatalogProvider::parseWMSFormats( const QDomDocument &doc ) const
{
  QStringList formats;
  QDomElement getMapItem = doc.firstChildElement( "WMS_Capabilities" ).firstChildElement( "Capability" ).firstChildElement( "Request" ).firstChildElement( "GetMap" );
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

  QString imgFormat = imgFormats[0];
  // Prefer png or jpeg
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
                      .arg( supportedCrs[0] )
                      .arg( imgFormat )
                      .arg( subLayerParams )
                      .arg( url )
                      .arg( authCfg );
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

/***************************************************************************
    kadascatalogprovider.h
    ----------------------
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

#ifndef KADASCATALOGPROVIDER_H
#define KADASCATALOGPROVIDER_H

#include <QObject>
#include <QMap>
#include <QVariantMap>

#include "kadas/core/kadas.h"

#include "kadas/gui/kadas_gui.h"

class QDomDocument;
class QDomElement;
class QDomNode;
class QMimeData;
class QNetworkReply;
class QNetworkRequest;
class QStandardItem;
class QUrl;
class KadasCatalogBrowser;


class KADAS_GUI_EXPORT KadasCatalogProvider : public QObject
{
    Q_OBJECT
  public:
    KadasCatalogProvider( KadasCatalogBrowser *browser );
    virtual void load() = 0;

    //! Returns \a url as string for logging, without the credential parameters (i.e. token, access_token, apikey) and password
    static QString redactedUrl( const QUrl &url ) SIP_SKIP;
    //! Returns \a text for logging, with the credential parameters and password of \a urls replaced, i.e. in a Qt error string which embeds the request url
    static QString redactedText( QString text, const QList<QUrl> &urls ) SIP_SKIP;
    //! Returns the error string of \a reply, which embeds the request url, with the credential parameters and password replaced
    static QString redactedErrorString( QNetworkReply *reply ) SIP_SKIP;

  signals:
    void finished();

  protected:
    KadasCatalogBrowser *mBrowser;

    /**
     * Parses the body of \a reply as a JSON object into \a json.
     * A body which is not a JSON object (i.e. an HTML login page of a proxy returned with HTTP status 200) is logged
     * and, if \a reportError is set, reported to the browser. Returns false in that case.
     */
    bool parseJsonReply( QNetworkReply *reply, const QString &what, QVariantMap &json, bool reportError = true ) SIP_SKIP;
    /**
     * Returns TRUE if the ArcGIS \a json reply contains no error object.
     * ArcGIS reports errors (i.e. an invalid token) with HTTP status 200 and an error object in the body, which is logged
     * and, if \a reportError is set, reported to the browser.
     */
    bool jsonReplySucceeded( const QVariantMap &json, QNetworkReply *reply, const QString &what, bool reportError = true ) SIP_SKIP;
    /**
     * Parses the body of \a reply as XML into \a doc.
     * Content after the root element (i.e. a warning appended by the server) is only logged, the document still contains all layers.
     * A parse error within the root element cuts the document there: the layers before it are still listed and, if \a reportError is set,
     * the error is reported to the browser, since the layers after it are missing.
     * A document without the \a rootElement (i.e. an HTML login page of a proxy returned with HTTP status 200) is logged
     * and, if \a reportError is set, reported to the browser. Returns false in that case.
     */
    bool parseCapabilitiesReply( QNetworkReply *reply, const QString &what, const QString &rootElement, QDomDocument &doc, bool reportError = true ) SIP_SKIP;

    /**
     * Sends a GET \a request with QgsNetworkAccessManager.
     * The reply remembers whether the request was sent, which isHostUnreachable() needs to classify a request aborted on timeout.
     * With Qt5 only an established TLS connection is detected: a plain HTTP request aborted on timeout always counts as unreachable.
     */
    QNetworkReply *sendRequest( const QNetworkRequest &request ) SIP_SKIP;
    //! Reports the network error of \a reply to the browser, telling apart a server which could not be reached
    void reportReplyError( QNetworkReply *reply ) SIP_SKIP;
    /**
     * Returns TRUE if \a reply failed because its server could not be reached, i.e. without network.
     * QgsNetworkAccessManager aborts requests on timeout: if the request was never sent, the connection could not be established
     * (i.e. a firewall dropping the packets), which counts as unreachable. A server which received the request but didn't answer in time doesn't.
     * This requires the request to be sent with sendRequest().
     */
    static bool isHostUnreachable( QNetworkReply *reply ) SIP_SKIP;

    //! Property set on the replies of sendRequest() once their request was sent
    static constexpr const char *REQUEST_SENT_PROPERTY = "kadasCatalogRequestSent" SIP_SKIP;

    QList<QDomNode> childrenByTagName( const QDomElement &element, const QString &tagName ) const;
    QMap<QString, QString> parseWMTSTileMatrixSets( const QDomDocument &doc ) const;
    void parseWMTSLayerCapabilities( const QDomNode &layerItem, const QMap<QString, QString> &tileMatrixSetMap, const QString &url, const QString &layerInfoUrl, const QString &extraParams, QString &title, QString &layerid, const QString &authCfg, QMimeData *&mimeData ) const;
    QStringList parseWMSFormats( const QDomDocument &doc ) const;
    //! Returns the CRS declared by the WMS \a layerItem itself, from its CRS (WMS 1.3.0) and SRS (WMS 1.1.1, possibly several separated by whitespace) elements
    static QStringList parseWMSLayerCrs( const QDomElement &layerItem ) SIP_SKIP;
    QString parseWMSNestedLayer( const QDomNode &layerItem ) const;
    bool parseWMSLayerCapabilities( const QDomNode &layerItem, const QString &title, const QStringList &imgFormats, const QStringList &parentCrs, const QString &url, const QString &layerInfoUrl, const QString &authCfg, QMimeData *&mimeData ) const;
    QStandardItem *getCategoryItem( const QStringList &titles, const QStringList &sortIndices );

#ifndef SIP_RUN
    struct ResultEntry
    {
        ResultEntry() {}
        ResultEntry( const QString &_id, const QString &_category, const QString &_sortIndices )
          : id( _id )
          , category( _category )
          , sortIndices( _sortIndices )
        {}

        ResultEntry( const QString &_url, const QString &_id, const QString &_category, const QString &_title, const QString &_sortIndices, const QString &_metadataUrl, const QString &_detailUrl, bool _flatten = false )
          : url( _url )
          , id( _id )
          , category( _category )
          , title( _title )
          , sortIndices( _sortIndices )
          , metadataUrl( _metadataUrl )
          , detailUrl( _detailUrl )
          , flatten( _flatten )
        {}

        ResultEntry( const ResultEntry &entry )
          : url( entry.url )
          , id( entry.id )
          , category( entry.category )
          , title( entry.title )
          , sortIndices( entry.sortIndices )
          , metadataUrl( entry.metadataUrl )
          , detailUrl( entry.detailUrl )
          , flatten( entry.flatten )
        {}

        QString url;
        QString id;
        QString category;
        QString title;
        QString sortIndices;
        QString metadataUrl;
        QString detailUrl;
        bool flatten;
    };
    typedef QMap<QString, ResultEntry> EntryMap;
#endif

  private:
    //! Returns TRUE if the query parameter \a key carries credentials, i.e. token, access_token or apikey
    static bool isCredentialQueryKey( const QString &key );
    //! Returns the start of the body \a data of \a reply for logging, with the credentials of its url replaced
    static QString replyStart( QNetworkReply *reply, const QByteArray &data );
    //! Returns TRUE if the root element of the XML \a data is closed, i.e. a parse error is only caused by content after it
    static bool rootElementComplete( const QByteArray &data );
};

#endif // KADASCATALOGPROVIDER_H

/***************************************************************************
    testkadascatalogproviders.cpp
    -----------------------------
    copyright            : (C) 2026 by OPENGIS.ch
    email                : info@opengis.ch
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include <functional>
#include <memory>

#include <QDomDocument>
#include <QFile>
#include <QMimeData>
#include <QNetworkReply>
#include <QScopeGuard>
#include <QSignalSpy>
#include <QSortFilterProxyModel>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>
#include <QToolButton>
#include <QTreeView>
#include <QUrlQuery>
#include <QtTest/QTest>

#include <qgis/qgsapplication.h>
#include <qgis/qgsauthmanager.h>
#include <qgis/qgsmessagelog.h>
#include <qgis/qgsmimedatautils.h>
#include <qgis/qgsnetworkaccessmanager.h>

#include <kadas/gui/kadascatalogbrowser.h>
#include <kadas/gui/kadascatalogprovider.h>
#include <kadas/gui/catalog/kadasarcgisportalcatalogprovider.h>
#include <kadas/gui/catalog/kadasarcgisrestcatalogprovider.h>
#include <kadas/gui/catalog/kadasgeoadminrestcatalogprovider.h>
#include <kadas/gui/catalog/kadasvbscatalogprovider.h>

//! Serves canned replies over HTTP, so the providers go through their real network code
class CannedHttpServer : public QTcpServer
{
  public:
    struct Response
    {
        int status = 200;
        QByteArray contentType = QByteArrayLiteral( "application/json" );
        QByteArray body;
        //! Accept the request without ever answering, like a server which hangs
        bool silent = false;
    };

    /**
     * Replies to requests of \a path with \a response, only if the query contains \a queryItem with \a queryValue if given.
     * Routes with a query condition match first, a route added later overrides an earlier one.
     */
    void addRoute( const QString &path, const Response &response, const QString &queryItem = QString(), const QString &queryValue = QString() )
    {
      Route route;
      route.path = path;
      route.queryItem = queryItem;
      route.queryValue = queryValue;
      route.response = response;
      mRoutes.append( route );
    }

    //! Replies to requests of \a path with the fixture \a fixture, in which {{BASE}} is replaced by baseUrl()
    void addFixtureRoute( const QString &path, const QString &fixture, const QByteArray &appended = QByteArray(), const QString &queryItem = QString(), const QString &queryValue = QString() )
    {
      Response response;
      response.contentType = fixture.endsWith( QLatin1String( ".xml" ) ) ? QByteArrayLiteral( "text/xml" ) : QByteArrayLiteral( "application/json" );
      response.body = fixtureContent( fixture ) + appended;
      addRoute( path, response, queryItem, queryValue );
    }

    QByteArray fixtureContent( const QString &fixture ) const
    {
      QFile file( sFixtureDir + "/" + fixture );
      if ( !file.open( QIODevice::ReadOnly ) )
      {
        qWarning() << "Missing fixture" << file.fileName();
        return QByteArray();
      }
      return file.readAll().replace( "{{BASE}}", baseUrl().toUtf8() );
    }

    QString baseUrl() const { return QStringLiteral( "http://127.0.0.1:%1" ).arg( serverPort() ); }

    //! Number of requests received for \a path
    int requestCount( const QString &path ) const { return mRequests.count( path ); }

    //! Paths of all received requests, for diagnostics
    QStringList requests() const { return mRequests; }

  protected:
    void incomingConnection( qintptr socketDescriptor ) override
    {
      QTcpSocket *socket = new QTcpSocket( this );
      socket->setSocketDescriptor( socketDescriptor );
      connect( socket, &QTcpSocket::readyRead, socket, [this, socket]() {
        QByteArray &buffer = mBuffers[socket];
        buffer += socket->readAll();
        if ( !buffer.contains( "\r\n\r\n" ) )
          return;
        // i.e. "GET /path?query HTTP/1.1"
        const QList<QByteArray> requestLine = buffer.left( buffer.indexOf( "\r\n" ) ).split( ' ' );
        mBuffers.remove( socket );
        const QUrl url( baseUrl() + QString::fromUtf8( requestLine.value( 1 ) ) );
        respond( socket, url );
      } );
      connect( socket, &QTcpSocket::disconnected, socket, &QObject::deleteLater );
    }

  private:
    inline static const QString sFixtureDir = QStringLiteral( CMAKE_SOURCE_DIR "/tests/testdata/catalog" );

    struct Route
    {
        QString path;
        QString queryItem;
        QString queryValue;
        Response response;
    };

    void respond( QTcpSocket *socket, const QUrl &url )
    {
      // Not normalized: servers don't necessarily accept double slashes
      const QString path = url.path();
      mRequests.append( path );
      const QUrlQuery query( url );
      Response response;
      response.status = 404;
      response.contentType = QByteArrayLiteral( "text/plain" );
      response.body = QByteArrayLiteral( "Not found" );
      const Route *match = nullptr;
      for ( const Route &route : std::as_const( mRoutes ) )
      {
        if ( route.path != path )
          continue;
        if ( !route.queryItem.isEmpty() && query.queryItemValue( route.queryItem ) == route.queryValue )
          match = &route;
        else if ( route.queryItem.isEmpty() && ( !match || match->queryItem.isEmpty() ) )
          match = &route;
      }
      if ( match )
      {
        response = match->response;
      }
      if ( response.silent )
      {
        return;
      }
      QByteArray data = QStringLiteral( "HTTP/1.1 %1 %2\r\n" ).arg( response.status ).arg( response.status == 200 ? QStringLiteral( "OK" ) : QStringLiteral( "Error" ) ).toUtf8();
      data += "Content-Type: " + response.contentType + "\r\n";
      data += "Content-Length: " + QByteArray::number( response.body.size() ) + "\r\n";
      // Every test uses a new port, but nothing should be served from the network cache anyway
      data += "Cache-Control: no-store\r\n";
      data += "Connection: close\r\n\r\n";
      data += response.body;
      socket->write( data );
      socket->disconnectFromHost();
    }

    QList<Route> mRoutes;
    QStringList mRequests;
    QHash<QTcpSocket *, QByteArray> mBuffers;
};

//! Gives access to the shared parsing helpers of the providers
class ParsingProvider : public KadasCatalogProvider
{
  public:
    ParsingProvider( KadasCatalogBrowser *browser )
      : KadasCatalogProvider( browser )
    {}
    void load() override {}
    using KadasCatalogProvider::isHostUnreachable;
    using KadasCatalogProvider::parseWMSFormats;
    using KadasCatalogProvider::parseWMSLayerCapabilities;
    using KadasCatalogProvider::parseWMSLayerCrs;
    using KadasCatalogProvider::parseWMTSLayerCapabilities;
    using KadasCatalogProvider::parseWMTSTileMatrixSets;
    using KadasCatalogProvider::REQUEST_SENT_PROPERTY;
};

//! Reply which failed with the given network error
class ErrorReply : public QNetworkReply
{
  public:
    ErrorReply( QNetworkReply::NetworkError error ) { setError( error, QString() ); }
    void abort() override {}

  protected:
    qint64 readData( char *, qint64 ) override { return -1; }
};

//! Provider without network, which adds the given leaves and reports the given errors once loaded
class FakeProvider : public KadasCatalogProvider
{
  public:
    FakeProvider( KadasCatalogBrowser *browser, const QStringList &leaves, const QStringList &errors = QStringList(), const QStringList &categories = QStringList() )
      : KadasCatalogProvider( browser )
      , mLeaves( leaves )
      , mErrors( errors )
      , mCategories( categories )
    {}

    void load() override
    {
      mLoadCount += 1;
      if ( !mFinishManually )
      {
        QTimer::singleShot( 0, this, &FakeProvider::finish );
      }
    }

    void finish()
    {
      for ( const QString &error : std::as_const( mErrors ) )
      {
        mBrowser->reportLoadError( error );
      }
      for ( const QString &category : std::as_const( mCategories ) )
      {
        mBrowser->addItem( nullptr, category, 0 );
      }
      for ( const QString &leaf : std::as_const( mLeaves ) )
      {
        QgsMimeDataUtils::Uri uri;
        uri.layerType = QStringLiteral( "raster" );
        uri.providerKey = QStringLiteral( "wms" );
        uri.name = leaf;
        uri.uri = QStringLiteral( "url=http://example.com/%1" ).arg( leaf );
        mBrowser->addItem( nullptr, leaf, 0, true, QgsMimeDataUtils::encodeUriList( QgsMimeDataUtils::UriList() << uri ) );
      }
      emit finished();
    }

    int mLoadCount = 0;
    bool mFinishManually = false;

  private:
    QStringList mLeaves;
    QStringList mErrors;
    QStringList mCategories;
};

/**
 * Tests the catalog providers end to end against canned server replies.
 *
 * The main concern is that the catalog lists the same layers as before the
 * error handling and logging were added: parse errors and failing requests are
 * only reported, they must not drop layers which used to be listed.
 */
class TestKadasCatalogProviders : public QObject
{
    Q_OBJECT
  private slots:
    void initTestCase();
    void cleanupTestCase();
    void init();
    void cleanup();

    // Redaction of credentials in logs and errors
    void redactedUrlHidesTokenAndPassword();
    void redactedTextHidesTokenAndPasswordInAnyEncoding();
    void redactionCoversOtherCredentialParameters();
    void failedRequestDoesNotLeakCredentials();
    void errorObjectDoesNotLeakCredentials();
    void injectedTokenIsNotStoredInLayerUri();

    // Shared WMS parsing
    void wmsLayerUsesOwnCrs();
    void wmsLayerUsesCrsPassedByCaller();
    void wmsLayerInheritsCrsOfNearestAncestor();
    void wmsLayerWithoutAnyCrsIsSkipped();
    void wmsLayerUsesSrsOfWms111();
    void wmsLayerWithoutFormatsUsesPng();
    void layerUriKeepsPercentEncodedUrl();

    // Browser
    void reloadCountsEachProviderOnce();
    void reloadWhileLoadingIsQueued();
    void emptyCatalogWithErrorsIsReported();
    void catalogWithOnlyCategoriesIsEmpty();
    void incompleteCatalogIsReported();
    void hostUnreachableIsToldApart_data();
    void hostUnreachableIsToldApart();
    void unreachableCatalogIsOffline();
    void hangingServerIsNoOfflineCatalog();
    void unreachableProviderMakesCatalogIncomplete();

    // geo.admin
    void geoAdminListsAllLeafLayers();
    void geoAdminKeepsLayersOfCapabilitiesWithTrailingContent();
    void geoAdminReloadDropsCategoriesOfPreviousLoad();
    void geoAdminHtmlCapabilitiesAreReported_data();
    void geoAdminHtmlCapabilitiesAreReported();
    void geoAdminCapabilitiesHttpErrorIsReported();

    // ArcGIS portal
    void portalLoadsAllPages();
    void portalStopsPagingOnErrorObject();
    void portalUsesRootLayerWhenWmsDetailsFail();
    void portalKeepsLayersOfCapabilitiesWithTrailingContent();
    void portalCatalogHttpErrorIsReported();
    void portalMissingAuthConfigIsNotWarned();
    void portalHtmlCatalogIsReported();
    void portalHtmlDetailsAreReported();
    void portalHtmlWmsDetailsUseRootLayer();

    // VBS
    void vbsListsWmsAndWmtsLayers();
    void vbsKeepsLayersOfCapabilitiesWithTrailingContent();
    void vbsTruncatedCapabilitiesAreReported();
    void vbsHtmlCatalogIsReported();
    void vbsHtmlCapabilitiesAreReported();

    // ArcGIS REST
    void arcGisRestListsWmsAndWmtsServices();
    void arcGisRestListsServicesOfFolders();
    void arcGisRestKeepsLayersOfCapabilitiesWithTrailingContent();
    void arcGisRestHtmlFolderIsReported();
    void arcGisRestErrorObjectIsReported();

  private:
    struct Leaf
    {
        QString title;
        QString uri;
        //! Name of the layer once added to the map
        QString layerName;
        //! Title of the parent item
        QString category;
    };

    struct LoadResult
    {
        bool empty = true;
        int errorCount = -1;
        QString firstError;
        QList<Leaf> leaves;

        QStringList titles() const
        {
          QStringList result;
          for ( const Leaf &leaf : leaves )
            result.append( leaf.title );
          result.sort();
          return result;
        }

        QString uri( const QString &title ) const
        {
          for ( const Leaf &leaf : leaves )
          {
            if ( leaf.title == title )
              return leaf.uri;
          }
          return QString();
        }

        QString layerName( const QString &title ) const
        {
          for ( const Leaf &leaf : leaves )
          {
            if ( leaf.title == title )
              return leaf.layerName;
          }
          return QString();
        }
    };

    //! Appended to capabilities to make them invalid XML while every layer is still parsed, like a server appending a warning
    inline static const QByteArray sTrailingContent = QByteArrayLiteral( "\n<br/><b>Warning</b>: something went wrong" );
    //! Login page of a proxy or SSO answering with HTTP 200 in place of the requested resource
    static CannedHttpServer::Response loginPage()
    {
      CannedHttpServer::Response response;
      response.contentType = "text/html";
      response.body = "<html><body>Please log in</body></html>";
      return response;
    }

    static void collectLeaves( const QAbstractItemModel *model, const QModelIndex &parent, QList<Leaf> &leaves );
    static QList<Leaf> catalogLeaves( KadasCatalogBrowser &browser );
    //! Reloads the catalog and waits until all providers finished. Returns FALSE on timeout.
    static bool loadCatalog( KadasCatalogBrowser &browser, LoadResult &result );
    static QDomElement layerNamed( const QDomDocument &doc, const QString &name );
    static QgsMimeDataUtils::Uri decodedUri( QMimeData *mimeData );
    //! Returns the base url of a local port nobody listens on, requests to it fail with connection refused like without network
    static QString closedPortUrl();
    //! Collects the messages of the message log until the returned connection is disconnected
    QMetaObject::Connection collectMessages( QStringList &messages );

    void addPortalRoutes( const QByteArray &wmsCapabilitiesAppended = QByteArray() );
    void addVbsRoutes( const QByteArray &capabilitiesAppended = QByteArray() );
    void addArcGisRestRoutes( const QByteArray &capabilitiesAppended = QByteArray() );
    void addGeoAdminRoutes( const CannedHttpServer::Response &wmsResponse );

    std::unique_ptr<CannedHttpServer> mServer;
    std::unique_ptr<KadasCatalogBrowser> mBrowser;
    QString mGeoAdminPreprocessorId;
};

void TestKadasCatalogProviders::collectLeaves( const QAbstractItemModel *model, const QModelIndex &parent, QList<Leaf> &leaves )
{
  for ( int row = 0, n = model->rowCount( parent ); row < n; ++row )
  {
    const QModelIndex index = model->index( row, 0, parent );
    // Catalog entries carry the encoded mime data uri, categories and placeholder items don't
    const QString encodedUri = model->data( index, Qt::UserRole + 1 ).toString();
    if ( !encodedUri.isEmpty() )
    {
      // Decode it to compare against the plain data source uri (the encoding escapes colons)
      const QgsMimeDataUtils::Uri uri( encodedUri );
      leaves.append( { model->data( index, Qt::DisplayRole ).toString(), uri.uri, uri.name, model->data( parent, Qt::DisplayRole ).toString() } );
    }
    collectLeaves( model, index, leaves );
  }
}

QList<TestKadasCatalogProviders::Leaf> TestKadasCatalogProviders::catalogLeaves( KadasCatalogBrowser &browser )
{
  QList<Leaf> leaves;
  const QAbstractItemModel *model = browser.findChild<QTreeView *>()->model();
  if ( const QSortFilterProxyModel *proxy = qobject_cast<const QSortFilterProxyModel *>( model ) )
  {
    model = proxy->sourceModel();
  }
  collectLeaves( model, QModelIndex(), leaves );
  return leaves;
}

bool TestKadasCatalogProviders::loadCatalog( KadasCatalogBrowser &browser, LoadResult &result )
{
  QSignalSpy spy( &browser, &KadasCatalogBrowser::loadFinished );
  browser.reload();
  if ( spy.isEmpty() && !spy.wait( 10000 ) )
  {
    return false;
  }
  // A late second signal would mean a provider was counted twice
  QTest::qWait( 50 );
  if ( spy.size() != 1 )
  {
    qWarning() << "loadFinished emitted" << spy.size() << "times";
    return false;
  }
  result.empty = spy.at( 0 ).at( 0 ).toBool();
  result.errorCount = spy.at( 0 ).at( 1 ).toInt();
  result.firstError = spy.at( 0 ).at( 2 ).toString();
  result.leaves = catalogLeaves( browser );
  return true;
}

QDomElement TestKadasCatalogProviders::layerNamed( const QDomDocument &doc, const QString &name )
{
  const QDomNodeList layers = doc.elementsByTagName( QStringLiteral( "Layer" ) );
  for ( int i = 0; i < layers.size(); ++i )
  {
    const QDomElement layer = layers.at( i ).toElement();
    if ( layer.firstChildElement( QStringLiteral( "Name" ) ).text() == name && layer.firstChildElement( QStringLiteral( "Layer" ) ).isNull() )
      return layer;
  }
  return QDomElement();
}

QgsMimeDataUtils::Uri TestKadasCatalogProviders::decodedUri( QMimeData *mimeData )
{
  std::unique_ptr<QMimeData> owner( mimeData );
  return QgsMimeDataUtils::decodeUriList( mimeData ).value( 0 );
}

QString TestKadasCatalogProviders::closedPortUrl()
{
  // A port freed after listening on it could be taken by another process meanwhile, port 1 (tcpmux) is practically never served
  return QStringLiteral( "http://127.0.0.1:1" );
}

QMetaObject::Connection TestKadasCatalogProviders::collectMessages( QStringList &messages )
{
  return connect( QgsApplication::messageLog(), qOverload<const QString &, const QString &, Qgis::MessageLevel>( &QgsMessageLog::messageReceived ), this, [&messages]( const QString &message ) {
    messages.append( message );
  } );
}

void TestKadasCatalogProviders::initTestCase()
{
  QStandardPaths::setTestModeEnabled( true );
  QgsApplication::init();

  // The geo.admin provider requests the capabilities from a fixed host, send them to the test server
  mGeoAdminPreprocessorId = QgsNetworkAccessManager::setRequestPreprocessor( [this]( QNetworkRequest *request ) {
    if ( mServer && request->url().host() == QLatin1String( "wms.geo.admin.ch" ) )
    {
      QUrl url( mServer->baseUrl() + QStringLiteral( "/geoadmin/wms" ) );
      url.setQuery( request->url().query() );
      request->setUrl( url );
    }
  } );
}

void TestKadasCatalogProviders::cleanupTestCase()
{
  QgsNetworkAccessManager::removeRequestPreprocessor( mGeoAdminPreprocessorId );
}

void TestKadasCatalogProviders::init()
{
  mServer = std::make_unique<CannedHttpServer>();
  QVERIFY( mServer->listen( QHostAddress::LocalHost ) );
  mBrowser = std::make_unique<KadasCatalogBrowser>();
}

void TestKadasCatalogProviders::cleanup()
{
  if ( QTest::currentTestFailed() )
  {
    qWarning() << "Requests received:" << mServer->requests();
  }
  mBrowser.reset();
  mServer.reset();
}

void TestKadasCatalogProviders::redactedUrlHidesTokenAndPassword()
{
  const QString redacted = KadasCatalogProvider::redactedUrl( QUrl( "https://user:pw-secret@example.com/catalog?f=json&token=tok-secret" ) );
  QVERIFY2( !redacted.contains( "secret" ), qPrintable( redacted ) );
  QVERIFY2( redacted.contains( "token=xxx" ), qPrintable( redacted ) );
  QVERIFY2( redacted.contains( "f=json" ), qPrintable( redacted ) );
  QVERIFY2( redacted.contains( "example.com/catalog" ), qPrintable( redacted ) );

  QCOMPARE( KadasCatalogProvider::redactedUrl( QUrl( "https://example.com/catalog?f=json" ) ), QStringLiteral( "https://example.com/catalog?f=json" ) );
}

void TestKadasCatalogProviders::redactedTextHidesTokenAndPasswordInAnyEncoding()
{
  // A token with characters which are percent encoded in the url
  QUrl url( "https://example.com/catalog" );
  url.setUserInfo( "user:pw-secret" );
  QUrlQuery query;
  query.addQueryItem( "token", "tok/secret+=" );
  url.setQuery( query );

  const QString text
    = QStringLiteral( "Error transferring %1 - server replied: %2, %3" ).arg( url.toString( QUrl::FullyEncoded ), url.toString(), QUrlQuery( url ).queryItemValue( "token", QUrl::FullyDecoded ) );
  const QString redacted = KadasCatalogProvider::redactedText( text, { url } );
  QVERIFY2( !redacted.contains( "secret" ), qPrintable( redacted ) );
  QVERIFY2( redacted.contains( "example.com/catalog" ), qPrintable( redacted ) );

  QCOMPARE( KadasCatalogProvider::redactedText( text, {} ), text );
}

void TestKadasCatalogProviders::redactionCoversOtherCredentialParameters()
{
  // Other names of credential parameters, in any case
  const QUrl url( "https://example.com/catalog?f=json&access_token=a-secret&Token=b-secret&apikey=c-secret&KEY=d-secret" );
  const QString redacted = KadasCatalogProvider::redactedUrl( url );
  QVERIFY2( !redacted.contains( "secret" ), qPrintable( redacted ) );
  QVERIFY2( redacted.contains( "access_token=xxx" ), qPrintable( redacted ) );
  QVERIFY2( redacted.contains( "f=json" ), qPrintable( redacted ) );

  const QString text = QStringLiteral( "Error transferring %1: a-secret b-secret c-secret d-secret" ).arg( url.toString() );
  const QString redactedText = KadasCatalogProvider::redactedText( text, { url } );
  QVERIFY2( !redactedText.contains( "secret" ), qPrintable( redactedText ) );
  QVERIFY2( redactedText.contains( "f=json" ), qPrintable( redactedText ) );
}

void TestKadasCatalogProviders::failedRequestDoesNotLeakCredentials()
{
  // The catalog route is missing: the request fails with 404 and Qt embeds the full request url in the error string
  QUrl url( mServer->baseUrl() + "/vbs/catalog.json" );
  url.setUserInfo( "user:pw-secret" );
  url.setQuery( "token=tok-secret" );
  mBrowser->addProvider( new KadasVBSCatalogProvider( url.toString(), mBrowser.get(), {} ) );

  QStringList messages;
  QMetaObject::Connection connection = collectMessages( messages );
  LoadResult result;
  const bool loaded = loadCatalog( *mBrowser, result );
  disconnect( connection );
  QVERIFY( loaded );

  QCOMPARE( result.errorCount, 1 );
  QVERIFY2( !result.firstError.contains( "secret" ), qPrintable( result.firstError ) );
  QVERIFY( !messages.isEmpty() );
  for ( const QString &message : std::as_const( messages ) )
  {
    QVERIFY2( !message.contains( "secret" ), qPrintable( message ) );
  }
}

void TestKadasCatalogProviders::errorObjectDoesNotLeakCredentials()
{
  // ArcGIS error objects may echo the request url
  CannedHttpServer::Response error;
  error.body = R"({"error":{"code":400,"message":"Unable to complete operation with tok-secret","details":["Invalid URL ?token=tok-secret"]}})";
  mServer->addRoute( "/portal/sharing/rest/search", error );
  mBrowser->addProvider( new KadasArcGisPortalCatalogProvider( mServer->baseUrl() + "/portal/sharing/rest/search?q=tags:milcatalog&token=tok-secret", mBrowser.get(), {} ) );

  QStringList messages;
  QMetaObject::Connection connection = collectMessages( messages );
  LoadResult result;
  const bool loaded = loadCatalog( *mBrowser, result );
  disconnect( connection );
  QVERIFY( loaded );

  QCOMPARE( result.errorCount, 1 );
  QVERIFY2( result.firstError.contains( "400" ), qPrintable( result.firstError ) );
  QVERIFY2( !result.firstError.contains( "secret" ), qPrintable( result.firstError ) );
  QVERIFY( !messages.isEmpty() );
  for ( const QString &message : std::as_const( messages ) )
  {
    QVERIFY2( !message.contains( "secret" ), qPrintable( message ) );
  }
}

void TestKadasCatalogProviders::injectedTokenIsNotStoredInLayerUri()
{
  // Like KadasApplication with inject-auth-token, which alters the url of the requests
  const QString preprocessorId = QgsNetworkAccessManager::setRequestPreprocessor( []( QNetworkRequest *request ) {
    if ( request->url().host() == QLatin1String( "127.0.0.1" ) )
    {
      QUrl url = request->url();
      QUrlQuery query( url );
      query.addQueryItem( "token", "tok-secret" );
      url.setQuery( query );
      request->setUrl( url );
    }
  } );
  const auto removePreprocessor = qScopeGuard( [preprocessorId] { QgsNetworkAccessManager::removeRequestPreprocessor( preprocessorId ); } );
  addVbsRoutes();
  addPortalRoutes();

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QCOMPARE( result.errorCount, 0 );
  QCOMPARE( result.titles(), QStringList() << "Nested WMS" << "Tiles" << "VBS nested" << "VBS plain" << "VBS tiles" << "Vector tiles" );
  // The token would be saved with the project
  for ( const Leaf &leaf : std::as_const( result.leaves ) )
  {
    QVERIFY2( !leaf.uri.contains( "secret" ), qPrintable( leaf.title + ": " + leaf.uri ) );
  }
}

void TestKadasCatalogProviders::wmsLayerUsesOwnCrs()
{
  QDomDocument doc;
  QVERIFY( doc.setContent( mServer->fixtureContent( QStringLiteral( "common/wms_nested.xml" ) ) ) );
  ParsingProvider provider( mBrowser.get() );

  QMimeData *mimeData = nullptr;
  QVERIFY( provider.parseWMSLayerCapabilities( layerNamed( doc, "plain" ), "Plain", provider.parseWMSFormats( doc ), QStringList(), "http://example.com/wms", QString(), QString(), mimeData ) );
  const QgsMimeDataUtils::Uri uri = decodedUri( mimeData );
  QCOMPARE( uri.supportedCrs, QStringList() << "EPSG:21781" );
  QVERIFY( uri.uri.contains( "crs=EPSG:21781" ) );
  QVERIFY( uri.uri.contains( "layers=plain" ) );
  QVERIFY( uri.uri.contains( "format=image/png" ) );
}

void TestKadasCatalogProviders::wmsLayerUsesCrsPassedByCaller()
{
  QDomDocument doc;
  QVERIFY( doc.setContent( mServer->fixtureContent( QStringLiteral( "common/wms_nested.xml" ) ) ) );
  ParsingProvider provider( mBrowser.get() );

  // The VBS provider collects the CRS of the ancestors itself
  QMimeData *mimeData = nullptr;
  QVERIFY(
    provider.parseWMSLayerCapabilities( layerNamed( doc, "nested" ), "Nested", provider.parseWMSFormats( doc ), QStringList() << "EPSG:3857", "http://example.com/wms", QString(), QString(), mimeData )
  );
  QCOMPARE( decodedUri( mimeData ).supportedCrs, QStringList() << "EPSG:3857" );
}

void TestKadasCatalogProviders::wmsLayerInheritsCrsOfNearestAncestor()
{
  QDomDocument doc;
  QVERIFY( doc.setContent( mServer->fixtureContent( QStringLiteral( "common/wms_nested.xml" ) ) ) );
  ParsingProvider provider( mBrowser.get() );

  // Without CRS on the group, the root CRS are used
  QMimeData *mimeData = nullptr;
  QVERIFY( provider.parseWMSLayerCapabilities( layerNamed( doc, "nested" ), "Nested", provider.parseWMSFormats( doc ), QStringList(), "http://example.com/wms", QString(), QString(), mimeData ) );
  QgsMimeDataUtils::Uri uri = decodedUri( mimeData );
  QCOMPARE( uri.supportedCrs, QStringList() << "EPSG:2056" << "EPSG:4326" );
  QVERIFY( uri.uri.contains( "crs=EPSG:2056" ) );

  // The CRS of the nearest ancestor come first, duplicates are dropped
  QDomElement group = layerNamed( doc, "nested" ).parentNode().toElement();
  for ( const QString &crs : { "EPSG:21781", "EPSG:2056" } )
  {
    QDomElement crsElement = doc.createElement( "CRS" );
    crsElement.appendChild( doc.createTextNode( crs ) );
    group.insertBefore( crsElement, group.firstChildElement( "Layer" ) );
  }
  mimeData = nullptr;
  QVERIFY( provider.parseWMSLayerCapabilities( layerNamed( doc, "nested" ), "Nested", provider.parseWMSFormats( doc ), QStringList(), "http://example.com/wms", QString(), QString(), mimeData ) );
  uri = decodedUri( mimeData );
  QCOMPARE( uri.supportedCrs, QStringList() << "EPSG:21781" << "EPSG:2056" << "EPSG:4326" );
  QVERIFY( uri.uri.contains( "crs=EPSG:21781" ) );
}

void TestKadasCatalogProviders::wmsLayerUsesSrsOfWms111()
{
  // CRS declared WMS 1.1.1 style in SRS elements, older servers list several in one element
  QDomDocument doc;
  QVERIFY( doc.setContent( QByteArrayLiteral(
    "<WMS_Capabilities><Capability><Request><GetMap><Format>image/png</Format></GetMap></Request>"
    "<Layer><Title>Root</Title><SRS>EPSG:2056</SRS>"
    "<Layer><Name>listed</Name><Title>Listed</Title><SRS>EPSG:21781  EPSG:4326\n</SRS><SRS>EPSG:3857</SRS></Layer>"
    "<Layer><Name>inheriting</Name><Title>Inheriting</Title></Layer>"
    "</Layer></Capability></WMS_Capabilities>"
  ) ) );
  ParsingProvider provider( mBrowser.get() );

  QCOMPARE( ParsingProvider::parseWMSLayerCrs( layerNamed( doc, "listed" ) ), QStringList() << "EPSG:21781" << "EPSG:4326" << "EPSG:3857" );

  QMimeData *mimeData = nullptr;
  QVERIFY( provider.parseWMSLayerCapabilities( layerNamed( doc, "listed" ), "Listed", provider.parseWMSFormats( doc ), QStringList(), "http://example.com/wms", QString(), QString(), mimeData ) );
  QgsMimeDataUtils::Uri uri = decodedUri( mimeData );
  QCOMPARE( uri.supportedCrs, QStringList() << "EPSG:21781" << "EPSG:4326" << "EPSG:3857" );
  QVERIFY2( uri.uri.contains( "crs=EPSG:21781" ), qPrintable( uri.uri ) );

  // The SRS of the ancestors are inherited too
  mimeData = nullptr;
  QVERIFY( provider.parseWMSLayerCapabilities( layerNamed( doc, "inheriting" ), "Inheriting", provider.parseWMSFormats( doc ), QStringList(), "http://example.com/wms", QString(), QString(), mimeData ) );
  QCOMPARE( decodedUri( mimeData ).supportedCrs, QStringList() << "EPSG:2056" );
}

void TestKadasCatalogProviders::wmsLayerWithoutFormatsUsesPng()
{
  QDomDocument doc;
  QVERIFY( doc.setContent( QByteArrayLiteral(
    "<WMS_Capabilities><Capability>"
    "<Layer><Title>Root</Title><CRS>EPSG:2056</CRS><Layer><Name>plain</Name><Title>Plain</Title></Layer></Layer>"
    "</Capability></WMS_Capabilities>"
  ) ) );
  ParsingProvider provider( mBrowser.get() );
  QVERIFY( provider.parseWMSFormats( doc ).isEmpty() );

  QMimeData *mimeData = nullptr;
  QVERIFY( provider.parseWMSLayerCapabilities( layerNamed( doc, "plain" ), "Plain", provider.parseWMSFormats( doc ), QStringList(), "http://example.com/wms", QString(), QString(), mimeData ) );
  const QString uri = decodedUri( mimeData ).uri;
  QVERIFY2( uri.contains( "format=image/png" ), qPrintable( uri ) );
}

void TestKadasCatalogProviders::layerUriKeepsPercentEncodedUrl()
{
  const QString url = QStringLiteral( "http://example.com/wms?map=%2Fdata%2Fx.map" );
  ParsingProvider provider( mBrowser.get() );

  QDomDocument wms;
  QVERIFY( wms.setContent( mServer->fixtureContent( QStringLiteral( "common/wms_nested.xml" ) ) ) );
  QMimeData *mimeData = nullptr;
  QVERIFY( provider.parseWMSLayerCapabilities( layerNamed( wms, "plain" ), "Plain", provider.parseWMSFormats( wms ), QStringList(), url, QString(), QStringLiteral( "authcfg1" ), mimeData ) );
  QString uri = decodedUri( mimeData ).uri;
  QVERIFY2( uri.contains( "url=" + url ), qPrintable( uri ) );
  QVERIFY2( uri.contains( "authCfg=authcfg1" ), qPrintable( uri ) );

  QDomDocument wmts;
  QVERIFY( wmts.setContent( mServer->fixtureContent( QStringLiteral( "common/wmts.xml" ) ) ) );
  const QDomElement layerItem = wmts.firstChildElement( "Capabilities" ).firstChildElement( "Contents" ).firstChildElement( "Layer" );
  QString title = QStringLiteral( "Tiles" );
  QString layerid;
  mimeData = nullptr;
  provider.parseWMTSLayerCapabilities( layerItem, provider.parseWMTSTileMatrixSets( wmts ), url, QString(), QStringLiteral( "&referer=x" ), title, layerid, QStringLiteral( "authcfg1" ), mimeData );
  uri = decodedUri( mimeData ).uri;
  QVERIFY2( uri.contains( "url=" + url + "&referer=x" ), qPrintable( uri ) );
  QVERIFY2( uri.contains( "authCfg=authcfg1" ), qPrintable( uri ) );
}

void TestKadasCatalogProviders::wmsLayerWithoutAnyCrsIsSkipped()
{
  QDomDocument doc;
  QVERIFY( doc.setContent( QByteArrayLiteral(
    "<WMS_Capabilities><Capability><Request><GetMap><Format>image/png</Format></GetMap></Request>"
    "<Layer><Title>Root</Title><Layer><Name>lonely</Name><Title>No CRS</Title></Layer></Layer>"
    "</Capability></WMS_Capabilities>"
  ) ) );
  ParsingProvider provider( mBrowser.get() );

  QMimeData *mimeData = nullptr;
  QVERIFY( !provider.parseWMSLayerCapabilities( layerNamed( doc, "lonely" ), "Lonely", provider.parseWMSFormats( doc ), QStringList(), "http://example.com/wms", QString(), QString(), mimeData ) );
  QVERIFY( !mimeData );
}

void TestKadasCatalogProviders::reloadCountsEachProviderOnce()
{
  // Three providers: each reload used to connect the finished signals again, the counter then skipped the number of providers and the catalog stayed loading
  for ( const QString &name : { "a", "b", "c" } )
  {
    mBrowser->addProvider( new FakeProvider( mBrowser.get(), QStringList() << name ) );
  }

  for ( int i = 0; i < 3; ++i )
  {
    LoadResult result;
    QVERIFY( loadCatalog( *mBrowser, result ) );
    QCOMPARE( result.titles(), QStringList() << "a" << "b" << "c" );
    QVERIFY( !result.empty );
    QCOMPARE( result.errorCount, 0 );
  }
}

void TestKadasCatalogProviders::reloadWhileLoadingIsQueued()
{
  FakeProvider *provider = new FakeProvider( mBrowser.get(), QStringList() << "a" );
  provider->mFinishManually = true;
  mBrowser->addProvider( provider );

  QSignalSpy spy( mBrowser.get(), &KadasCatalogBrowser::loadFinished );
  mBrowser->reload();
  // Like KadasIamAuth after a login or the refresh button, reloads requested while loading are queued
  mBrowser->reload();
  mBrowser->reload();
  QCOMPARE( provider->mLoadCount, 1 );

  // The outdated result is discarded and the catalog is loaded once more
  provider->finish();
  QTRY_COMPARE( provider->mLoadCount, 2 );
  QCOMPARE( spy.size(), 0 );

  provider->finish();
  QCOMPARE( spy.size(), 1 );
  QCOMPARE( catalogLeaves( *mBrowser ).size(), 1 );

  // Nothing left pending
  QTest::qWait( 50 );
  QCOMPARE( provider->mLoadCount, 2 );
}

void TestKadasCatalogProviders::emptyCatalogWithErrorsIsReported()
{
  mBrowser->addProvider( new FakeProvider( mBrowser.get(), QStringList(), QStringList() << "first error" << "second error" ) );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QVERIFY( result.empty );
  QCOMPARE( result.errorCount, 2 );
  QCOMPARE( result.firstError, QStringLiteral( "first error" ) );
  const QAbstractItemModel *model = mBrowser->findChild<QTreeView *>()->model();
  QCOMPARE( model->rowCount(), 1 );
  QCOMPARE( model->index( 0, 0 ).data( Qt::ToolTipRole ).toString(), QStringLiteral( "first error" ) );
}

void TestKadasCatalogProviders::catalogWithOnlyCategoriesIsEmpty()
{
  // i.e. geo.admin adds its categories before the capabilities fail
  mBrowser->addProvider( new FakeProvider( mBrowser.get(), QStringList(), QStringList(), QStringList() << "Category" ) );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QVERIFY( result.empty );
  QCOMPARE( result.errorCount, 0 );
  // Every server answered, the catalog is not offline
  const QAbstractItemModel *model = mBrowser->findChild<QTreeView *>()->model();
  QCOMPARE( model->rowCount(), 1 );
  QCOMPARE( model->index( 0, 0 ).data().toString(), QStringLiteral( "Catalog is empty" ) );
}

void TestKadasCatalogProviders::incompleteCatalogIsReported()
{
  mBrowser->addProvider( new FakeProvider( mBrowser.get(), QStringList() << "a" ) );
  mBrowser->addProvider( new FakeProvider( mBrowser.get(), QStringList(), QStringList() << "failed" ) );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QVERIFY( !result.empty );
  QCOMPARE( result.errorCount, 1 );
  QCOMPARE( result.titles(), QStringList() << "a" );
}

void TestKadasCatalogProviders::hostUnreachableIsToldApart_data()
{
  QTest::addColumn<int>( "error" );
  QTest::addColumn<bool>( "requestSent" );
  QTest::addColumn<bool>( "unreachable" );
  QTest::newRow( "host not found" ) << static_cast<int>( QNetworkReply::HostNotFoundError ) << false << true;
  QTest::newRow( "connection refused" ) << static_cast<int>( QNetworkReply::ConnectionRefusedError ) << false << true;
  QTest::newRow( "network unreachable" ) << static_cast<int>( QNetworkReply::UnknownNetworkError ) << false << true;
  // QgsNetworkAccessManager aborted the request on timeout before the connection was established, i.e. a firewall dropping the packets
  QTest::newRow( "aborted on timeout, not connected" ) << static_cast<int>( QNetworkReply::OperationCanceledError ) << false << true;
  // A server which received the request but didn't answer before QgsNetworkAccessManager aborted it
  QTest::newRow( "aborted on timeout, request sent" ) << static_cast<int>( QNetworkReply::OperationCanceledError ) << true << false;
  QTest::newRow( "not found" ) << static_cast<int>( QNetworkReply::ContentNotFoundError ) << true << false;
  QTest::newRow( "authentication" ) << static_cast<int>( QNetworkReply::AuthenticationRequiredError ) << true << false;
}

void TestKadasCatalogProviders::hostUnreachableIsToldApart()
{
  QFETCH( int, error );
  QFETCH( bool, requestSent );
  QFETCH( bool, unreachable );
  ErrorReply reply( static_cast<QNetworkReply::NetworkError>( error ) );
  if ( requestSent )
  {
    reply.setProperty( ParsingProvider::REQUEST_SENT_PROPERTY, true );
  }
  QCOMPARE( ParsingProvider::isHostUnreachable( &reply ), unreachable );
}

void TestKadasCatalogProviders::hangingServerIsNoOfflineCatalog()
{
  QSKIP( "Qt5 doesn't tell when a plain HTTP request was sent, a hanging HTTP server is shown as offline" );
  // The server receives the request but never answers: it is reachable, QgsNetworkAccessManager aborts the request on timeout
  const int timeout = QgsNetworkAccessManager::timeout();
  QgsNetworkAccessManager::setTimeout( 500 );
  const auto restoreTimeout = qScopeGuard( [timeout] { QgsNetworkAccessManager::setTimeout( timeout ); } );
  CannedHttpServer::Response hanging;
  hanging.silent = true;
  mServer->addRoute( "/vbs/catalog.json", hanging );
  mBrowser->addProvider( new KadasVBSCatalogProvider( mServer->baseUrl() + "/vbs/catalog.json", mBrowser.get(), {} ) );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QVERIFY( result.empty );
  QCOMPARE( result.errorCount, 1 );
  const QAbstractItemModel *model = mBrowser->findChild<QTreeView *>()->model();
  QCOMPARE( model->rowCount(), 1 );
  QCOMPARE( model->index( 0, 0 ).data().toString(), QStringLiteral( "Catalog could not be loaded" ) );
}

void TestKadasCatalogProviders::unreachableCatalogIsOffline()
{
  // Without network every provider fails to reach its server: offline, not a failure to warn about
  const QString url = closedPortUrl();
  QVERIFY( !url.isEmpty() );
  mBrowser->addProvider( new KadasVBSCatalogProvider( url + "/vbs/catalog.json", mBrowser.get(), {} ) );
  mBrowser->addProvider( new KadasArcGisRestCatalogProvider( url + "/arcgis", mBrowser.get(), {} ) );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QVERIFY( result.empty );
  QCOMPARE( result.errorCount, 0 );
  // The cause is still available for the tooltip
  QVERIFY2( result.firstError.contains( "127.0.0.1" ), qPrintable( result.firstError ) );
  const QAbstractItemModel *model = mBrowser->findChild<QTreeView *>()->model();
  QCOMPARE( model->rowCount(), 1 );
  QCOMPARE( model->index( 0, 0 ).data().toString(), QStringLiteral( "Offline" ) );
}

void TestKadasCatalogProviders::unreachableProviderMakesCatalogIncomplete()
{
  // With other entries loaded, a server which can't be reached leaves the catalog incomplete
  const QString url = closedPortUrl();
  QVERIFY( !url.isEmpty() );
  mBrowser->addProvider( new FakeProvider( mBrowser.get(), QStringList() << "a" ) );
  mBrowser->addProvider( new KadasVBSCatalogProvider( url + "/vbs/catalog.json", mBrowser.get(), {} ) );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QVERIFY( !result.empty );
  QCOMPARE( result.errorCount, 1 );
  QCOMPARE( result.titles(), QStringList() << "a" );
}

void TestKadasCatalogProviders::addGeoAdminRoutes( const CannedHttpServer::Response &wmsResponse )
{
  mServer->addFixtureRoute( "/geoadmin/catalog", "geoadmin/catalog.json" );
  mServer->addRoute( "/geoadmin/wms", wmsResponse );
  mBrowser->addProvider( new KadasGeoAdminRestCatalogProvider( mServer->baseUrl() + "/geoadmin/catalog", mBrowser.get(), {} ) );
}

void TestKadasCatalogProviders::geoAdminListsAllLeafLayers()
{
  CannedHttpServer::Response wms;
  wms.contentType = "text/xml";
  wms.body = mServer->fixtureContent( "geoadmin/wms.xml" );
  addGeoAdminRoutes( wms );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QCOMPARE( result.errorCount, 0 );
  QCOMPARE( result.titles(), QStringList() << "Coordinate grid LV95" << "Layer missing in the catalog" << "National Maps (color)" << "SWISSIMAGE" );

  // The coordinate grid has no CRS of its own, it inherits the ones of the root layer
  const QString gridUri = result.uri( "Coordinate grid LV95" );
  QVERIFY2( gridUri.contains( "crs=EPSG:2056" ), qPrintable( gridUri ) );
  QVERIFY2( gridUri.contains( "layers=org.epsg.grid_2056" ), qPrintable( gridUri ) );
  QVERIFY2( result.uri( "SWISSIMAGE" ).contains( "crs=EPSG:21781" ), qPrintable( result.uri( "SWISSIMAGE" ) ) );
  // The layer uris point to the real service, not to the test server
  QVERIFY( gridUri.contains( "url=https://wms.geo.admin.ch/" ) );
}

void TestKadasCatalogProviders::geoAdminKeepsLayersOfCapabilitiesWithTrailingContent()
{
  CannedHttpServer::Response wms;
  wms.contentType = "text/xml";
  wms.body = mServer->fixtureContent( "geoadmin/wms.xml" ) + sTrailingContent;
  addGeoAdminRoutes( wms );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  // Parse errors are only logged
  QCOMPARE( result.errorCount, 0 );
  QCOMPARE( result.leaves.size(), 4 );
}

void TestKadasCatalogProviders::geoAdminReloadDropsCategoriesOfPreviousLoad()
{
  CannedHttpServer::Response wms;
  wms.contentType = "text/xml";
  wms.body = mServer->fixtureContent( "geoadmin/wms.xml" );
  addGeoAdminRoutes( wms );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QCOMPARE( result.errorCount, 0 );
  QCOMPARE( result.leaves.size(), 4 );

  // Without the catalog, the layers of the capabilities are listed as uncategorized
  mServer->addRoute( "/geoadmin/catalog", loginPage() );
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QCOMPARE( result.errorCount, 1 );
  QCOMPARE( result.leaves.size(), 4 );
  for ( const Leaf &leaf : std::as_const( result.leaves ) )
  {
    QCOMPARE( leaf.category, QStringLiteral( "Uncategorized" ) );
  }
}

void TestKadasCatalogProviders::geoAdminHtmlCapabilitiesAreReported_data()
{
  QTest::addColumn<QByteArray>( "body" );
  QTest::newRow( "well-formed" ) << QByteArrayLiteral( "<html><body>Please log in</body></html>" );
  QTest::newRow( "malformed" ) << QByteArrayLiteral( "<html><body>Please log in</body></html" );
}

void TestKadasCatalogProviders::geoAdminHtmlCapabilitiesAreReported()
{
  // Not capabilities: the empty catalog must not look like "Offline" without a warning
  QFETCH( QByteArray, body );
  CannedHttpServer::Response wms = loginPage();
  wms.body = body;
  addGeoAdminRoutes( wms );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QVERIFY( result.empty );
  QCOMPARE( result.errorCount, 1 );
  QVERIFY2( result.firstError.contains( "127.0.0.1" ), qPrintable( result.firstError ) );
}

void TestKadasCatalogProviders::geoAdminCapabilitiesHttpErrorIsReported()
{
  CannedHttpServer::Response wms;
  wms.status = 500;
  wms.contentType = "text/plain";
  wms.body = "Internal error";
  addGeoAdminRoutes( wms );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QVERIFY( result.empty );
  QCOMPARE( result.errorCount, 1 );
  QVERIFY2( result.firstError.contains( "127.0.0.1" ), qPrintable( result.firstError ) );
}

void TestKadasCatalogProviders::addPortalRoutes( const QByteArray &wmsCapabilitiesAppended )
{
  mServer->addFixtureRoute( "/portal/sharing/rest/search", "portal/search_page1.json" );
  mServer->addFixtureRoute( "/portal/sharing/rest/search", "portal/search_page2.json", QByteArray(), "start", "3" );
  mServer->addFixtureRoute( "/portal/sharing/rest/content/items/wms1/data", "portal/wms1_data.json" );
  mServer->addFixtureRoute( "/portal/sharing/rest/content/items/wmts1/data", "portal/wmts1_data.json" );
  mServer->addFixtureRoute( "/arcgis/services/Svc/MapServer/WMSServer", "common/wms_nested.xml", wmsCapabilitiesAppended );
  mServer->addFixtureRoute( "/arcgis/rest/services/Tiles/MapServer/WMTS/WMTSCapabilities.xml", "common/wmts.xml" );
  mBrowser->addProvider( new KadasArcGisPortalCatalogProvider( mServer->baseUrl() + "/portal/sharing/rest/search?q=tags:milcatalog", mBrowser.get(), {} ) );
}

void TestKadasCatalogProviders::portalLoadsAllPages()
{
  addPortalRoutes();

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QCOMPARE( result.errorCount, 0 );
  QCOMPARE( result.titles(), QStringList() << "Nested WMS" << "Tiles" << "Vector tiles" );
  QCOMPARE( mServer->requestCount( "/portal/sharing/rest/search" ), 2 );

  // The WMS layer of the details has no CRS of its own
  const QString wmsUri = result.uri( "Nested WMS" );
  QVERIFY2( wmsUri.contains( "layers=nested" ), qPrintable( wmsUri ) );
  QVERIFY2( wmsUri.contains( "crs=EPSG:2056" ), qPrintable( wmsUri ) );
  QVERIFY2( result.uri( "Tiles" ).contains( "layers=Tiles" ), qPrintable( result.uri( "Tiles" ) ) );
}

void TestKadasCatalogProviders::portalStopsPagingOnErrorObject()
{
  addPortalRoutes();
  // ArcGIS reports i.e. an expired token with HTTP 200 and an error object, which has no nextStart
  mServer->addFixtureRoute( "/portal/sharing/rest/search", "portal/error_invalid_token.json", QByteArray(), "start", "3" );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QCOMPARE( mServer->requestCount( "/portal/sharing/rest/search" ), 2 );
  QCOMPARE( result.errorCount, 1 );
  QVERIFY2( result.firstError.contains( "498" ), qPrintable( result.firstError ) );
  // The entries of the first page are still listed
  QCOMPARE( result.titles(), QStringList() << "Nested WMS" << "Vector tiles" );
}

void TestKadasCatalogProviders::portalUsesRootLayerWhenWmsDetailsFail()
{
  addPortalRoutes();
  CannedHttpServer::Response notFound;
  notFound.status = 404;
  notFound.contentType = "text/plain";
  mServer->addRoute( "/portal/sharing/rest/content/items/wms1/data", notFound );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  // Only logged, the entry is still listed with the root layer of the service
  QCOMPARE( result.errorCount, 0 );
  QCOMPARE( result.titles(), QStringList() << "Nested WMS" << "Tiles" << "Vector tiles" );
  QVERIFY2( result.uri( "Nested WMS" ).contains( "layers=root" ), qPrintable( result.uri( "Nested WMS" ) ) );
}

void TestKadasCatalogProviders::portalKeepsLayersOfCapabilitiesWithTrailingContent()
{
  addPortalRoutes( sTrailingContent );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QCOMPARE( result.errorCount, 0 );
  QCOMPARE( result.titles(), QStringList() << "Nested WMS" << "Tiles" << "Vector tiles" );
}

void TestKadasCatalogProviders::portalCatalogHttpErrorIsReported()
{
  CannedHttpServer::Response unauthorized;
  unauthorized.status = 401;
  unauthorized.body = R"({"error":{"code":401,"message":"Unauthorized"}})";
  mServer->addRoute( "/portal/sharing/rest/search", unauthorized );
  mBrowser->addProvider( new KadasArcGisPortalCatalogProvider( mServer->baseUrl() + "/portal/sharing/rest/search?q=tags:milcatalog", mBrowser.get(), {} ) );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QVERIFY( result.empty );
  QCOMPARE( result.errorCount, 1 );
  QCOMPARE( mServer->requestCount( "/portal/sharing/rest/search" ), 1 );
}

void TestKadasCatalogProviders::portalMissingAuthConfigIsNotWarned()
{
  // The application always passes its portal auth config, which doesn't exist without token url or OAuth2 (i.e. agstoken cookie authentication)
  mServer->addFixtureRoute( "/portal/sharing/rest/search", "portal/search_page1.json" );
  mServer->addFixtureRoute( "/portal/sharing/rest/search", "portal/search_page2.json", QByteArray(), "start", "3" );
  mServer->addFixtureRoute( "/portal/sharing/rest/content/items/wms1/data", "portal/wms1_data.json" );
  mServer->addFixtureRoute( "/portal/sharing/rest/content/items/wmts1/data", "portal/wmts1_data.json" );
  mServer->addFixtureRoute( "/arcgis/services/Svc/MapServer/WMSServer", "common/wms_nested.xml" );
  mServer->addFixtureRoute( "/arcgis/rest/services/Tiles/MapServer/WMTS/WMTSCapabilities.xml", "common/wmts.xml" );
  const QString missingAuthId = QStringLiteral( "missing" );
  QVERIFY( !QgsApplication::authManager()->configIds().contains( missingAuthId ) );
  mBrowser->addProvider( new KadasArcGisPortalCatalogProvider( mServer->baseUrl() + "/portal/sharing/rest/search?q=tags:milcatalog", mBrowser.get(), {}, missingAuthId ) );

  QStringList warnings;
  QMetaObject::Connection connection
    = connect( QgsApplication::messageLog(), qOverload<const QString &, const QString &, Qgis::MessageLevel>( &QgsMessageLog::messageReceived ), this, [&warnings]( const QString &message, const QString &, Qgis::MessageLevel level ) {
        if ( level >= Qgis::MessageLevel::Warning )
          warnings.append( message );
      } );
  LoadResult result;
  const bool loaded = loadCatalog( *mBrowser, result );
  disconnect( connection );
  QVERIFY( loaded );

  QCOMPARE( result.errorCount, 0 );
  QCOMPARE( result.titles(), QStringList() << "Nested WMS" << "Tiles" << "Vector tiles" );
  // Not a warning for each request
  QVERIFY2( warnings.isEmpty(), qPrintable( warnings.join( "\n" ) ) );
}

void TestKadasCatalogProviders::portalHtmlCatalogIsReported()
{
  addPortalRoutes();
  mServer->addRoute( "/portal/sharing/rest/search", loginPage() );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QVERIFY( result.empty );
  QCOMPARE( result.errorCount, 1 );
  QCOMPARE( mServer->requestCount( "/portal/sharing/rest/search" ), 1 );
}

void TestKadasCatalogProviders::portalHtmlDetailsAreReported()
{
  addPortalRoutes();
  mServer->addRoute( "/portal/sharing/rest/content/items/wmts1/data", loginPage() );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  // The layer can't be listed without its details, which must not go unnoticed
  QCOMPARE( result.errorCount, 1 );
  QCOMPARE( result.titles(), QStringList() << "Nested WMS" << "Vector tiles" );
}

void TestKadasCatalogProviders::portalHtmlWmsDetailsUseRootLayer()
{
  addPortalRoutes();
  mServer->addRoute( "/portal/sharing/rest/content/items/wms1/data", loginPage() );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  // Like a failed request: only logged, the entry is still listed with the root layer of the service
  QCOMPARE( result.errorCount, 0 );
  QVERIFY2( result.uri( "Nested WMS" ).contains( "layers=root" ), qPrintable( result.uri( "Nested WMS" ) ) );
}

void TestKadasCatalogProviders::addVbsRoutes( const QByteArray &capabilitiesAppended )
{
  mServer->addFixtureRoute( "/vbs/catalog.json", "vbs/catalog.json" );
  mServer->addFixtureRoute( "/vbs/wms", "common/wms_nested.xml", capabilitiesAppended );
  mServer->addFixtureRoute( "/vbs/wmts", "common/wmts.xml", capabilitiesAppended );
  mBrowser->addProvider( new KadasVBSCatalogProvider( mServer->baseUrl() + "/vbs/catalog.json", mBrowser.get(), {} ) );
}

void TestKadasCatalogProviders::vbsListsWmsAndWmtsLayers()
{
  addVbsRoutes();

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QCOMPARE( result.errorCount, 0 );
  QCOMPARE( result.titles(), QStringList() << "VBS nested" << "VBS plain" << "VBS tiles" );
  QVERIFY2( result.uri( "VBS nested" ).contains( "crs=EPSG:2056" ), qPrintable( result.uri( "VBS nested" ) ) );
  QVERIFY2( result.uri( "VBS plain" ).contains( "crs=EPSG:21781" ), qPrintable( result.uri( "VBS plain" ) ) );
  // The added WMTS layer is named with the title of the capabilities
  QCOMPARE( result.layerName( "VBS tiles" ), QStringLiteral( "Tiles" ) );
}

void TestKadasCatalogProviders::vbsKeepsLayersOfCapabilitiesWithTrailingContent()
{
  addVbsRoutes( sTrailingContent );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QCOMPARE( result.errorCount, 0 );
  QCOMPARE( result.titles(), QStringList() << "VBS nested" << "VBS plain" << "VBS tiles" );
}

void TestKadasCatalogProviders::vbsTruncatedCapabilitiesAreReported()
{
  addVbsRoutes();
  // An unescaped ampersand between the layers "plain" and "group" cuts the document there
  QByteArray capabilities = mServer->fixtureContent( "common/wms_nested.xml" );
  // The fixture is checked out with CRLF line endings on Windows
  capabilities.replace( "\r\n", "\n" );
  QCOMPARE( capabilities.count( "</Layer>\n      <Layer>" ), 1 );
  capabilities.replace( "</Layer>\n      <Layer>", "</Layer>\n      & <Layer>" );
  CannedHttpServer::Response wms;
  wms.contentType = "text/xml";
  wms.body = capabilities;
  mServer->addRoute( "/vbs/wms", wms );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  // The layer before the error is still listed, the missing one must not go unnoticed
  QCOMPARE( result.titles(), QStringList() << "VBS plain" << "VBS tiles" );
  QCOMPARE( result.errorCount, 1 );
}

void TestKadasCatalogProviders::vbsHtmlCatalogIsReported()
{
  addVbsRoutes();
  mServer->addRoute( "/vbs/catalog.json", loginPage() );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QVERIFY( result.empty );
  QCOMPARE( result.errorCount, 1 );
}

void TestKadasCatalogProviders::vbsHtmlCapabilitiesAreReported()
{
  addVbsRoutes();
  mServer->addRoute( "/vbs/wmts", loginPage() );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QCOMPARE( result.errorCount, 1 );
  QCOMPARE( result.titles(), QStringList() << "VBS nested" << "VBS plain" );
}

void TestKadasCatalogProviders::addArcGisRestRoutes( const QByteArray &capabilitiesAppended )
{
  mServer->addFixtureRoute( "/arcgis/rest/services", "arcgisrest/services.json" );
  mServer->addFixtureRoute( "/arcgis/rest/services/Svc/MapServer", "arcgisrest/svc_mapserver.json" );
  mServer->addFixtureRoute( "/arcgis/rest/services/Tiles/MapServer", "arcgisrest/tiles_mapserver.json" );
  mServer->addFixtureRoute( "/arcgis/services/Svc/MapServer/WMSServer", "common/wms_nested.xml", capabilitiesAppended );
  mServer->addFixtureRoute( "/arcgis/rest/services/Tiles/MapServer/WMTS/1.0.0/WMTSCapabilities.xml", "common/wmts.xml", capabilitiesAppended );
  mBrowser->addProvider( new KadasArcGisRestCatalogProvider( mServer->baseUrl() + "/arcgis", mBrowser.get(), {} ) );
}

void TestKadasCatalogProviders::arcGisRestListsWmsAndWmtsServices()
{
  addArcGisRestRoutes();

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QCOMPARE( result.errorCount, 0 );
  // The WMS service is listed with its root layer, the cached service with its WMTS layer.
  // Svc is listed as FeatureServer too and is still listed once, Tool is no map service.
  QCOMPARE( result.titles(), QStringList() << "Root layer" << "Tiles" );
  QCOMPARE( result.layerName( "Tiles" ), QStringLiteral( "Tiles" ) );
  QCOMPARE( mServer->requestCount( "/arcgis/rest/services/Svc/MapServer" ), 1 );
  QCOMPARE( mServer->requestCount( "/arcgis/rest/services/Tool/MapServer" ), 0 );
}

void TestKadasCatalogProviders::arcGisRestListsServicesOfFolders()
{
  // Services in folders are named with the folder
  CannedHttpServer::Response root;
  root.body = R"({ "folders": [ "Folder" ], "services": [] })";
  mServer->addRoute( "/arcgis/rest/services", root );
  CannedHttpServer::Response folder;
  folder.body = R"({ "folders": [], "services": [ { "name": "Folder/Tiles", "type": "MapServer" } ] })";
  mServer->addRoute( "/arcgis/rest/services/Folder", folder );
  mServer->addFixtureRoute( "/arcgis/rest/services/Folder/Tiles/MapServer", "arcgisrest/tiles_mapserver.json" );
  mServer->addFixtureRoute( "/arcgis/rest/services/Folder/Tiles/MapServer/WMTS/1.0.0/WMTSCapabilities.xml", "common/wmts.xml" );
  mBrowser->addProvider( new KadasArcGisRestCatalogProvider( mServer->baseUrl() + "/arcgis", mBrowser.get(), {} ) );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QCOMPARE( result.errorCount, 0 );
  QCOMPARE( result.titles(), QStringList() << "Tiles" );
  QCOMPARE( result.leaves.value( 0 ).category, QStringLiteral( "Cached service" ) );
}

void TestKadasCatalogProviders::arcGisRestKeepsLayersOfCapabilitiesWithTrailingContent()
{
  addArcGisRestRoutes( sTrailingContent );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QCOMPARE( result.errorCount, 0 );
  QCOMPARE( result.leaves.size(), 2 );
}

void TestKadasCatalogProviders::arcGisRestHtmlFolderIsReported()
{
  addArcGisRestRoutes();
  mServer->addRoute( "/arcgis/rest/services", loginPage() );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QVERIFY( result.empty );
  QCOMPARE( result.errorCount, 1 );
}

void TestKadasCatalogProviders::arcGisRestErrorObjectIsReported()
{
  // ArcGIS reports i.e. a missing token with HTTP 200 and an error object, the empty catalog must not look like "Offline"
  addArcGisRestRoutes();
  mServer->addFixtureRoute( "/arcgis/rest/services", "portal/error_invalid_token.json" );

  LoadResult result;
  QVERIFY( loadCatalog( *mBrowser, result ) );
  QVERIFY( result.empty );
  QCOMPARE( result.errorCount, 1 );
  QVERIFY2( result.firstError.contains( "498" ), qPrintable( result.firstError ) );
}

QTEST_MAIN( TestKadasCatalogProviders )
#include "testkadascatalogproviders.moc"

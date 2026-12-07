/***************************************************************************
    kadas.cpp
    ---------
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

#include <optional>

#include <gdal.h>
#include <cpl_error.h>
#include <cpl_string.h>
#include <openssl/bio.h>
#include <openssl/ssl.h>

#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QMap>
#include <QMutex>
#include <QNetworkProxyFactory>
#include <QSettings>
#include <QSslKey>
#include <QStandardPaths>
#include <QRegularExpression>
#include <QSet>

#include <qgis/qgsapplication.h>
#include <qgis/qgsauthmanager.h>
#include <qgis/qgsnetworkaccessmanager.h>
#include <qgis/qgsrasterlayer.h>
#include <qgis/qgssettings.h>

#include "kadas/core/kadaslogger.h"
#include "kadas/core/kadas.h"
#include "kadas/core/kadas_config.h"

#ifdef Q_OS_WINDOWS
#include <windows.h>
#include <wincrypt.h>
#endif

const char *Kadas::KADAS_VERSION = _KADAS_VERSION_;
const int Kadas::KADAS_VERSION_INT = _KADAS_VERSION_INT_;
const char *Kadas::KADAS_RELEASE_NAME = _KADAS_NAME_;
const char *Kadas::KADAS_FULL_RELEASE_NAME = _KADAS_FULL_NAME_;
const char *Kadas::KADAS_DEV_VERSION = _KADAS_DEV_VERSION_;
const char *Kadas::KADAS_BUILD_DATE = __DATE__;

static QString resolveDataPath()
{
  QString dataPath = qgetenv( "KADAS_DATA_PATH" );
  if ( !dataPath.isEmpty() )
  {
    return dataPath;
  }
  QFile file( QDir( QApplication::applicationDirPath() ).absoluteFilePath( "kadassourcedir.txt" ) );
  if ( file.open( QIODevice::ReadOnly ) )
  {
    return QDir( file.readAll().trimmed() ).absoluteFilePath( "data" );
  }
  else
  {
    return QDir( QString( "%1/../share/kadas" ).arg( QApplication::applicationDirPath() ) ).absolutePath();
  }
}

static QString resolveResourcePath()
{
  QFile file( QDir( QApplication::applicationDirPath() ).absoluteFilePath( "kadassourcedir.txt" ) );
  if ( file.open( QIODevice::ReadOnly ) )
  {
    return QDir( file.readAll().trimmed() ).absoluteFilePath( "kadas/resources" );
  }
  else
  {
    return QDir( QString( "%1/../share/kadas/resources" ).arg( QApplication::applicationDirPath() ) ).absolutePath();
  }
}

static QByteArray X509_to_PEM( X509 *cert )
{
  BIO *bio = BIO_new( BIO_s_mem() );
  if ( NULL == bio )
  {
    return QByteArray();
  }

  if ( PEM_write_bio_X509( bio, cert ) != 1 )
  {
    BIO_free( bio );
    return QByteArray();
  }

  BUF_MEM *mem = NULL;
  BIO_get_mem_ptr( bio, &mem );
  if ( !mem || !mem->data || !mem->length )
  {
    BIO_free( bio );
    return QByteArray();
  }
  QByteArray pem( mem->data, mem->length );
  BIO_free( bio );
  return pem;
}


QString Kadas::configPath()
{
  QDir appDataDir = QDir( QStandardPaths::writableLocation( QStandardPaths::AppDataLocation ) );
  return appDataDir.absoluteFilePath( Kadas::KADAS_RELEASE_NAME );
}

QString Kadas::pkgDataPath()
{
  static QString dataPath = resolveDataPath();
  return dataPath;
}

QString Kadas::pkgResourcePath()
{
  static QString resourcePath = resolveResourcePath();
  return resourcePath;
}

QString Kadas::projectTemplatesPath()
{
  return QDir( pkgDataPath() ).absoluteFilePath( "project_templates" );
}

QString Kadas::locale( bool languageOnly )
{
  QgsSettings settings;

  QString locale = QLocale::system().name();
  if ( settings.value( "/locale/overrideFlag", false ).toBool() )
  {
    locale = settings.value( "/locale/userLocale", locale ).toString();
  }
  if ( languageOnly )
  {
    return locale.left( 2 ).toLower();
  }
  return locale;
}

GDALDatasetH Kadas::gdalOpenForLayer( const QgsRasterLayer *layer, QString *errMsg )
{
  if ( !layer )
  {
    return nullptr;
  }

  QString providerType = layer->providerType();
  QString layerSource = layer->source();

  QgsDataSourceUri uri;
  uri.setEncodedUri( layerSource );
  if ( uri.hasParam( "url" ) )
  {
    // Set GDAL Proxy Env-Vars for URL
    QUrl url( uri.param( "url" ) );
    QSettings settings;
    QString gdalHttpProxy = settingsGdalProxyHttp->value();
    QString gdalProxyUserPwd = settingsGdalProxyUserPassword->value();
    QString gdalProxyAuth = settingsGdalProxyAuth->value();
    QString gdalHttpUserPwd = settingsGdalHttpUserPassword->value();
    QString gdalHttpAuth = settingsGdalHttpAuth->value();

    setGdalEnvVar( "GDAL_HTTP_PROXY", gdalHttpProxy );
    setGdalEnvVar( "GDAL_HTTPS_PROXY", gdalHttpProxy );
    setGdalEnvVar( "GDAL_HTTP_PROXYUSERPWD", gdalProxyUserPwd );
    // std::nullopt unsets the variable, whatever the environment holds
    setGdalEnvVar( "GDAL_PROXY_AUTH", settingsGdalUnsetEnvVar->value() ? std::nullopt : std::optional<QString>( gdalProxyAuth ) );
    setGdalEnvVar( "GDAL_HTTP_USERPWD", gdalHttpUserPwd );
    setGdalEnvVar( "GDAL_HTTP_AUTH", gdalHttpAuth );
  }

  const QString openError = QApplication::tr( "Failed to open raster file: %1" ).arg( layerSource );

  if ( providerType == "gdal" )
  {
    GDALDatasetH dataset = GDALOpen( layerSource.toUtf8().data(), GA_ReadOnly );
    if ( !dataset && errMsg )
    {
      *errMsg = openError;
    }
    return dataset;
  }
  else if ( providerType == "wcs" )
  {
    QString wcsUrl;
    if ( !uri.hasParam( "url" ) )
    {
      if ( errMsg )
      {
        *errMsg = openError;
      }
      return nullptr;
    }
    wcsUrl = uri.param( "url" );
    // GDAL uses the first version parameter it finds, and the coverage name below depends on
    // that version. Take any version out of the URL and send exactly one, so the two agree.
    // The URI's version param takes precedence over one in the URL.
    QString version = uri.param( "version" );
    const int queryStart = wcsUrl.indexOf( '?' );
    if ( queryStart >= 0 )
    {
      QString urlVersion;
      QStringList queryItems = wcsUrl.mid( queryStart + 1 ).split( '&' );
      for ( auto it = queryItems.begin(); it != queryItems.end(); )
      {
        if ( it->section( '=', 0, 0 ).compare( "version", Qt::CaseInsensitive ) == 0 )
        {
          if ( urlVersion.isEmpty() )
          {
            urlVersion = it->section( '=', 1 );
          }
          it = queryItems.erase( it );
        }
        else
        {
          ++it;
        }
      }
      if ( version.isEmpty() )
      {
        version = urlVersion;
      }
      wcsUrl = wcsUrl.left( queryStart + 1 ) + queryItems.join( '&' );
    }
    if ( !wcsUrl.endsWith( "?" ) && !wcsUrl.endsWith( "&" ) )
    {
      if ( wcsUrl.contains( "?" ) )
      {
        wcsUrl.append( "&" );
      }
      else
      {
        wcsUrl.append( "?" );
      }
    }
    QString gdalSource = QString( "WCS:%1" ).arg( wcsUrl );
    if ( !version.isEmpty() )
    {
      gdalSource.append( QString( "&version=%1" ).arg( version ) );
    }
    QString coverage;
    if ( uri.hasParam( "identifier" ) )
    {
      const QString identifier = uri.param( "identifier" );
      static const QRegularExpression numericId( QRegularExpression::anchoredPattern( "\\d+" ) );
      const bool isWcs2 = version.isEmpty() || version.startsWith( "2" );
      if ( isWcs2 && wcsUrl.contains( "MapServer", Qt::CaseInsensitive ) && numericId.match( identifier ).hasMatch() )
      {
        coverage = QString( "Coverage%1" ).arg( identifier );
      }
      else
      {
        coverage = identifier;
      }
      gdalSource.append( QString( "&coverage=%1" ).arg( coverage ) );
    }
    if ( uri.hasParam( "crs" ) )
    {
      gdalSource.append( QString( "&crs=%1" ).arg( uri.param( "crs" ) ) );
    }
    QString cacheDir = QDir( QStandardPaths::writableLocation( QStandardPaths::CacheLocation ) ).absoluteFilePath( "wcs_cache" );
    char **papszOptions = nullptr;
    papszOptions = CSLSetNameValue( papszOptions, "CACHE", cacheDir.toLocal8Bit().data() );
    CPLErrorReset();
    GDALDatasetH dataset = GDALOpenEx( gdalSource.toUtf8().data(), GDAL_OF_RASTER | GDAL_OF_VERBOSE_ERROR, nullptr, papszOptions, nullptr );
    CSLDestroy( papszOptions );
    if ( !dataset )
    {
      // The URL can carry credentials or an access token: log the server address only
      const QString server = QUrl( wcsUrl ).toDisplayString( QUrl::RemoveUserInfo | QUrl::RemoveQuery );
      const QString message
        = QString( "Failed to open WCS coverage '%1' (version %2) from %3: %4" ).arg( coverage, version.isEmpty() ? QStringLiteral( "not set" ) : version, server, QString::fromUtf8( CPLGetLastErrorMsg() ) );
      // The heightmap is opened on every mouse pause: report each failure once
      static QMutex sReportedMutex;
      static QSet<QString> sReported;
      sReportedMutex.lock();
      const bool firstReport = !sReported.contains( message );
      sReported.insert( message );
      sReportedMutex.unlock();
      if ( firstReport )
      {
        KadasDebugError( message );
      }
      if ( errMsg )
      {
        *errMsg = openError;
      }
    }
    return dataset;
  }
  if ( errMsg )
  {
    *errMsg = openError;
  }
  return nullptr;
}

void Kadas::setGdalEnvVar( const char *name, const std::optional<QString> &value )
{
  // What each variable KADAS currently sets held before, nullopt if it was unset
  static QMutex sMutex;
  static QMap<QByteArray, std::optional<QByteArray>> sValuesBefore;
  const QMutexLocker locker( &sMutex );

  if ( value && value->isEmpty() )
  {
    // Setting cleared: put back what the variable held before KADAS set it, and leave alone
    // a variable KADAS did not set
    const auto it = sValuesBefore.constFind( name );
    if ( it == sValuesBefore.constEnd() )
    {
      return;
    }
    const std::optional<QByteArray> valueBefore = it.value();
    sValuesBefore.erase( it );
    if ( valueBefore )
    {
      KadasDebugMsgLevel( QString( "Restore %1" ).arg( name ), 2 );
      qputenv( name, *valueBefore );
    }
    else
    {
      KadasDebugMsgLevel( QString( "Unset %1" ).arg( name ), 2 );
      qunsetenv( name );
    }
    return;
  }

  std::optional<QByteArray> current;
  if ( qEnvironmentVariableIsSet( name ) )
  {
    current = qgetenv( name );
  }
  if ( !sValuesBefore.contains( name ) )
  {
    sValuesBefore.insert( name, current );
  }

  // Only write when the value changes: GDAL reads these variables from other threads
  const std::optional<QByteArray> wanted = value ? std::optional<QByteArray>( value->toLocal8Bit() ) : std::nullopt;
  if ( current == wanted )
  {
    return;
  }
  if ( wanted )
  {
    KadasDebugMsgLevel( QString( "Set %1" ).arg( name ), 2 );
    qputenv( name, *wanted );
  }
  else
  {
    KadasDebugMsgLevel( QString( "Unset %1" ).arg( name ), 2 );
    qunsetenv( name );
  }
}

void Kadas::importSslCertificates()
{
  // Look for certificates in <appDataDir>/certificates to add to the SSL socket CA certificate database
  QDir certDir( QDir( Kadas::pkgDataPath() ).absoluteFilePath( "certificates" ) );
  KadasDebugMsgLevel( QString( "Looking for certificates in %1" ).arg( certDir.absolutePath() ), 2 );
  for ( const QString &certFilename : certDir.entryList( QStringList() << "*.pem", QDir::Files ) )
  {
    QFile certFile( certDir.absoluteFilePath( certFilename ) );
    if ( certFile.open( QIODevice::ReadOnly ) )
    {
      KadasDebugMsgLevel( QString( "Reading certificate file %1" ).arg( certFile.fileName() ), 2 );
      QByteArray pem = certFile.readAll();
      QList<QSslCertificate> certs = QSslCertificate::fromData( pem, QSsl::Pem );
      KadasDebugMsgLevel( QString( "Adding %1 certificates" ).arg( certs.size() ), 2 );
#if QT_VERSION >= QT_VERSION_CHECK( 5, 15, 0 )
      QSslConfiguration::defaultConfiguration().addCaCertificates( certs );
#else
      for ( const QSslCertificate &cert : certs )
      {
        QSslSocket::addDefaultCaCertificate( cert );
      }
#endif
    }
  }

#ifdef Q_OS_WINDOWS
  // Taken from curl-7.77.0/lib/vtls/openssl.c
  HCERTSTORE hStore = CertOpenSystemStore( 0, TEXT( "ROOT" ) );

  if ( hStore )
  {
    PCCERT_CONTEXT pContext = NULL;
    /* The array of enhanced key usage OIDs will vary per certificate and is
       declared outside of the loop so that rather than malloc/free each
       iteration we can grow it with realloc, when necessary. */
    CERT_ENHKEY_USAGE *enhkey_usage = NULL;
    DWORD enhkey_usage_size = 0;

    /* This loop makes a best effort to import all valid certificates from
       the MS root store. If a certificate cannot be imported it is skipped. */
    for ( ;; )
    {
      X509 *x509;
      FILETIME now;
      BYTE key_usage[2];
      DWORD req_size;
      const unsigned char *encoded_cert;

      pContext = CertEnumCertificatesInStore( hStore, pContext );
      if ( !pContext )
        break;

      char cert_name[256];
      if ( !CertGetNameStringA( pContext, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, cert_name, sizeof( cert_name ) ) )
      {
        strcpy( cert_name, "Unknown" );
      }
      KadasDebugMsgLevel( QString( "Checking system certificate %1" ).arg( cert_name ), 2 );

      encoded_cert = ( const unsigned char * ) pContext->pbCertEncoded;
      if ( !encoded_cert )
        continue;

      GetSystemTimeAsFileTime( &now );
      if ( CompareFileTime( &pContext->pCertInfo->NotBefore, &now ) > 0 || CompareFileTime( &now, &pContext->pCertInfo->NotAfter ) > 0 )
        continue;

      /* If key usage exists check for signing attribute */
      if ( CertGetIntendedKeyUsage( pContext->dwCertEncodingType, pContext->pCertInfo, key_usage, sizeof( key_usage ) ) )
      {
        if ( !( key_usage[0] & CERT_KEY_CERT_SIGN_KEY_USAGE ) )
          continue;
      }
      else if ( GetLastError() )
        continue;

      /* If enhanced key usage exists check for server auth attribute.
       *
       * Note "In a Microsoft environment, a certificate might also have EKU
       * extended properties that specify valid uses for the certificate."
       * The call below checks both, and behavior varies depending on what is
       * found. For more details see CertGetEnhancedKeyUsage doc.
       */
      if ( CertGetEnhancedKeyUsage( pContext, 0, NULL, &req_size ) )
      {
        if ( req_size && req_size > enhkey_usage_size )
        {
          void *tmp = realloc( enhkey_usage, req_size );

          if ( !tmp )
          {
            // Out of memory allocating for OID list
            break;
          }

          enhkey_usage = ( CERT_ENHKEY_USAGE * ) tmp;
          enhkey_usage_size = req_size;
        }

        if ( CertGetEnhancedKeyUsage( pContext, 0, enhkey_usage, &req_size ) )
        {
          if ( !enhkey_usage->cUsageIdentifier )
          {
            /* "If GetLastError returns CRYPT_E_NOT_FOUND, the certificate is
               good for all uses. If it returns zero, the certificate has no
               valid uses." */
            if ( ( HRESULT ) GetLastError() != CRYPT_E_NOT_FOUND )
              continue;
          }
          else
          {
            DWORD i;
            bool found = false;

            for ( i = 0; i < enhkey_usage->cUsageIdentifier; ++i )
            {
              if ( !strcmp( "1.3.6.1.5.5.7.3.1" /* OID server auth */, enhkey_usage->rgpszUsageIdentifier[i] ) )
              {
                found = true;
                break;
              }
            }

            if ( !found )
              continue;
          }
        }
        else
          continue;
      }
      else
        continue;

      x509 = d2i_X509( NULL, &encoded_cert, pContext->cbCertEncoded );
      if ( !x509 )
        continue;

      QByteArray pem = X509_to_PEM( x509 );
      QList<QSslCertificate> certs = QSslCertificate::fromData( pem, QSsl::Pem );
      KadasDebugMsgLevel( QString( "Importing %1 certificates from system certificate %2" ).arg( certs.size() ).arg( cert_name ), 2 );
      QSslConfiguration::defaultConfiguration().addCaCertificates( certs );
      X509_free( x509 );
    }

    free( enhkey_usage );
    CertFreeCertificateContext( pContext );
    CertCloseStore( hStore, 0 );
  }
#endif // Q_OS_WINDOWS
}

void Kadas::distrustCompromisedCaCertificates()
{
  // Roots of the eMudhra intermediate CAs whose private keys were compromised (October 2026),
  // identified by the SHA-256 of their public key, see https://emudhra.we-have-a-problem.com/
  // QGIS verifies TLS against its own copy of the system root store, which does not
  // honor the distrust shipped by the OS (e.g. the Windows Disallowed store).
  static const QStringList compromisedSpkiSha256 = {
    QStringLiteral( "C619E4780ED8E0ABEDA24AD732567DE4383A7EA941338F6D1A7D1B49AC792FE9" ), // emSign Root TLS CA - G3
    QStringLiteral( "0A6C2B2CA5B364207954171987AC9D2178561569D8205457E77CA90C32EDE282" ), // emSign Root CS CA - G3
    QStringLiteral( "8D417DB2DD8BF5E3084D1E3F196D583849D81BDD4C00C70B9D39369E96B8C782" ), // emSign ECC Root CA - G3
    QStringLiteral( "BD153ED7B0434F6886B17BCE8BBE84ED340C7132D702A8F4FA318F756ECBD6F3" ), // AAA Certificate Services
  };

  QList<QSslCertificate> caCertificates = QSslConfiguration::defaultConfiguration().caCertificates();
  QgsAuthManager *authManager = QgsApplication::authManager();
  // isDisabled() also initializes the authentication manager and its trusted CA cache
  if ( !authManager->isDisabled() )
  {
    caCertificates += authManager->trustedCaCertsCache();
  }

  QList<QSslCertificate> compromised;
  for ( const QSslCertificate &cert : std::as_const( caCertificates ) )
  {
    const QString spkiSha256 = QCryptographicHash::hash( cert.publicKey().toDer(), QCryptographicHash::Sha256 ).toHex().toUpper();
    if ( compromisedSpkiSha256.contains( spkiSha256 ) && !compromised.contains( cert ) )
    {
      QgsDebugMsgLevel( QString( "Distrusting compromised CA certificate %1" ).arg( cert.subjectDisplayName() ), 1 );
      compromised.append( cert );
    }
  }
  if ( compromised.isEmpty() )
  {
    return;
  }

  // Used by connections which do not go through QgsNetworkAccessManager
  QSslConfiguration defaultConfig = QSslConfiguration::defaultConfiguration();
  QList<QSslCertificate> defaultCaCertificates = defaultConfig.caCertificates();
  for ( const QSslCertificate &cert : std::as_const( compromised ) )
  {
    defaultCaCertificates.removeAll( cert );
  }
  defaultConfig.setCaCertificates( defaultCaCertificates );
  QSslConfiguration::setDefaultConfiguration( defaultConfig );

  // QgsNetworkAccessManager adds the QGIS trusted CA certificates to each request before running the preprocessors
  QgsNetworkAccessManager::setRequestPreprocessor( [compromised]( QNetworkRequest *request ) {
    QSslConfiguration sslConfig = request->sslConfiguration();
    QList<QSslCertificate> requestCaCertificates = sslConfig.caCertificates();
    bool changed = false;
    for ( const QSslCertificate &cert : compromised )
    {
      changed |= requestCaCertificates.removeAll( cert ) > 0;
    }
    if ( changed )
    {
      sslConfig.setCaCertificates( requestCaCertificates );
      request->setSslConfiguration( sslConfig );
    }
  } );
}

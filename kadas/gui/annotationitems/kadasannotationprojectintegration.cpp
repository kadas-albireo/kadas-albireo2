/***************************************************************************
    kadasannotationprojectintegration.cpp
    -------------------------------------
    copyright            : (C) 2026 by Denis Rouzaud
    email                : denis at opengis dot ch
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
#include <QDir>
#include <QFileInfo>

#include <qgis/qgis.h>
#include <qgis/qgsannotationitem.h>
#include <qgis/qgsannotationlayer.h>
#include <qgis/qgsannotationpictureitem.h>
#include <qgis/qgsproject.h>
#include <qgis/qgssymbollayerutils.h>
#include <qgis/qgsunittypes.h>

#include "kadas/gui/annotationitems/kadasannotationlayerhelpers.h"
#include "kadas/gui/annotationitems/kadasannotationprojectintegration.h"
#include "kadas/gui/annotationitems/kadaspictureannotationcontroller.h"


namespace
{
  QList<QgsAnnotationLayer *> annotationLayers()
  {
    QList<QgsAnnotationLayer *> result;
    const QMap<QString, QgsMapLayer *> layers = QgsProject::instance()->mapLayers();
    for ( QgsMapLayer *layer : layers )
    {
      if ( auto *al = qobject_cast<QgsAnnotationLayer *>( layer ) )
        result.append( al );
    }
    // Also include the project main annotation layer.
    if ( auto *main = QgsProject::instance()->mainAnnotationLayer() )
    {
      if ( !result.contains( main ) )
        result.append( main );
    }
    return result;
  }

  // QgsAnnotationPictureItem::writeXml stores the raw path verbatim, so attachment-dir paths break on reload; rewrite to "attachment:<name>" before save and resolve after load.

  QList<QgsAnnotationPictureItem *> picturesIn( QgsAnnotationLayer *layer )
  {
    QList<QgsAnnotationPictureItem *> result;
    const QMap<QString, QgsAnnotationItem *> items = layer->items();
    for ( QgsAnnotationItem *item : items )
    {
      if ( auto *pic = dynamic_cast<QgsAnnotationPictureItem *>( item ) )
        result.append( pic );
    }
    return result;
  }

  // (id, item) pairs for all picture items on \a layer.
  QList<QPair<QString, QgsAnnotationPictureItem *>> picturesInWithIds( QgsAnnotationLayer *layer )
  {
    QList<QPair<QString, QgsAnnotationPictureItem *>> result;
    const QMap<QString, QgsAnnotationItem *> items = layer->items();
    for ( auto it = items.constBegin(); it != items.constEnd(); ++it )
    {
      if ( auto *pic = dynamic_cast<QgsAnnotationPictureItem *>( it.value() ) )
        result.append( qMakePair( it.key(), pic ) );
    }
    return result;
  }

  bool isAttachmentIdentifier( const QString &path )
  {
    return path.startsWith( QLatin1String( "attachment:" ) );
  }

  QString toAttachmentIdentifier( const QString &absolutePath )
  {
    // QgsProject::attachmentIdentifier returns "attachment:///filename".
    return QgsProject::instance()->attachmentIdentifier( absolutePath );
  }

  bool isUnderProjectAttachmentDir( const QString &absolutePath )
  {
    if ( absolutePath.isEmpty() )
      return false;
    const QStringList attached = QgsProject::instance()->attachedFiles();
    return attached.contains( absolutePath );
  }

  // Convert live attachment paths to "attachment:..." identifiers; returns previous paths for restore.
  QHash<QgsAnnotationPictureItem *, QString> rewritePathsForSave()
  {
    QHash<QgsAnnotationPictureItem *, QString> previous;
    for ( QgsAnnotationLayer *layer : annotationLayers() )
    {
      for ( QgsAnnotationPictureItem *pic : picturesIn( layer ) )
      {
        const QString p = pic->path();
        if ( isAttachmentIdentifier( p ) )
          continue;
        if ( !isUnderProjectAttachmentDir( p ) )
          continue;
        previous.insert( pic, p );
        pic->setPath( pic->format(), toAttachmentIdentifier( p ) );
      }
    }
    return previous;
  }

  void restorePathsAfterSave( const QHash<QgsAnnotationPictureItem *, QString> &previous )
  {
    for ( auto it = previous.constBegin(); it != previous.constEnd(); ++it )
      it.key()->setPath( it.key()->format(), it.value() );
  }

  // After load, resolve "attachment:..." identifiers against the extracted archive dir.
  void resolveAttachmentPathsAfterLoad()
  {
    for ( QgsAnnotationLayer *layer : annotationLayers() )
    {
      for ( QgsAnnotationPictureItem *pic : picturesIn( layer ) )
      {
        const QString p = pic->path();
        if ( !isAttachmentIdentifier( p ) )
          continue;
        const QString resolved = QgsProject::instance()->resolveAttachmentIdentifier( p );
        if ( !resolved.isEmpty() && QFileInfo::exists( resolved ) )
          pic->setPath( pic->format(), resolved );
      }
    }
  }

  // ---- offsetFromCallout side-channel ----
  //
  // QgsAnnotationItem::writeCommonProperties drops negative offsetFromCallout (QSizeF::isValid() false), so persist it via layer customProperties instead.

  // Single source of truth for the offset side-channel key namespace, so the
  // generic customProperty walk below never has to hardcode these strings.
  const QString sOffsetKeyPrefix = QStringLiteral( "kadas:picture-offset:" );
  const QString sOffsetUnitKeyPrefix = QStringLiteral( "kadas:picture-offset-unit:" );

  QString offsetKey( const QString &itemId )
  {
    return sOffsetKeyPrefix + itemId;
  }
  QString offsetUnitKey( const QString &itemId )
  {
    return sOffsetUnitKeyPrefix + itemId;
  }
  bool isOffsetCustomProperty( const QString &key )
  {
    return key.startsWith( sOffsetKeyPrefix ) || key.startsWith( sOffsetUnitKeyPrefix );
  }

  void writePictureOffsetsToCustomProperties()
  {
    for ( QgsAnnotationLayer *layer : annotationLayers() )
    {
      // Drop every offset side-channel entry first, then rewrite only the
      // current non-default offsets. Iterating just the live pictures would
      // leak keys for deleted items, which would pile up in the project file.
      const QStringList keys = layer->customPropertyKeys();
      for ( const QString &key : keys )
      {
        if ( isOffsetCustomProperty( key ) )
          layer->removeCustomProperty( key );
      }
      for ( const auto &pair : picturesInWithIds( layer ) )
      {
        const QString id = pair.first;
        const QgsAnnotationPictureItem *pic = pair.second;
        // Skip the default (zero) offset; only side-channel non-default values.
        const QSizeF off = pic->offsetFromCallout();
        if ( off.width() == 0 && off.height() == 0 )
          continue;
        layer->setCustomProperty( offsetKey( id ), QgsSymbolLayerUtils::encodeSize( off ) );
        layer->setCustomProperty( offsetUnitKey( id ), QgsUnitTypes::encodeUnit( pic->offsetFromCalloutUnit() ) );
      }
    }
  }

  void readPictureOffsetsFromCustomProperties()
  {
    for ( QgsAnnotationLayer *layer : annotationLayers() )
    {
      for ( const auto &pair : picturesInWithIds( layer ) )
      {
        const QString id = pair.first;
        QgsAnnotationPictureItem *pic = pair.second;
        const QString sizeStr = layer->customProperty( offsetKey( id ) ).toString();
        if ( sizeStr.isEmpty() )
          continue;
        const QSizeF off = QgsSymbolLayerUtils::decodeSize( sizeStr );
        bool ok = false;
        Qgis::RenderUnit unit = QgsUnitTypes::decodeRenderUnit( layer->customProperty( offsetUnitKey( id ) ).toString(), &ok );
        if ( !ok )
          unit = pic->fixedSizeUnit();
        pic->setOffsetFromCallout( off );
        pic->setOffsetFromCalloutUnit( unit );
      }
    }
  }

  // Run ensureBalloon on every picture to migrate calloutless/default-offset pictures.
  void ensureBalloonsAfterLoad()
  {
    for ( QgsAnnotationLayer *layer : annotationLayers() )
    {
      for ( QgsAnnotationPictureItem *pic : picturesIn( layer ) )
        KadasPictureAnnotationController::ensureBalloon( pic );
    }
  }
} // namespace


KadasAnnotationProjectIntegration::KadasAnnotationProjectIntegration( QObject *parent )
  : QObject( parent )
{
  connect( QgsProject::instance(), &QgsProject::readProject, this, &KadasAnnotationProjectIntegration::onProjectRead );
  connect( QgsProject::instance(), &QgsProject::layersAdded, this, &KadasAnnotationProjectIntegration::onLayersAdded );
}

void KadasAnnotationProjectIntegration::onLayersAdded( const QList<QgsMapLayer *> &layers )
{
  for ( QgsMapLayer *layer : layers )
  {
    QgsAnnotationLayer *annoLayer = qobject_cast<QgsAnnotationLayer *>( layer );
    if ( !annoLayer )
      continue;
    // Which 3D representation shows a layer's items depends on what they are, so it has
    // to follow them: a MilX symbol drawn into a billboard layer would vanish from 3D.
    KadasAnnotationLayerHelpers::ensure3DRenderer( annoLayer );
    connect( annoLayer, &QgsAnnotationLayer::itemsChanged, annoLayer, [annoLayer] { KadasAnnotationLayerHelpers::ensure3DRenderer( annoLayer ); } );
  }
}

void KadasAnnotationProjectIntegration::prepareForSave()
{
  for ( QgsAnnotationLayer *layer : annotationLayers() )
    KadasAnnotationLayerHelpers::prepareLayerForSave( layer );
  mPicturePathsBeforeSave = rewritePathsForSave();
  writePictureOffsetsToCustomProperties();
}

void KadasAnnotationProjectIntegration::stripAfterSave()
{
  restorePathsAfterSave( mPicturePathsBeforeSave );
  mPicturePathsBeforeSave.clear();
  for ( QgsAnnotationLayer *layer : annotationLayers() )
    KadasAnnotationLayerHelpers::stripShadowsFromLayer( layer );
}

void KadasAnnotationProjectIntegration::onProjectRead( const QDomDocument & )
{
  // Rebuild Kadas items that a vanilla-QGIS round trip dropped (unknown master
  // type) but whose stock shadows survived, before the shadows get stripped.
  for ( QgsAnnotationLayer *layer : annotationLayers() )
    KadasAnnotationLayerHelpers::reconstructOrphanCrosses( layer );
  // Strip leftover shadow items from projects saved by older sessions.
  stripAfterSave();
  // Re-point picture items at the freshly-extracted attachment files.
  resolveAttachmentPathsAfterLoad();
  // Restore offset side-channel before ensureBalloon runs.
  readPictureOffsetsFromCustomProperties();
  // Migrate calloutless pictures to the canonical balloon look.
  ensureBalloonsAfterLoad();
}

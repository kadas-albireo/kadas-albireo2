/***************************************************************************
    testkadasmilx3dbillboards.cpp
    -----------------------------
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

#include <memory>

#include <QCoreApplication>
#include <QEvent>
#include <QImage>
#include <QPen>
#include <QPointer>
#include <QStandardPaths>
#include <QtTest/QTest>

#include <qgis/qgs3dmapsettings.h>
#include <qgis/qgsabstract3drenderer.h>
#include <qgis/qgsannotationlayer.h>
#include <qgis/qgsapplication.h>
#include <qgis/qgscoordinatereferencesystem.h>
#include <qgis/qgsvectorlayer.h>

#include <kadas/gui/annotationitems/kadasmilx3dbillboards.h>


/**
 * Tests the companion layers that show single point MilX symbols as billboards in 3D map views,
 * and the billboard images. Rendering symbols needs the MSS server, which tests do not have.
 */
class TestKadasMilx3DBillboards : public QObject
{
    Q_OBJECT

  private slots:
    void initTestCase();

    void billboardImage_anchorsPositionAtBottomCenter();
    void billboardImage_raisesGraphicAbovePosition();
    void billboardImage_userOffsetAddsLeaderLine();
    void billboardImage_raisesMovedGraphicAbovePosition();
    void billboardImage_rotatesAboutMovedPosition();
    void billboardImage_nullGraphic();

    void annotationLayer_getsCompanion();
    void otherLayers_getNoCompanion();
    void hiddenLayer_losesCompanion();
    void deletedLayer_losesCompanion();

  private:
    static QgsAnnotationLayer *createLayer();
    static QImage graphic( int width, int height );
    static bool hasColor( const QImage &image, const QRect &rect, const QColor &color );
    static bool isTransparent( const QImage &image, const QRect &rect );
    static void deleteDeferred();
};


void TestKadasMilx3DBillboards::initTestCase()
{
  QStandardPaths::setTestModeEnabled( true );
  QgsApplication::init();
}

QgsAnnotationLayer *TestKadasMilx3DBillboards::createLayer()
{
  auto *layer = new QgsAnnotationLayer( QStringLiteral( "MSS" ), QgsAnnotationLayer::LayerOptions( QgsCoordinateTransformContext() ) );
  layer->setCrs( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ) );
  return layer;
}

QImage TestKadasMilx3DBillboards::graphic( int width, int height )
{
  QImage image( width, height, QImage::Format_ARGB32_Premultiplied );
  image.fill( Qt::red );
  return image;
}

bool TestKadasMilx3DBillboards::hasColor( const QImage &image, const QRect &rect, const QColor &color )
{
  for ( int y = rect.top(); y <= rect.bottom(); ++y )
    for ( int x = rect.left(); x <= rect.right(); ++x )
      if ( image.pixelColor( x, y ) == color )
        return true;
  return false;
}

bool TestKadasMilx3DBillboards::isTransparent( const QImage &image, const QRect &rect )
{
  for ( int y = rect.top(); y <= rect.bottom(); ++y )
    for ( int x = rect.left(); x <= rect.right(); ++x )
      if ( image.pixelColor( x, y ).alpha() != 0 )
        return false;
  return true;
}

void TestKadasMilx3DBillboards::deleteDeferred()
{
  QCoreApplication::sendPostedEvents( nullptr, QEvent::DeferredDelete );
}


void TestKadasMilx3DBillboards::billboardImage_anchorsPositionAtBottomCenter()
{
  // A 20x10 graphic hanging above-left of the position: its bottom-right corner is the position.
  const QImage image = KadasMilx3DBillboards::billboardImage( graphic( 20, 10 ), QPoint( -20, -10 ), QPoint(), 0, QPen() );

  // Grown symmetrically sideways only, so the position is the middle of the bottom edge, where
  // QGIS anchors a picture billboard.
  QCOMPARE( image.size(), QSize( 40, 10 ) );
  QCOMPARE( image.pixelColor( 10, 5 ), QColor( Qt::red ) );
  QCOMPARE( image.pixelColor( 19, 9 ), QColor( Qt::red ) );
  QCOMPARE( image.pixelColor( 30, 5 ).alpha(), 0 );
}

void TestKadasMilx3DBillboards::billboardImage_raisesGraphicAbovePosition()
{
  // A 10x10 graphic centered on the position: the ground in front of the position would hide its lower half.
  const QImage image = KadasMilx3DBillboards::billboardImage( graphic( 10, 10 ), QPoint( -5, -5 ), QPoint(), 0, QPen() );

  // Raised until it stands on the position, the bottom edge.
  QCOMPARE( image.size(), QSize( 10, 10 ) );
  QCOMPARE( image.pixelColor( 5, 0 ), QColor( Qt::red ) );
  QCOMPARE( image.pixelColor( 5, 9 ), QColor( Qt::red ) );
}

void TestKadasMilx3DBillboards::billboardImage_userOffsetAddsLeaderLine()
{
  // A 10x10 graphic standing on its position, moved 30 px to the right.
  const QImage image = KadasMilx3DBillboards::billboardImage( graphic( 10, 10 ), QPoint( -5, -10 ), QPoint( 30, 0 ), 0, QPen( Qt::blue, 1 ) );

  // One row below the position, for the leader line's width.
  QCOMPARE( image.size(), QSize( 70, 11 ) );
  // The graphic above the moved position, 30 px right of the center.
  QCOMPARE( image.pixelColor( 65, 5 ), QColor( Qt::red ) );
  // The leader line from the position to the graphic.
  QCOMPARE( image.pixelColor( 45, 10 ), QColor( Qt::blue ) );
  // Nothing left of the position.
  QVERIFY( isTransparent( image, QRect( 0, 0, 34, 11 ) ) );
}

void TestKadasMilx3DBillboards::billboardImage_raisesMovedGraphicAbovePosition()
{
  // A 10x10 graphic centered on its position, moved 30 px right and 30 px down.
  const QImage image = KadasMilx3DBillboards::billboardImage( graphic( 10, 10 ), QPoint( -5, -5 ), QPoint( 30, 30 ), 0, QPen( Qt::blue, 1 ) );

  // Raised until it stands on the level of the position, 30 px right of the center.
  QCOMPARE( image.size(), QSize( 70, 11 ) );
  QCOMPARE( image.pixelColor( 65, 5 ), QColor( Qt::red ) );
  // The leader line still starts at the position, where the callout line ends.
  QVERIFY( hasColor( image, QRect( 35, 9, 5, 2 ), Qt::blue ) );
  // Nothing on the position's level, apart from the leader line's start.
  QVERIFY( isTransparent( image, QRect( 0, 10, 34, 1 ) ) );
  QVERIFY( isTransparent( image, QRect( 45, 10, 25, 1 ) ) );
}

void TestKadasMilx3DBillboards::billboardImage_rotatesAboutMovedPosition()
{
  // A 10x20 graphic standing above its position, turned clockwise by 90 degrees: it lies to the
  // right, centered on the position's level, and is raised to stand on it.
  const QImage image = KadasMilx3DBillboards::billboardImage( graphic( 10, 20 ), QPoint( -5, -20 ), QPoint(), 90, QPen() );

  QCOMPARE( image.size(), QSize( 40, 10 ) );
  QCOMPARE( image.pixelColor( 30, 5 ), QColor( Qt::red ) );
  QCOMPARE( image.pixelColor( 10, 5 ).alpha(), 0 );
}

void TestKadasMilx3DBillboards::billboardImage_nullGraphic()
{
  QVERIFY( KadasMilx3DBillboards::billboardImage( QImage(), QPoint(), QPoint(), 0, QPen() ).isNull() );
}

void TestKadasMilx3DBillboards::annotationLayer_getsCompanion()
{
  std::unique_ptr<QgsAnnotationLayer> layer( createLayer() );
  Qgs3DMapSettings map;
  auto *billboards = new KadasMilx3DBillboards( &map );

  map.setLayers( { layer.get() } );

  QgsAnnotationLayer *companion = billboards->companionLayer( layer.get() );
  QVERIFY( companion );
  QCOMPARE( map.layers(), QList<QgsMapLayer *>( { layer.get(), companion } ) );
  // The companion shows billboards; the layer itself stays draped.
  QVERIFY( companion->renderer3D() );
  QCOMPARE( companion->renderer3D()->type(), QStringLiteral( "annotation" ) );
  QVERIFY( !layer->renderer3D() );
  // No MilX symbol, nothing to show.
  QVERIFY( companion->items().isEmpty() );

  // Setting the same layers again keeps the companion.
  map.setLayers( { layer.get() } );
  QCOMPARE( billboards->companionLayer( layer.get() ), companion );
  QCOMPARE( map.layers(), QList<QgsMapLayer *>( { layer.get(), companion } ) );
}

void TestKadasMilx3DBillboards::otherLayers_getNoCompanion()
{
  auto vectorLayer = std::make_unique<QgsVectorLayer>( QStringLiteral( "Point?crs=EPSG:4326" ), QStringLiteral( "points" ), QStringLiteral( "memory" ) );
  std::unique_ptr<QgsAnnotationLayer> parametricLayer( createLayer() );
  parametricLayer->setCustomProperty( QStringLiteral( "kadas/annotation-type" ), QStringLiteral( "bullseye" ) );
  Qgs3DMapSettings map;
  auto *billboards = new KadasMilx3DBillboards( &map );

  map.setLayers( { vectorLayer.get(), parametricLayer.get() } );

  QVERIFY( !billboards->companionLayer( parametricLayer.get() ) );
  QCOMPARE( map.layers(), QList<QgsMapLayer *>( { vectorLayer.get(), parametricLayer.get() } ) );
}

void TestKadasMilx3DBillboards::hiddenLayer_losesCompanion()
{
  std::unique_ptr<QgsAnnotationLayer> layer( createLayer() );
  Qgs3DMapSettings map;
  auto *billboards = new KadasMilx3DBillboards( &map );
  map.setLayers( { layer.get() } );
  QVERIFY( billboards->companionLayer( layer.get() ) );

  // As the 3D layer tree does when a layer is unchecked: the list it sets lacks the companion too.
  map.setLayers( {} );

  QVERIFY( !billboards->companionLayer( layer.get() ) );
  QVERIFY( map.layers().isEmpty() );
  deleteDeferred();
}

void TestKadasMilx3DBillboards::deletedLayer_losesCompanion()
{
  auto layer = std::unique_ptr<QgsAnnotationLayer>( createLayer() );
  Qgs3DMapSettings map;
  auto *billboards = new KadasMilx3DBillboards( &map );
  map.setLayers( { layer.get() } );
  QPointer<QgsAnnotationLayer> companion = billboards->companionLayer( layer.get() );
  QVERIFY( companion );

  layer.reset();

  QVERIFY( map.layers().isEmpty() );
  deleteDeferred();
  QVERIFY( !companion );
}


QTEST_MAIN( TestKadasMilx3DBillboards )
#include "testkadasmilx3dbillboards.moc"

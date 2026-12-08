/***************************************************************************
    testkadasannotation3drenderer.cpp
    ---------------------------------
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

#include <QStandardPaths>
#include <QtTest/QTest>

#include <qgis/qgsabstract3drenderer.h>
#include <qgis/qgsannotationlayer.h>
#include <qgis/qgsannotationlayer3drenderer.h>
#include <qgis/qgsannotationlineitem.h>
#include <qgis/qgsannotationmarkeritem.h>
#include <qgis/qgsannotationpointtextitem.h>
#include <qgis/qgsapplication.h>
#include <qgis/qgscoordinatereferencesystem.h>
#include <qgis/qgslinestring.h>
#include <qgis/qgspoint.h>
#include <qgis/qgspointxy.h>
#include <qgis/qgsproject.h>

#include <kadas/gui/annotationitems/kadasannotationlayerhelpers.h>
#include <kadas/gui/annotationitems/kadasannotationprojectintegration.h>
#include <kadas/gui/annotationitems/kadasmilxannotationitem.h>


/**
 * Tests that annotation layers get the 3D representation their items show up in:
 * billboards for text / marker / picture items, terrain draping for anything the
 * billboard renderer cannot draw (MilX symbols, lines, polygons).
 */
class TestKadasAnnotation3DRenderer : public QObject
{
    Q_OBJECT

  private slots:
    void initTestCase();
    void cleanupTestCase();
    void cleanup();

    void billboardItems_getAnnotationRenderer();
    void milxItem_getsNoRenderer();
    void lineItem_getsNoRenderer();
    void milxItem_dropsAnnotationRenderer();
    void parametricLayer_getsNoRenderer();

    void projectLayer_dropsRestoredRendererForMilx();
    void projectLayer_followsItems();

  private:
    static QgsAnnotationLayer *createLayer();
    static KadasMilxAnnotationItem *createMilxItem();
    static bool hasAnnotationRenderer( const QgsAnnotationLayer *layer );

    std::unique_ptr<KadasAnnotationProjectIntegration> mIntegration;
};


void TestKadasAnnotation3DRenderer::initTestCase()
{
  QStandardPaths::setTestModeEnabled( true );
  QgsApplication::init();
  mIntegration = std::make_unique<KadasAnnotationProjectIntegration>();
}

void TestKadasAnnotation3DRenderer::cleanupTestCase()
{
  mIntegration.reset();
}

void TestKadasAnnotation3DRenderer::cleanup()
{
  QgsProject::instance()->removeAllMapLayers();
}

QgsAnnotationLayer *TestKadasAnnotation3DRenderer::createLayer()
{
  auto *layer = new QgsAnnotationLayer( QStringLiteral( "test" ), QgsAnnotationLayer::LayerOptions( QgsCoordinateTransformContext() ) );
  layer->setCrs( QgsCoordinateReferenceSystem( QStringLiteral( "EPSG:4326" ) ) );
  return layer;
}

KadasMilxAnnotationItem *TestKadasAnnotation3DRenderer::createMilxItem()
{
  auto *item = new KadasMilxAnnotationItem();
  item->setMssString( QStringLiteral( "<Symbol ID=\"SFGPUCI--------\"/>" ) );
  item->setPoints( { QgsPointXY( 7.86, 46.69 ) } );
  return item;
}

bool TestKadasAnnotation3DRenderer::hasAnnotationRenderer( const QgsAnnotationLayer *layer )
{
  return layer->renderer3D() && layer->renderer3D()->type() == QLatin1String( "annotation" );
}


void TestKadasAnnotation3DRenderer::billboardItems_getAnnotationRenderer()
{
  std::unique_ptr<QgsAnnotationLayer> layer( createLayer() );
  layer->addItem( new QgsAnnotationMarkerItem( QgsPoint( 7.86, 46.69 ) ) );
  layer->addItem( new QgsAnnotationPointTextItem( QStringLiteral( "label" ), QgsPointXY( 7.86, 46.69 ) ) );

  KadasAnnotationLayerHelpers::ensure3DRenderer( layer.get() );

  QVERIFY( hasAnnotationRenderer( layer.get() ) );
}

void TestKadasAnnotation3DRenderer::milxItem_getsNoRenderer()
{
  std::unique_ptr<QgsAnnotationLayer> layer( createLayer() );
  layer->addItem( createMilxItem() );

  KadasAnnotationLayerHelpers::ensure3DRenderer( layer.get() );

  // No renderer: the layer is draped onto the terrain, which is where libmss output shows.
  QVERIFY( !layer->renderer3D() );
}

void TestKadasAnnotation3DRenderer::lineItem_getsNoRenderer()
{
  std::unique_ptr<QgsAnnotationLayer> layer( createLayer() );
  layer->addItem( new QgsAnnotationMarkerItem( QgsPoint( 7.86, 46.69 ) ) );
  layer->addItem( new QgsAnnotationLineItem( new QgsLineString( QVector<QgsPointXY> { QgsPointXY( 7.8, 46.6 ), QgsPointXY( 7.9, 46.7 ) } ) ) );

  KadasAnnotationLayerHelpers::ensure3DRenderer( layer.get() );

  QVERIFY( !layer->renderer3D() );
}

void TestKadasAnnotation3DRenderer::milxItem_dropsAnnotationRenderer()
{
  std::unique_ptr<QgsAnnotationLayer> layer( createLayer() );
  layer->addItem( new QgsAnnotationMarkerItem( QgsPoint( 7.86, 46.69 ) ) );
  KadasAnnotationLayerHelpers::ensure3DRenderer( layer.get() );
  QVERIFY( hasAnnotationRenderer( layer.get() ) );

  layer->addItem( createMilxItem() );
  KadasAnnotationLayerHelpers::ensure3DRenderer( layer.get() );

  QVERIFY( !layer->renderer3D() );
}

void TestKadasAnnotation3DRenderer::parametricLayer_getsNoRenderer()
{
  std::unique_ptr<QgsAnnotationLayer> layer( createLayer() );
  layer->setCustomProperty( QStringLiteral( "kadas/annotation-type" ), QStringLiteral( "bullseye" ) );
  layer->addItem( new QgsAnnotationPointTextItem( QStringLiteral( "A" ), QgsPointXY( 7.86, 46.69 ) ) );

  KadasAnnotationLayerHelpers::ensure3DRenderer( layer.get() );

  QVERIFY( !layer->renderer3D() );
}

void TestKadasAnnotation3DRenderer::projectLayer_dropsRestoredRendererForMilx()
{
  // As read back from a project saved while every standard layer got a billboard
  // renderer, the MSS layer included.
  QgsAnnotationLayer *layer = createLayer();
  layer->addItem( createMilxItem() );
  auto renderer = std::make_unique<QgsAnnotationLayer3DRenderer>();
  renderer->setLayer( layer );
  layer->setRenderer3D( renderer.release() );

  QgsProject::instance()->addMapLayer( layer );

  QVERIFY( !layer->renderer3D() );
}

void TestKadasAnnotation3DRenderer::projectLayer_followsItems()
{
  QgsAnnotationLayer *layer = createLayer();
  QgsProject::instance()->addMapLayer( layer );
  QVERIFY( hasAnnotationRenderer( layer ) );

  // Drawing a MilX symbol into a billboard layer must not make it vanish from 3D.
  const QString milxId = layer->addItem( createMilxItem() );
  QVERIFY( !layer->renderer3D() );

  layer->removeItem( milxId );
  QVERIFY( hasAnnotationRenderer( layer ) );
}


QTEST_MAIN( TestKadasAnnotation3DRenderer )
#include "testkadasannotation3drenderer.moc"

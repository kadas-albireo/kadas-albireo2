
#include <QTabWidget>

#include <qgis/qgsnetworklogger.h>
#include <qgis/qgsnetworkloggerpanelwidget.h>
#include <qgis/qgssettingstree.h>

#include "kadas/core/kadassettingstree.h"

#include "kadasdevelopertoolsdockwidget.h"
#include "kadassettingseditorwidget.h"

KadasDeveloperToolsDockWidget::KadasDeveloperToolsDockWidget( QgsNetworkLogger *networkLogger, QWidget *parent )
  : QDockWidget( parent )
  , mNetworkLogger( networkLogger )

{
  setWindowTitle( tr( "Developer Tools" ) );

  // Create tab widget
  mTabWidget = new QTabWidget( this );

  // Create and add network logger panel
  mNetworkLoggerPanelWidget = new QgsNetworkLoggerPanelWidget( mNetworkLogger, mTabWidget );
  mTabWidget->addTab( mNetworkLoggerPanelWidget, tr( "Network Logger" ) );

  // Kadas registers its settings in its own tree, apart from the QGIS one
  mTabWidget->addTab( new KadasSettingsEditorWidget( KadasSettingsTree::treeRoot(), mTabWidget ), tr( "Kadas Settings" ) );
  mTabWidget->addTab( new KadasSettingsEditorWidget( QgsSettingsTree::treeRoot(), mTabWidget ), tr( "QGIS Settings" ) );

  QDockWidget::setWidget( mTabWidget );
  QDockWidget::setStyleSheet( "#mToolbar { background-color: white }" );
}

KadasDeveloperToolsDockWidget::~KadasDeveloperToolsDockWidget()
{
  delete mNetworkLoggerPanelWidget;
  delete mTabWidget;
}

void KadasDeveloperToolsDockWidget::showEvent( QShowEvent *event )
{
  mNetworkLogger->enableLogging( true );
}

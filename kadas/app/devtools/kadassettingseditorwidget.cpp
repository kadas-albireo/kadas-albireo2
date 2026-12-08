/***************************************************************************
  kadassettingseditorwidget.cpp
  -----------------------------
  Date                 : December 2026
  Copyright            : (C) 2026 by Denis Rouzaud
  Email                : denis@opengis.ch
 ***************************************************************************/

/***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#include <QDialogButtonBox>
#include <QPushButton>
#include <QTreeView>
#include <QVBoxLayout>

#include <qgis/qgssettingstreemodel.h>

#include "kadassettingseditorwidget.h"

KadasSettingsEditorWidget::KadasSettingsEditorWidget( QgsSettingsTreeNode *rootNode, QWidget *parent )
  : QWidget( parent )
  , mRootNode( rootNode )
{
  QVBoxLayout *layout = new QVBoxLayout( this );
  layout->setContentsMargins( 0, 0, 0, 0 );

  mTreeView = new QTreeView( this );
  layout->addWidget( mTreeView );

  QDialogButtonBox *buttonBox = new QDialogButtonBox( QDialogButtonBox::Apply, this );
  connect( buttonBox->button( QDialogButtonBox::Apply ), &QPushButton::clicked, this, &KadasSettingsEditorWidget::applyChanges );
  layout->addWidget( buttonBox );

  reloadModel();
}

void KadasSettingsEditorWidget::applyChanges()
{
  mModel->applyChanges();
  // The model keeps its edit markers and original values after applying, start over from the stored settings
  reloadModel();
}

void KadasSettingsEditorWidget::reloadModel()
{
  QgsSettingsTreeProxyModel *oldModel = mModel;
  QgsSettingsTreeItemDelegate *oldDelegate = mDelegate;

  mModel = new QgsSettingsTreeProxyModel( mRootNode, this );
  mDelegate = new QgsSettingsTreeItemDelegate( qobject_cast<QgsSettingsTreeModel *>( mModel->sourceModel() ), mTreeView );
  mTreeView->setModel( mModel );
  mTreeView->setItemDelegate( mDelegate );
  mTreeView->resizeColumnToContents( 0 );

  if ( oldModel )
  {
    // The source model is parented to the proxy's parent, not to the proxy
    QAbstractItemModel *oldSourceModel = oldModel->sourceModel();
    delete oldModel;
    delete oldSourceModel;
  }
  delete oldDelegate;
}

/***************************************************************************
  kadassettingseditorwidget.h
  ---------------------------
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

#ifndef KADASSETTINGSEDITORWIDGET_H
#define KADASSETTINGSEDITORWIDGET_H

#include <QWidget>

class QTreeView;
class QgsSettingsTreeItemDelegate;
class QgsSettingsTreeNode;
class QgsSettingsTreeProxyModel;

/**
 * Edits the settings of a given settings tree.
 * QgsSettingsTreeWidget is bound to the QGIS settings tree and leaves applying changes to its host.
 */
class KadasSettingsEditorWidget : public QWidget
{
    Q_OBJECT

  public:
    explicit KadasSettingsEditorWidget( QgsSettingsTreeNode *rootNode, QWidget *parent = nullptr );

  private:
    void applyChanges();
    void reloadModel();

    QgsSettingsTreeNode *mRootNode = nullptr;
    QTreeView *mTreeView = nullptr;
    QgsSettingsTreeProxyModel *mModel = nullptr;
    QgsSettingsTreeItemDelegate *mDelegate = nullptr;
};

#endif // KADASSETTINGSEDITORWIDGET_H

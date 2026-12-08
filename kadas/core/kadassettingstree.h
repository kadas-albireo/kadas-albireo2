/***************************************************************************
  kadassettingstree.h
  --------------------------------------
  Date                 : February 2023
  Copyright            : (C) 2023 by Denis Rouzaud
  Email                : denis@opengis.ch
 ***************************************************************************
 *                                                                         *
 *   This program is free software; you can redistribute it and/or modify  *
 *   it under the terms of the GNU General Public License as published by  *
 *   the Free Software Foundation; either version 2 of the License, or     *
 *   (at your option) any later version.                                   *
 *                                                                         *
 ***************************************************************************/

#ifndef KADASSETTINGSTREE_H
#define KADASSETTINGSTREE_H

#include <qgis/qgssettingsentryimpl.h>
#include <qgis/qgssettingstreenode.h>

#include "kadas/core/kadas_core.h"

/**
 * \ingroup core
 * \class KadasSettingsTree
 * \brief KadasSettingsTree holds the tree structure for the settings
 */
class KADAS_CORE_EXPORT KadasSettingsTree
{
  public:
#ifndef SIP_RUN

    /**
     * Returns the tree root node for the settings tree
     */
    static QgsSettingsTreeNode *treeRoot();

    // only create first level here
    static inline QgsSettingsTreeNode *sTreeKadas = treeRoot()->createChildNode( QStringLiteral( "kadas" ) );
    static inline QgsSettingsTreeNode *sTreePortal = treeRoot()->createChildNode( QStringLiteral( "portal" ) );
    static inline QgsSettingsTreeNode *sTreePlugins = treeRoot()->createChildNode( QStringLiteral( "plugins" ) );
    static inline QgsSettingsTreeNode *sTreeGpx = treeRoot()->createChildNode( QStringLiteral( "gpx" ) );
    static inline QgsSettingsTreeNode *sTreeSearch = treeRoot()->createChildNode( QStringLiteral( "search" ) );
    static inline QgsSettingsTreeNode *sTreeIamAuth = treeRoot()->createChildNode( QStringLiteral( "iamauth" ) );
    static inline QgsSettingsTreeNode *sTreeMilx = treeRoot()->createChildNode( QStringLiteral( "milx" ) );
    static inline QgsSettingsTreeNode *sTreeUi = treeRoot()->createChildNode( QStringLiteral( "UI" ) );
    static inline QgsSettingsTreeNode *sTreeWindows = treeRoot()->createChildNode( QStringLiteral( "Windows" ) );
    //! Settings stored by QgsSettings in its App section
    static inline QgsSettingsTreeNode *sTreeApp = treeRoot()->createChildNode( QStringLiteral( "app" ) );
    //! Kadas settings kept under the "Qgis" group inherited from QGIS 2
    static inline QgsSettingsTreeNode *sTreeLegacyQgis = treeRoot()->createChildNode( QStringLiteral( "Qgis" ) );

    // Settings shared across libraries. Their keys are kept as they were, deployments set them in their settings files.

    //! Whether map tools display the numeric input widget while digitizing.
    static inline QgsSettingsEntryBool *settingsShowNumericInput
      = new QgsSettingsEntryBool( QStringLiteral( "showNumericInput" ), sTreeKadas, false, QStringLiteral( "Whether map tools display the numeric input widget while digitizing." ) );
    static inline const QgsSettingsEntryBool *settingsIsOffline
      = new QgsSettingsEntryBool( QStringLiteral( "isOffline" ), sTreeKadas, false, QStringLiteral( "Whether the last connectivity check found Kadas offline." ) );
    static inline const QgsSettingsEntryInteger *settingsMeasureDecimals
      = new QgsSettingsEntryInteger( QStringLiteral( "measure_decimals" ), sTreeKadas, 2, QStringLiteral( "Number of decimals of measurements." ) );
    static inline const QgsSettingsEntryString *settingsGdiBaseUrl = new QgsSettingsEntryString( QStringLiteral( "gdiBaseUrl" ), sTreeKadas, QString(), QStringLiteral( "Base URL of the GDI services." ) );
    static inline const QgsSettingsEntryString *settingsSearchReferer
      = new QgsSettingsEntryString( QStringLiteral( "referer" ), sTreeSearch, QStringLiteral( "http://localhost" ), QStringLiteral( "Referer header sent to search and catalog services." ) );
    static inline const QgsSettingsEntryString *settingsLastImportExportDir
      = new QgsSettingsEntryString( QStringLiteral( "lastImportExportDir" ), sTreeUi, QStringLiteral( "." ), QStringLiteral( "Last directory used to import or export files." ) );
    static inline const QgsSettingsEntryInteger *settingsDefaultMeasureColorRed
      = new QgsSettingsEntryInteger( QStringLiteral( "default_measure_color_red" ), sTreeLegacyQgis, 255, QStringLiteral( "Red component of the measurement color." ) );
    static inline const QgsSettingsEntryInteger *settingsDefaultMeasureColorGreen
      = new QgsSettingsEntryInteger( QStringLiteral( "default_measure_color_green" ), sTreeLegacyQgis, 0, QStringLiteral( "Green component of the measurement color." ) );
    static inline const QgsSettingsEntryInteger *settingsDefaultMeasureColorBlue
      = new QgsSettingsEntryInteger( QStringLiteral( "default_measure_color_blue" ), sTreeLegacyQgis, 0, QStringLiteral( "Blue component of the measurement color." ) );

#endif

    /**
     * Returns the tree node at the given \a key
     * \note For Plugins, use createPluginTreeNode() to create nodes for plugin settings.
     */
    static const QgsSettingsTreeNode *node( const QString &key ) { return treeRoot()->childNode( key ); }

    /**
     * Creates a settings tree node for the given \a pluginName
     */
    static QgsSettingsTreeNode *createPluginTreeNode( const QString &pluginName );


    /**
     * Unregisters the tree node for the given plugin
     */
    static void unregisterPluginTreeNode( const QString &pluginName );
};

#endif // KADASSETTINGSTREE_H

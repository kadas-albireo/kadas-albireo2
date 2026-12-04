from qgis.core import (
    Qgis,
    QgsCoordinateReferenceSystem,
    QgsCoordinateTransform,
    QgsGeometry,
    QgsProject,
)
from qgis.gui import QgsMapTool, QgsRubberBand
from qgis.PyQt.QtCore import QPoint, Qt

from .ephem_tool_widget import EphemToolWidget


class EphemTool(QgsMapTool):

    def __init__(self, iface):
        QgsMapTool.__init__(self, iface.mapCanvas())

        self.iface = iface
        self.setCursor(Qt.CursorShape.ArrowCursor)
        self.widget = None
        self.pin = None

    def clean(self):
        self.iface.mapCanvas().unsetMapTool(self)

    def activate(self):
        # Never leave a previous panel docked behind the new one.
        self.removePanelAndPin()

        self.widget = EphemToolWidget(self.iface)
        self.widget.closeRequested.connect(self.close)
        self.widget.setVisible(True)
        self.pin = QgsRubberBand(self.iface.mapCanvas(), Qgis.GeometryType.Point)
        self.pin.setIcon(QgsRubberBand.IconType.ICON_SVG)
        self.pin.setSvgIcon(":/kadas/icons/pin_blue", QPoint(-32, -64))
        self.pin.setVisible(False)

        QgsMapTool.activate(self)

    def deactivate(self):
        self.removePanelAndPin()

        self.iface.mapCanvas().refresh()
        QgsMapTool.deactivate(self)

    def removePanelAndPin(self):
        if self.widget:
            self.widget.cleanup()
            # The side panel host owns the panel, so it has to be deleted
            # explicitly. deleteLater, not delete: deactivate can run inside
            # the panel's own closeRequested emission.
            self.widget.deleteLater()
            self.widget = None

        if self.pin:
            # The canvas owns the rubber band: removing it from the scene hands
            # it back to Python, which deletes it with the last reference.
            self.iface.mapCanvas().scene().removeItem(self.pin)
            self.pin = None

    def close(self):
        self.iface.mapCanvas().unsetMapTool(self)

    def canvasReleaseEvent(self, event):
        if event.button() == Qt.MouseButton.LeftButton:
            self.positionPicked(self.toMapCoordinates(event.pos()))
        elif event.button() == Qt.MouseButton.RightButton:
            self.iface.mapCanvas().unsetMapTool(self)

    def keyReleaseEvent(self, event):
        if event.key() == Qt.Key.Key_Escape:
            self.iface.mapCanvas().unsetMapTool(self)

    def positionPicked(self, pos):
        self.pin.reset()
        self.pin.setToGeometry(QgsGeometry.fromPointXY(pos))
        self.pin.setVisible(True)
        self.pin.update()
        self.iface.mapCanvas().refresh()
        mapCrs = self.iface.mapCanvas().mapSettings().destinationCrs()
        wgsCrs = QgsCoordinateReferenceSystem("EPSG:4326")
        mrcCrs = QgsCoordinateReferenceSystem("EPSG:3857")
        wgsCrst = QgsCoordinateTransform(mapCrs, wgsCrs, QgsProject.instance())
        mrcCrst = QgsCoordinateTransform(mapCrs, mrcCrs, QgsProject.instance())
        self.widget.setPos(wgsCrst.transform(pos), mrcCrst.transform(pos))
        self.widget.recompute()

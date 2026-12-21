import QtQuick

Item {
  id: resizeEdges

  property var window

  anchors.fill: parent
  z: 2
  enabled: resizeEdges.window ? resizeEdges.window.visibility !== Window.Maximized : false

  ResizeArea {
    anchors.left: parent.left
    anchors.top: topLeft.bottom
    anchors.bottom: bottomLeft.top
    width: Theme.resizeEdgeWidth
    edges: Qt.LeftEdge
    cursorShape: Qt.SizeHorCursor
  }

  ResizeArea {
    anchors.right: parent.right
    anchors.top: topRight.bottom
    anchors.bottom: bottomRight.top
    width: Theme.resizeEdgeWidth
    edges: Qt.RightEdge
    cursorShape: Qt.SizeHorCursor
  }

  ResizeArea {
    anchors.top: parent.top
    anchors.left: topLeft.right
    anchors.right: topRight.left
    height: Theme.resizeEdgeWidth
    edges: Qt.TopEdge
    cursorShape: Qt.SizeVerCursor
  }

  ResizeArea {
    anchors.bottom: parent.bottom
    anchors.left: bottomLeft.right
    anchors.right: bottomRight.left
    height: Theme.resizeEdgeWidth
    edges: Qt.BottomEdge
    cursorShape: Qt.SizeVerCursor
  }

  ResizeCorner {
    id: topLeft
    anchors.top: parent.top
    anchors.left: parent.left
    edges: Qt.TopEdge | Qt.LeftEdge
    cursorShape: Qt.SizeFDiagCursor
  }

  ResizeCorner {
    id: topRight
    anchors.top: parent.top
    anchors.right: parent.right
    edges: Qt.TopEdge | Qt.RightEdge
    cursorShape: Qt.SizeBDiagCursor
  }

  ResizeCorner {
    id: bottomLeft
    anchors.bottom: parent.bottom
    anchors.left: parent.left
    edges: Qt.BottomEdge | Qt.LeftEdge
    cursorShape: Qt.SizeBDiagCursor
  }

  ResizeCorner {
    id: bottomRight
    anchors.bottom: parent.bottom
    anchors.right: parent.right
    edges: Qt.BottomEdge | Qt.RightEdge
    cursorShape: Qt.SizeFDiagCursor
  }

  component ResizeArea: MouseArea {
    id: resizeArea

    required property int edges

    onPressed: resizeArea.parent.window.startSystemResize(resizeArea.edges)
  }

  component ResizeCorner: ResizeArea {
    width: Theme.resizeCornerSize
    height: Theme.resizeCornerSize
  }
}

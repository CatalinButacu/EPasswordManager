import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl

Rectangle {
  id: titleBar

  property var window
  readonly property bool maximized: titleBar.window?.visibility === Window.Maximized

  height: Theme.titleBarHeight
  color: Theme.side

  function toggleMaximized() {
    if (titleBar.maximized) {
      titleBar.window.showNormal()
    } else {
      titleBar.window.showMaximized()
    }
  }

  Item {
    anchors.left: parent.left
    anchors.right: buttons.left
    anchors.top: parent.top
    anchors.bottom: parent.bottom

    Row {
      anchors.left: parent.left
      anchors.leftMargin: Theme.space12
      anchors.verticalCenter: parent.verticalCenter
      spacing: Theme.space8

      IconImage {
        anchors.verticalCenter: parent.verticalCenter
        width: Theme.titleBarIconSize
        height: Theme.titleBarIconSize
        source: "icons/lock.svg"
        color: Theme.accentText
      }

      Label {
        anchors.verticalCenter: parent.verticalCenter
        text: "EPasswordManager"
        color: Theme.muted
        font.pixelSize: Theme.smallSize
        font.weight: Font.DemiBold
      }
    }

    DragHandler {
      target: null
      onActiveChanged: if (active) titleBar.window.startSystemMove()
    }

    TapHandler {
      onDoubleTapped: titleBar.toggleMaximized()
    }
  }

  Row {
    id: buttons

    anchors.right: parent.right
    anchors.top: parent.top

    CaptionButton {
      icon.source: "icons/minimize.svg"
      Accessible.name: "Minimize"
      onClicked: titleBar.window.showMinimized()
    }

    CaptionButton {
      icon.source: titleBar.maximized ? "icons/restore.svg" : "icons/maximize.svg"
      Accessible.name: titleBar.maximized ? "Restore" : "Maximize"
      onClicked: titleBar.toggleMaximized()
    }

    CaptionButton {
      closesWindow: true
      icon.source: "icons/close.svg"
      Accessible.name: "Close"
      onClicked: titleBar.window.close()
    }
  }

  Rectangle {
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    height: Theme.windowBorderWidth
    color: Theme.border
    enabled: false
  }

  component CaptionButton: Button {
    id: button

    property bool closesWindow: false

    width: Theme.titleBarButtonWidth
    height: Theme.titleBarHeight
    padding: 0
    flat: true
    hoverEnabled: true
    display: AbstractButton.IconOnly
    icon.width: Theme.titleBarIconSize
    icon.height: Theme.titleBarIconSize
    icon.color: button.hovered && button.closesWindow ? Theme.closeHoverText : Theme.text

    background: Rectangle {
      color: !button.hovered ? Theme.transparent : button.closesWindow ? Theme.closeHover : Theme.field
    }
  }
}

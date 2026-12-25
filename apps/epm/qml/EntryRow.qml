import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

ItemDelegate {
  id: row

  required property string title
  required property string username
  property bool canCopy: false
  signal copyRequested()

  implicitHeight: Theme.rowHeight
  padding: Theme.space8
  leftPadding: Theme.space12
  rightPadding: Theme.space12
  hoverEnabled: true
  Accessible.name: row.username.length > 0 ? row.title + ", " + row.username : row.title

  background: Rectangle {
    radius: Theme.controlRadius
    color: row.highlighted || row.down ? Theme.field : "transparent"
    border.width: row.activeFocus ? 2 : 0
    border.color: Theme.accent

    Rectangle {
      anchors.fill: parent
      radius: Theme.controlRadius
      color: Theme.hoverOverlay
      visible: row.hovered
    }
  }

  contentItem: RowLayout {
    spacing: Theme.space12

    LetterTile {
      text: row.title
    }

    ColumnLayout {
      Layout.fillWidth: true
      spacing: Theme.space4

      Label {
        text: row.title
        textFormat: Text.PlainText
        color: Theme.text
        font.pixelSize: Theme.bodySize
        font.weight: Font.DemiBold
        elide: Text.ElideRight
        Layout.fillWidth: true
      }

      Label {
        text: row.username
        textFormat: Text.PlainText
        visible: row.username.length > 0
        color: Theme.muted
        font.pixelSize: Theme.smallSize
        elide: Text.ElideRight
        Layout.fillWidth: true
      }
    }

    AppButton {
      visible: row.canCopy
      kind: "ghost"
      display: AbstractButton.IconOnly
      icon.source: "icons/copy.svg"
      Accessible.name: "Copy password for " + row.title
      onClicked: row.copyRequested()
    }
  }
}

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Page {
  id: page

  required property var syncView
  property bool canGoBack: true
  default property alias fields: form.data
  signal done()

  bottomPadding: Qt.inputMethod.visible ? Qt.inputMethod.keyboardRectangle.height : 0
  background: Rectangle { color: Theme.bg }

  header: ColumnLayout {
    spacing: 0

    RowLayout {
      Layout.fillWidth: true
      Layout.margins: Theme.space8
      spacing: Theme.space8

      AppButton {
        kind: "ghost"
        text: "Back"
        icon.source: "icons/back.svg"
        visible: page.canGoBack
        onClicked: page.done()
      }

      Label {
        text: page.title
        color: Theme.text
        font.pixelSize: Theme.titleSize
        font.weight: Font.DemiBold
        Layout.fillWidth: true
        Layout.leftMargin: page.canGoBack ? 0 : Theme.space8
      }

      BusyIndicator {
        running: page.syncView.busy
        visible: running
        implicitWidth: Theme.controlHeight
        implicitHeight: Theme.controlHeight
        palette.dark: Theme.accentText
        Accessible.name: "Working"
      }
    }

    Label {
      text: page.syncView.error
      visible: text !== ""
      textFormat: Text.PlainText
      color: Theme.danger
      wrapMode: Text.Wrap
      Layout.fillWidth: true
      Layout.leftMargin: Theme.space16
      Layout.rightMargin: Theme.space16
      Layout.bottomMargin: Theme.space8
    }
  }

  contentItem: Flickable {
    id: viewport

    contentWidth: viewport.width
    contentHeight: form.implicitHeight + 2 * Theme.space12
    clip: true

    ColumnLayout {
      id: form

      width: Math.min(viewport.width - 2 * Theme.space16, 520)
      x: (viewport.width - width) / 2
      y: Theme.space12
      spacing: Theme.space12
    }

    ScrollBar.vertical: ScrollBar {}
  }
}

import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Dialog {
  id: dialog

  required property var syncView
  required property string actionText
  property string message

  modal: true
  anchors.centerIn: Overlay.overlay
  width: Overlay.overlay ? Math.min(Overlay.overlay.width - 2 * Theme.space16, 420) : 420
  padding: Theme.space16
  background: Card {}

  header: Label {
    text: dialog.title
    color: Theme.text
    font.pixelSize: Theme.titleSize
    font.weight: Font.DemiBold
    wrapMode: Text.Wrap
    padding: Theme.space16
    bottomPadding: 0
  }

  contentItem: Label {
    text: dialog.message
    color: Theme.muted
    wrapMode: Text.Wrap
  }

  footer: RowLayout {
    spacing: Theme.space8

    Item { Layout.fillWidth: true }

    AppButton {
      text: "Cancel"
      kind: "secondary"
      Layout.bottomMargin: Theme.space16
      onClicked: dialog.reject()
    }

    AppButton {
      text: dialog.actionText
      kind: "danger"
      enabled: !dialog.syncView.busy
      Layout.rightMargin: Theme.space16
      Layout.bottomMargin: Theme.space16
      onClicked: dialog.accept()
    }
  }
}

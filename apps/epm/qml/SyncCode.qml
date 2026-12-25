import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

RowLayout {
  id: row

  required property var syncView
  required property string code
  required property string name
  Layout.fillWidth: true
  spacing: Theme.space8

  Label {
    text: row.code
    textFormat: Text.PlainText
    color: Theme.text
    font.family: Theme.passwordFamily
    font.pixelSize: Theme.bodySize
    wrapMode: Text.Wrap
    Layout.fillWidth: true
    Accessible.name: row.name + ": " + row.code
  }

  AppButton {
    kind: "secondary"
    text: "Copy"
    Accessible.name: "Copy " + row.name
    onClicked: row.syncView.copyText(row.code)
  }
}

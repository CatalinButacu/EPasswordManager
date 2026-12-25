import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Card {
  id: card

  required property string title
  default property alias fields: fields.data
  Layout.fillWidth: true
  implicitHeight: column.implicitHeight + 2 * Theme.space16

  data: [
    ColumnLayout {
      id: column

      anchors.fill: parent
      anchors.margins: Theme.space16
      spacing: Theme.space12

      Label {
        text: card.title
        color: Theme.text
        font.pixelSize: Theme.titleSize
        font.weight: Font.DemiBold
        wrapMode: Text.Wrap
        Layout.fillWidth: true
      }

      ColumnLayout {
        id: fields

        spacing: Theme.space12
        Layout.fillWidth: true
      }
    }
  ]
}

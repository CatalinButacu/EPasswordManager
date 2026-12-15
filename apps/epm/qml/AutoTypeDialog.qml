import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Dialog {
  id: dialog

  required property var autoType
  property var candidates: []
  property int chosen: -1
  property string chosenTitle: ""

  function refresh(search) {
    dialog.candidates = dialog.autoType.candidates(search)
    const first = dialog.candidates.length > 0 ? dialog.candidates[0] : null
    dialog.chosen = first ? first.index : -1
    dialog.chosenTitle = first ? first.title : ""
  }

  function openFor() {
    search.text = ""
    dialog.refresh("")
    dialog.open()
  }

  modal: true
  anchors.centerIn: parent
  width: Math.min(parent.width - 32, 440)
  title: "Fill login"
  standardButtons: Dialog.Cancel

  ColumnLayout {
    anchors.fill: parent
    spacing: 12

    Label {
      text: dialog.chosen < 0
          ? "No login matches '" + dialog.autoType.targetTitle + "'. Search for one."
          : "Fill '" + dialog.chosenTitle + "' into '" + dialog.autoType.targetTitle + "'?"
      wrapMode: Text.Wrap
      Layout.fillWidth: true
    }

    TextField {
      id: search
      placeholderText: "Search"
      Layout.fillWidth: true
      onTextChanged: dialog.refresh(text)
    }

    ListView {
      clip: true
      model: dialog.candidates
      Layout.fillWidth: true
      Layout.preferredHeight: Math.min(contentHeight, 240)

      delegate: ItemDelegate {
        required property var modelData

        width: ListView.view.width
        text: modelData.username.length > 0 ? modelData.title + "  ·  " + modelData.username : modelData.title
        highlighted: modelData.index === dialog.chosen
        onClicked: {
          dialog.chosen = modelData.index
          dialog.chosenTitle = modelData.title
        }
      }
    }

    Button {
      text: "Fill"
      highlighted: true
      enabled: dialog.chosen >= 0
      Layout.alignment: Qt.AlignRight
      onClicked: {
        const index = dialog.chosen
        dialog.close()
        dialog.autoType.fill(index)
      }
    }
  }
}

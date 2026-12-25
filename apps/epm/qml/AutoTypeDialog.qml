import QtQuick
import QtQuick.Controls.Basic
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
  anchors.centerIn: dialog.parent
  width: Math.min(dialog.parent.width - 2 * Theme.space16, 440)
  padding: Theme.space16
  title: "Fill login"

  background: Card {}

  header: Item {
    implicitHeight: titleLabel.implicitHeight + Theme.space16

    Label {
      id: titleLabel

      anchors.left: parent.left
      anchors.leftMargin: Theme.space16
      anchors.top: parent.top
      anchors.topMargin: Theme.space16
      text: dialog.title
      color: Theme.text
      font.pixelSize: Theme.titleSize
      font.weight: Font.DemiBold
    }
  }

  contentItem: ColumnLayout {
    spacing: Theme.space12

    Label {
      text: dialog.chosen < 0
          ? "No login matches '" + dialog.autoType.targetTitle + "'. Search for one."
          : "Fill '" + dialog.chosenTitle + "' into '" + dialog.autoType.targetTitle + "'?"
      wrapMode: Text.Wrap
      textFormat: Text.PlainText
      color: Theme.muted
      font.pixelSize: Theme.bodySize
      Layout.fillWidth: true
    }

    AppField {
      id: search

      placeholderText: "Search"
      leadingIcon: "icons/search.svg"
      Layout.fillWidth: true
      onTextChanged: dialog.refresh(search.text)
    }

    ListView {
      id: list

      clip: true
      model: dialog.candidates
      spacing: Theme.space4
      Layout.fillWidth: true
      Layout.preferredHeight: Math.min(list.contentHeight, 240, Math.max(0, dialog.parent.height - 260))

      delegate: EntryRow {
        id: candidate

        required property var modelData

        width: list.width
        title: candidate.modelData.title
        username: candidate.modelData.username
        highlighted: candidate.modelData.index === dialog.chosen
        onClicked: {
          dialog.chosen = candidate.modelData.index
          dialog.chosenTitle = candidate.modelData.title
        }
      }

      ScrollBar.vertical: ScrollBar {}
    }

    RowLayout {
      Layout.alignment: Qt.AlignRight
      spacing: Theme.space8

      AppButton {
        kind: "secondary"
        text: "Cancel"
        onClicked: dialog.reject()
      }

      AppButton {
        text: "Fill"
        enabled: dialog.chosen >= 0
        onClicked: {
          const index = dialog.chosen
          dialog.close()
          dialog.autoType.fill(index)
        }
      }
    }
  }
}

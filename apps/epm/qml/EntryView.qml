import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Page {
  id: page

  required property var session
  required property string entryId
  property bool found: false
  property string entryTitle
  property string username
  property string website
  property string notes
  signal edit()
  signal copied(string message)

  function load() {
    const stored = page.session.entry(page.entryId)
    page.found = stored.id === page.entryId
    page.entryTitle = stored.title ?? "This entry no longer exists."
    page.username = stored.username ?? ""
    page.website = stored.url ?? ""
    page.notes = stored.notes ?? ""
  }

  Component.onCompleted: page.load()
  onEntryIdChanged: page.load()
  background: Rectangle { color: Theme.bg }

  Connections {
    target: page.session.entries
    function onModelReset() { page.load() }
  }

  ScrollView {
    id: viewport

    anchors.fill: parent
    contentWidth: viewport.availableWidth
    clip: true

    ColumnLayout {
      width: viewport.availableWidth
      spacing: Theme.space24

      RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: Theme.space24
        Layout.leftMargin: Theme.space16
        Layout.rightMargin: Theme.space16
        spacing: Theme.space12

        LetterTile {
          text: page.entryTitle
          size: 56
        }

        Label {
          text: page.entryTitle
          textFormat: Text.PlainText
          color: Theme.text
          font.pixelSize: Theme.headingSize
          font.weight: Font.DemiBold
          wrapMode: Text.Wrap
          Layout.fillWidth: true
        }

        AppButton {
          kind: "secondary"
          text: "Edit"
          visible: page.found
          onClicked: page.edit()
        }
      }

      Card {
        visible: page.found
        Layout.fillWidth: true
        Layout.leftMargin: Theme.space16
        Layout.rightMargin: Theme.space16
        Layout.bottomMargin: Theme.space24
        implicitHeight: details.implicitHeight + 2 * Theme.space16

        ColumnLayout {
          id: details

          anchors.fill: parent
          anchors.margins: Theme.space16
          spacing: Theme.space12

          Repeater {
            model: [
              { label: "Username", value: page.username },
              { label: "Password", value: "\u2022".repeat(16) },
              { label: "Website", value: page.website },
              { label: "Notes", value: page.notes }
            ]

            delegate: ColumnLayout {
              id: field

              required property int index
              required property var modelData

              visible: field.index !== 3 || page.notes.length > 0
              Layout.fillWidth: true
              spacing: Theme.space12

              Rectangle {
                visible: field.index > 0
                color: Theme.border
                implicitHeight: 1
                Layout.fillWidth: true
              }

              RowLayout {
                Layout.fillWidth: true
                spacing: Theme.space12

                ColumnLayout {
                  Layout.fillWidth: true
                  spacing: Theme.space4

                  Label {
                    text: field.modelData.label
                    color: Theme.muted
                    font.pixelSize: Theme.captionSize
                  }

                  Label {
                    text: field.modelData.value
                    color: Theme.text
                    font.pixelSize: Theme.inputSize
                    font.family: field.index === 1 ? Theme.passwordFamily : page.font.family
                    textFormat: Text.PlainText
                    wrapMode: Text.Wrap
                    Layout.fillWidth: true
                  }
                }

                AppButton {
                  visible: field.index < 3
                  kind: "secondary"
                  text: "Copy"
                  topInset: Theme.space4
                  bottomInset: Theme.space4
                  Accessible.name: "Copy " + field.modelData.label.toLowerCase()
                  onClicked: {
                    if (field.index === 1) {
                      if (!page.session.copyPassword(page.entryId))
                        return
                    } else {
                      page.session.copySecret(field.modelData.value)
                    }
                    page.copied(field.modelData.label + " copied.")
                  }
                }
              }
            }
          }
        }
      }
    }
  }
}

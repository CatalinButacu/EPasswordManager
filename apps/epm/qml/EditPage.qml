import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Page {
  id: page

  required property var session
  required property string entryId
  property bool deleted: false
  signal done()

  title: page.entryId === "" ? "New entry" : "Edit entry"
  readonly property color strengthColor: passwordField.length < 12 ? Theme.warn
      : passwordField.length < 20 ? Theme.accent : Theme.good

  function load() {
    const stored = page.entryId === "" ? {} : page.session.entry(page.entryId)
    titleField.text = stored.title ?? ""
    usernameField.text = stored.username ?? ""
    urlField.text = stored.url ?? ""
    passwordField.text = stored.password ?? ""
    notesField.text = stored.notes ?? ""
  }

  Component.onCompleted: page.load()
  onEntryIdChanged: page.load()

  component FieldLabel: Label {
    color: Theme.muted
    font.pixelSize: Theme.smallSize
  }

  background: Rectangle { color: Theme.bg }

  header: RowLayout {
    spacing: Theme.space8

    AppButton {
      kind: "ghost"
      text: "Back"
      icon.source: "icons/back.svg"
      Layout.margins: Theme.space8
      onClicked: page.done()
    }

    Label {
      text: page.title
      color: Theme.text
      font.pixelSize: Theme.titleSize
      font.weight: Font.DemiBold
      Layout.fillWidth: true
    }
  }

  ScrollView {
    id: viewport

    anchors.fill: parent
    leftPadding: Theme.space16
    rightPadding: Theme.space16
    bottomPadding: Theme.space16
    contentWidth: viewport.availableWidth
    clip: true

    ColumnLayout {
      width: viewport.availableWidth
      spacing: Theme.space12

      ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.space4

        FieldLabel { text: "Title" }

        AppField {
          id: titleField

          Accessible.name: "Title"
          Layout.fillWidth: true
        }
      }

      ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.space4

        FieldLabel { text: "Username" }

        AppField {
          id: usernameField

          Accessible.name: "Username"
          Layout.fillWidth: true
        }
      }

      ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.space4

        FieldLabel { text: "Password" }

        RowLayout {
          Layout.fillWidth: true
          spacing: Theme.space4

          AppField {
            id: passwordField

            secret: true
            Accessible.name: "Password"
            echoMode: show.checked ? TextInput.Normal : TextInput.Password
            font.family: Theme.passwordFamily
            Layout.fillWidth: true
            Layout.minimumWidth: 0
          }

          AppButton {
            id: show

            kind: "ghost"
            checkable: true
            display: AbstractButton.IconOnly
            icon.source: show.checked ? "icons/eye-off.svg" : "icons/eye.svg"
            Accessible.name: show.checked ? "Hide password" : "Show password"
          }

          AppButton {
            kind: "soft"
            text: "Generate"
            onClicked: passwordField.text = page.session.generatePassword()
          }

          AppButton {
            kind: "secondary"
            text: "Copy"
            Accessible.name: "Copy password"
            onClicked: page.session.copySecret(passwordField.text)
          }
        }

        RowLayout {
          Layout.fillWidth: true
          Layout.topMargin: Theme.space4
          spacing: Theme.space8

          Rectangle {
            id: track

            implicitHeight: 6
            Layout.fillWidth: true
            color: Theme.field
            radius: Theme.smallRadius

            Rectangle {
              width: track.width * Math.min(passwordField.length / 20, 1)
              height: track.height
              color: page.strengthColor
              radius: Theme.smallRadius
            }
          }

          Label {
            text: passwordField.length < 12 ? "Weak" : passwordField.length < 20 ? "Good" : "Strong"
            color: page.strengthColor
            font.pixelSize: Theme.smallSize
          }
        }
      }

      ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.space4

        FieldLabel { text: "Website" }

        AppField {
          id: urlField

          Accessible.name: "Website"
          Layout.fillWidth: true
        }
      }

      ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.space4

        FieldLabel { text: "Notes" }

        TextArea {
          id: notesField

          Accessible.name: "Notes"
          padding: Theme.space12
          color: Theme.text
          placeholderTextColor: Theme.muted
          selectionColor: Theme.accent
          selectedTextColor: "white"
          font.pixelSize: Theme.inputSize
          wrapMode: TextEdit.Wrap
          Layout.fillWidth: true
          Layout.minimumHeight: 120

          background: Rectangle {
            radius: Theme.controlRadius
            color: Theme.field
            border.color: notesField.activeFocus ? Theme.accent : Theme.border
            border.width: 1
          }
        }
      }

      Label {
        text: page.session.error
        visible: page.session.error.length > 0
        color: Theme.danger
        wrapMode: Text.Wrap
        Layout.fillWidth: true
      }
    }
  }

  footer: Item {
    id: footerArea

    implicitHeight: actions.implicitHeight + 2 * Theme.space8

    RowLayout {
      id: actions

      anchors.fill: footerArea
      anchors.margins: Theme.space8
      anchors.leftMargin: viewport.leftPadding
      anchors.rightMargin: viewport.rightPadding
      spacing: Theme.space8

      AppButton {
        kind: "danger"
        text: "Delete"
        icon.source: "icons/trash.svg"
        visible: page.entryId !== ""
        onClicked: {
          if (page.session.removeEntry(page.entryId)) {
            page.deleted = true
            page.done()
          }
        }
      }

      Item { Layout.fillWidth: true }

      AppButton {
        kind: "secondary"
        text: "Cancel"
        onClicked: page.done()
      }

      AppButton {
        text: "Save"
        onClicked: {
          const saved = page.session.saveEntry(page.entryId, titleField.text, usernameField.text, urlField.text,
                                               passwordField.text, notesField.text)
          if (saved) {
            page.done()
          }
        }
      }
    }
  }
}

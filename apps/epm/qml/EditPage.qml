import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Page {
  id: page

  required property var session
  property int row: -1
  signal done()

  title: page.row < 0 ? "New entry" : "Edit entry"

  function load() {
    const stored = page.row < 0 ? {} : page.session.entry(page.row)
    titleField.text = stored.title ?? ""
    usernameField.text = stored.username ?? ""
    urlField.text = stored.url ?? ""
    passwordField.text = stored.password ?? ""
    notesField.text = stored.notes ?? ""
  }

  Component.onCompleted: page.load()
  onRowChanged: page.load()

  header: ToolBar {
    RowLayout {
      anchors.fill: parent

      ToolButton {
        text: "Back"
        onClicked: page.done()
      }

      Label {
        text: page.title
        font.pixelSize: 18
        Layout.fillWidth: true
      }
    }
  }

  ColumnLayout {
    anchors.fill: parent
    anchors.margins: 24
    spacing: 12

    TextField {
      id: titleField
      placeholderText: "Title"
      Layout.fillWidth: true
    }

    TextField {
      id: usernameField
      placeholderText: "Username"
      Layout.fillWidth: true
    }

    TextField {
      id: urlField
      placeholderText: "Website"
      Layout.fillWidth: true
    }

    RowLayout {
      Layout.fillWidth: true

      TextField {
        id: passwordField
        placeholderText: "Password"
        echoMode: show.checked ? TextInput.Normal : TextInput.Password
        Layout.fillWidth: true
      }

      ToolButton {
        id: show
        text: "Show"
        checkable: true
      }

      ToolButton {
        text: "Generate"
        onClicked: passwordField.text = page.session.generatePassword()
      }

      ToolButton {
        text: "Copy"
        onClicked: page.session.copySecret(passwordField.text)
      }
    }

    TextArea {
      id: notesField
      placeholderText: "Notes"
      wrapMode: TextEdit.Wrap
      Layout.fillWidth: true
      Layout.fillHeight: true
    }

    Label {
      text: page.session.error
      visible: text.length > 0
      color: Material.color(Material.Red)
      wrapMode: Text.Wrap
      Layout.fillWidth: true
    }

    RowLayout {
      Layout.fillWidth: true

      Button {
        text: "Delete"
        visible: page.row >= 0
        flat: true
        onClicked: {
          if (page.session.removeEntry(page.row)) {
            page.done()
          }
        }
      }

      Item {
        Layout.fillWidth: true
      }

      Button {
        text: "Save"
        highlighted: true
        onClicked: {
          const saved = page.session.saveEntry(page.row, titleField.text, usernameField.text, urlField.text, passwordField.text,
                                               notesField.text)
          if (saved) {
            page.done()
          }
        }
      }
    }
  }
}

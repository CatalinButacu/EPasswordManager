import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Page {
  id: page

  required property var session
  signal unlocked()

  function submit() {
    const ok = page.session.vaultExists
        ? page.session.open(password.text)
        : page.session.create(password.text, confirm.text)
    password.clear()
    confirm.clear()
    if (ok) {
      page.unlocked()
    }
  }

  ColumnLayout {
    anchors.centerIn: parent
    width: Math.min(parent.width - 48, 360)
    spacing: 16

    Label {
      text: page.session.vaultExists ? "Unlock your vault" : "Create your vault"
      font.pixelSize: 24
      Layout.fillWidth: true
    }

    TextField {
      id: password
      placeholderText: "Master password"
      echoMode: TextInput.Password
      Layout.fillWidth: true
      onAccepted: page.submit()
    }

    TextField {
      id: confirm
      visible: !page.session.vaultExists
      placeholderText: "Repeat master password"
      echoMode: TextInput.Password
      Layout.fillWidth: true
      onAccepted: page.submit()
    }

    Label {
      text: page.session.error
      visible: text.length > 0
      color: Material.color(Material.Red)
      wrapMode: Text.Wrap
      Layout.fillWidth: true
    }

    Button {
      text: page.session.vaultExists ? "Unlock" : "Create"
      highlighted: true
      Layout.fillWidth: true
      onClicked: page.submit()
    }
  }
}

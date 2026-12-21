import QtQuick
import QtQuick.Controls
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

  background: Rectangle { color: Theme.bg }

  Flickable {
    id: viewport

    anchors.fill: parent
    contentWidth: viewport.width
    contentHeight: Math.max(viewport.height, unlockCard.height + 2 * Theme.space24)
    clip: true

    Card {
      id: unlockCard

      width: Math.min(viewport.width - 2 * Theme.space24, 380)
      height: form.implicitHeight + 80
      x: (viewport.width - unlockCard.width) / 2
      y: (viewport.contentHeight - unlockCard.height) / 2

      ColumnLayout {
        id: form

        anchors.fill: parent
        anchors.margins: 40
        spacing: 20

        Rectangle {
          Layout.alignment: Qt.AlignHCenter
          implicitWidth: 56
          implicitHeight: 56
          radius: Theme.controlRadius
          color: Theme.accent

          Image {
            anchors.centerIn: parent
            width: Theme.iconSize
            height: Theme.iconSize
            source: "icons/lock.svg"
          }
        }

        ColumnLayout {
          Layout.fillWidth: true
          spacing: Theme.space8

          Label {
            text: page.session.vaultExists ? "Welcome back" : "Create your vault"
            color: Theme.text
            font.pixelSize: Theme.headingSize
            font.weight: Font.DemiBold
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            Layout.fillWidth: true
          }

          Label {
            text: page.session.vaultExists
                ? "Enter your master password to unlock your vault."
                : "Choose a strong master password."
            color: Theme.muted
            font.pixelSize: Theme.bodySize
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.Wrap
            Layout.fillWidth: true
          }
        }

        AppField {
          id: password

          placeholderText: "Master password"
          echoMode: showPassword.checked ? TextInput.Normal : TextInput.Password
          font.family: Theme.passwordFamily
          rightPadding: Theme.controlHeight
          Layout.fillWidth: true
          onAccepted: page.submit()

          AppButton {
            id: showPassword

            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            kind: "ghost"
            checkable: true
            display: AbstractButton.IconOnly
            icon.source: showPassword.checked ? "icons/eye-off.svg" : "icons/eye.svg"
            Accessible.name: showPassword.checked ? "Hide master password" : "Show master password"
          }
        }

        AppField {
          id: confirm

          visible: !page.session.vaultExists
          placeholderText: "Repeat master password"
          echoMode: showConfirm.checked ? TextInput.Normal : TextInput.Password
          font.family: Theme.passwordFamily
          rightPadding: Theme.controlHeight
          Layout.fillWidth: true
          onAccepted: page.submit()

          AppButton {
            id: showConfirm

            anchors.right: parent.right
            anchors.verticalCenter: parent.verticalCenter
            kind: "ghost"
            checkable: true
            display: AbstractButton.IconOnly
            icon.source: showConfirm.checked ? "icons/eye-off.svg" : "icons/eye.svg"
            Accessible.name: showConfirm.checked ? "Hide repeated password" : "Show repeated password"
          }
        }

        Label {
          text: page.session.error
          visible: page.session.error.length > 0
          color: Theme.danger
          wrapMode: Text.Wrap
          Layout.fillWidth: true
        }

        AppButton {
          text: page.session.vaultExists ? "Unlock" : "Create"
          Layout.fillWidth: true
          onClicked: page.submit()
        }

        Label {
          text: "Locks again after 5 minutes idle"
          color: Theme.muted
          font.pixelSize: Theme.smallSize
          horizontalAlignment: Text.AlignHCenter
          wrapMode: Text.Wrap
          Layout.fillWidth: true
        }
      }
    }
  }
}

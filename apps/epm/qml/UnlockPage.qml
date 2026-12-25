import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

Page {
  id: page

  required property var session
  required property bool syncAvailable
  property bool suggested: false
  property var backup: null
  signal unlocked()
  signal joinRequested()

  function clearFields() {
    password.clear()
    confirm.clear()
    page.suggested = false
    page.backup = null
  }

  function submit() {
    if (!submitButton.enabled) {
      return
    }
    const ok = page.session.vaultExists
        ? page.session.open(password.text)
        : page.session.create(password.text, confirm.text)
    page.clearFields()
    if (ok) {
      page.unlocked()
    }
  }

  background: Rectangle { color: Theme.bg }

  Flickable {
    id: viewport

    anchors.fill: parent
    // Keeps the buttons above the phone keyboard.
    anchors.bottomMargin: Qt.inputMethod.visible ? Qt.inputMethod.keyboardRectangle.height : 0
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
        anchors.leftMargin: unlockCard.width < 360 && page.syncAvailable
                            && !page.session.vaultExists ? Theme.space24 : 40
        anchors.rightMargin: anchors.leftMargin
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

          secret: true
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

        Label {
          id: masterHint

          text: page.session.vaultExists ? "" : page.session.masterHint(password.text)
          visible: text !== ""
          color: Theme.warn
          font.pixelSize: Theme.smallSize
          wrapMode: Text.Wrap
          Layout.fillWidth: true
        }

        AppField {
          id: confirm

          secret: true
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

        AppButton {
          text: "Suggest a passphrase"
          visible: !page.session.vaultExists
          kind: "secondary"
          Layout.fillWidth: true
          onClicked: {
            const phrase = page.session.suggestPassphrase()
            password.text = phrase
            confirm.text = phrase
            showPassword.checked = true
            showConfirm.checked = true
            password.cursorPosition = 0
            confirm.cursorPosition = 0
            page.suggested = true
          }
        }

        Label {
          text: "Write this passphrase down. It cannot be recovered."
          visible: !page.session.vaultExists && page.suggested
          color: Theme.warn
          font.pixelSize: Theme.smallSize
          wrapMode: Text.Wrap
          Layout.fillWidth: true
        }

        Label {
          text: page.session.error
          visible: page.session.error.length > 0
          color: Theme.danger
          wrapMode: Text.Wrap
          Layout.fillWidth: true
        }

        AppButton {
          text: "Restore the previous version"
          kind: "secondary"
          visible: page.session.vaultExists && page.session.backupExists && page.backup === null
          Layout.fillWidth: true
          onClicked: {
            const info = page.session.backupInfo(password.text)
            if (info.entries !== undefined) {
              page.backup = info
            }
          }
        }

        ColumnLayout {
          visible: page.session.vaultExists && page.backup !== null
          Layout.fillWidth: true
          spacing: Theme.space8

          Label {
            text: page.backup === null ? "" : "The backup has " + page.backup.entries + " entries, saved "
                + page.backup.saved + ". Your current file is kept as a copy."
            color: Theme.text
            font.pixelSize: Theme.bodySize
            wrapMode: Text.Wrap
            Layout.fillWidth: true
          }

          AppButton {
            text: "Restore"
            Layout.fillWidth: true
            onClicked: {
              if (page.session.restoreBackup(password.text)) {
                page.clearFields()
                page.unlocked()
              }
            }
          }

          AppButton {
            text: "Cancel"
            kind: "secondary"
            Layout.fillWidth: true
            onClicked: page.backup = null
          }
        }

        AppButton {
          text: "Add this device to my account"
          visible: page.syncAvailable && !page.session.vaultExists
          kind: "secondary"
          Layout.fillWidth: true
          onClicked: {
            page.clearFields()
            page.joinRequested()
          }
        }

        AppButton {
          id: submitButton

          text: page.session.vaultExists ? "Unlock" : "Create"
          enabled: page.session.vaultExists || (masterHint.text === "" && password.text.length > 0)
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

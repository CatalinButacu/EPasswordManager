import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

SyncFormPage {
  id: page

  signal joined()

  function join() {
    if (joinButton.enabled) {
      const code = factors.code
      factors.clear()
      page.syncView.join(pairing.text.trim(), code, factors.useRecovery)
    }
  }

  function unlock() {
    if (unlockButton.enabled) {
      const ok = page.syncView.unlockJoined(password.text)
      password.clear()
      if (ok)
        page.joined()
    }
  }

  title: "Add this device"
  canGoBack: !page.syncView.busy && !page.syncView.pendingJoin

  SyncCard {
    visible: !page.syncView.pendingJoin
    title: "Join your sync account"

    Label {
      text: "Get a pairing code from a device that already syncs."
      color: Theme.muted
      wrapMode: Text.Wrap
      Layout.fillWidth: true
    }

    AppField {
      id: pairing

      placeholderText: "Pairing code"
      Accessible.name: placeholderText
      secret: true
      Layout.fillWidth: true
    }

    SyncFactorFields {
      id: factors

      onAccepted: page.join()
    }

    AppButton {
      id: joinButton

      text: page.syncView.busy ? "Adding this device..." : "Add device"
      enabled: !page.syncView.busy && !page.syncView.pendingJoin && pairing.text.trim() !== "" && factors.valid
      Layout.fillWidth: true
      onClicked: page.join()
    }
  }

  SyncCard {
    visible: page.syncView.pendingJoin && !page.syncView.joinReady
    title: "Download your vault"

    Label {
      text: page.syncView.busy ? "Downloading your encrypted vault..."
                              : "This device was added. Try downloading your vault again."
      color: Theme.muted
      wrapMode: Text.Wrap
      Layout.fillWidth: true
    }

    AppButton {
      visible: !page.syncView.busy
      text: "Try again"
      enabled: !page.syncView.busy
      Layout.fillWidth: true
      onClicked: page.syncView.retryDownload()
    }
  }

  SyncCard {
    visible: page.syncView.joinReady
    title: "Unlock your vault"

    Label {
      text: "Enter the master password for your account."
      color: Theme.muted
      wrapMode: Text.Wrap
      Layout.fillWidth: true
    }

    AppField {
      id: password

      placeholderText: "Master password"
      Accessible.name: placeholderText
      secret: true
      echoMode: TextInput.Password
      Layout.fillWidth: true
      onAccepted: page.unlock()
    }

    AppButton {
      id: unlockButton

      text: "Unlock"
      enabled: !page.syncView.busy && page.syncView.joinReady && password.text !== ""
      Layout.fillWidth: true
      onClicked: page.unlock()
    }
  }

  Connections {
    target: page.syncView
    function onChanged() {
      if (page.syncView.pendingJoin)
        pairing.clear()
    }
  }
}

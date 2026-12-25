import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

SyncFormPage {
  id: page

  property bool replacing: false
  readonly property bool showingRecovery: page.syncView.recoveryCode !== ""
  readonly property bool needsSetup: page.syncView.mfaRequired || !page.syncView.hasRemoteVault
  readonly property bool showingSetup: page.needsSetup || page.replacing || page.syncView.mfaPending

  title: "Sync"
  // Keep one-time codes on this page until the request finishes.
  canGoBack: !page.syncView.busy
  StackView.onDeactivating: page.syncView.clearSecrets()

  SyncCard {
    visible: !page.syncView.configured
    title: "Create a sync account"

    Label {
      text: "The server stores only your encrypted vault and device keys."
      color: Theme.muted
      wrapMode: Text.Wrap
      Layout.fillWidth: true
    }

    AppField {
      id: invite

      placeholderText: "Invite code"
      Accessible.name: placeholderText
      secret: true
      Layout.fillWidth: true
      onAccepted: if (create.enabled) create.clicked()
    }

    Label {
      text: "An invite works once. If the server's answer is lost, ask for a new invite."
      color: Theme.muted
      wrapMode: Text.Wrap
      Layout.fillWidth: true
    }

    AppButton {
      id: create

      text: "Create sync account"
      enabled: !page.syncView.busy && invite.text.trim() !== ""
      Layout.fillWidth: true
      onClicked: {
        const code = invite.text.trim()
        invite.clear()
        page.syncView.createAccount(code)
      }
    }
  }

  SyncAuthenticator {
    visible: page.syncView.configured && !page.showingRecovery && page.showingSetup
    syncView: page.syncView
    replacing: page.replacing
    onReplaceRequested: page.replacing = true
    onCancelReplacement: page.replacing = false
  }

  SyncCard {
    visible: page.showingRecovery
    title: "Save your recovery code"

    Label {
      text: "Keep this code somewhere safe. It is shown only once."
      color: Theme.muted
      wrapMode: Text.Wrap
      Layout.fillWidth: true
    }

    SyncCode {
      syncView: page.syncView
      name: "recovery code"
      code: page.syncView.recoveryCode
    }

    AppButton {
      text: "I saved it"
      Layout.fillWidth: true
      onClicked: {
        page.replacing = false
        page.syncView.clearSecrets()
      }
    }
  }

  SyncCard {
    visible: page.syncView.configured && !page.showingRecovery
             && !page.replacing && !page.syncView.mfaPending && !page.syncView.mfaRequired
    title: "Sync your vault"

    AppButton {
      text: "Sync now"
      enabled: !page.syncView.busy
      Layout.fillWidth: true
      onClicked: page.syncView.syncNow()
    }

    AppButton {
      text: "Replace authenticator"
      kind: "secondary"
      visible: !page.needsSetup
      enabled: !page.syncView.busy
      Layout.fillWidth: true
      onClicked: page.replacing = true
    }
  }

  SyncDevices {
    visible: page.syncView.configured && !page.showingRecovery && !page.showingSetup
    syncView: page.syncView
  }

  SyncCard {
    visible: page.syncView.configured && !page.showingRecovery
    title: "Sync account"

    AppButton {
      text: "Turn off sync on this device"
      kind: "secondary"
      enabled: !page.syncView.busy
      Layout.fillWidth: true
      onClicked: confirmAccount.openFor(text,
          "This device stays registered. Use this if you can't reach the server.", false)
    }

    AppButton {
      text: "Delete sync account"
      kind: "danger"
      enabled: !page.syncView.busy
      Layout.fillWidth: true
      onClicked: confirmAccount.openFor(text,
          "This deletes the sync account for all devices. The vault on this device stays.", true)
    }
  }

  SyncConfirm {
    id: confirmAccount

    property bool deleting: false

    function openFor(action, message, deleting) {
      confirmAccount.title = action
      confirmAccount.message = message
      confirmAccount.deleting = deleting
      confirmAccount.open()
    }

    syncView: page.syncView
    actionText: deleting ? "Delete account" : "Turn off"
    onAccepted: {
      if (deleting)
        page.syncView.deleteAccount()
      else if (page.syncView.turnOff())
        page.replacing = false
    }
  }

  Connections {
    target: page.syncView
    function onChanged() {
      if (!page.syncView.configured)
        page.replacing = false
    }
  }
}

import QtQuick
import QtQuick.Controls.Basic

ApplicationWindow {
  id: window

  required property var session
  required property var autoType
  required property var updates
  required property var syncView
  readonly property bool wide: window.width >= 900
  readonly property bool desktop: Qt.platform.os !== "android" && Qt.platform.os !== "ios"
  property bool pendingAutoType: false

  function showAutoType() {
    window.pendingAutoType = false
    autoTypeDialog.openFor()
  }

  function showVault() {
    stack.replace(null, entriesPage)
    if (window.syncView.available && window.syncView.configured
        && (window.syncView.mfaPending || window.syncView.mfaRequired)) {
      stack.push(syncPage)
    }
  }

  width: 960
  height: 680
  minimumWidth: 360
  minimumHeight: 480
  flags: window.desktop ? Qt.Window | Qt.FramelessWindowHint : Qt.Window
  visible: true
  title: "EPasswordManager"
  color: Theme.bg

  Connections {
    target: window.session

    function onUnlockedChanged() {
      if (!window.session.unlocked) {
        autoTypeDialog.close()
        stack.replace(null, unlockPage)
      } else if (window.pendingAutoType) {
        window.showAutoType()
      }
    }
  }

  Connections {
    target: window.autoType

    function onRequested() {
      window.show()
      window.raise()
      window.requestActivate()
      if (window.session.unlocked) {
        window.showAutoType()
      } else {
        window.pendingAutoType = true
      }
    }
  }

  AutoTypeDialog {
    id: autoTypeDialog
    autoType: window.autoType
  }

  Connections {
    target: window.updates

    function onInstallChanged() {
      if (!window.session.unlocked && window.updates.error !== "")
        updateError.open()
    }
  }

  // Keep edits disabled until the installer takes over or returns a result.
  Dialog {
    id: updateProgress
    anchors.centerIn: parent
    modal: true
    closePolicy: Popup.NoAutoClose
    visible: window.updates.busy
    title: Qt.platform.os === "android" ? "Updating the app" : "Downloading the update"
    width: Math.min(parent.width - 2 * Theme.space16, 420)

    ProgressBar {
      width: updateProgress.availableWidth
      value: window.updates.progress
    }
  }

  Dialog {
    id: updateError
    anchors.centerIn: parent
    modal: true
    title: Qt.platform.os === "android" ? "App update" : "Update failed"
    standardButtons: Dialog.Ok
    width: Math.min(parent.width - 2 * Theme.space16, 420)

    Label {
      width: updateError.availableWidth
      text: window.updates.error
      wrapMode: Text.Wrap
    }
  }

  TitleBar {
    id: titleBar
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.top: parent.top
    visible: window.desktop
    window: Window.window
  }

  StackView {
    id: stack
    anchors.top: window.desktop ? titleBar.bottom : parent.top
    anchors.left: parent.left
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    initialItem: window.session.unlocked ? entriesPage : unlockPage
  }

  Rectangle {
    anchors.fill: parent
    z: 1
    visible: window.desktop && window.visibility !== Window.Maximized
    enabled: false
    color: Theme.transparent
    border.width: Theme.windowBorderWidth
    border.color: Theme.border
  }

  ResizeEdges {
    id: resizeEdges
    visible: window.desktop
    window: Window.window
  }

  Component {
    id: unlockPage
    UnlockPage {
      session: window.session
      syncAvailable: window.syncView.available
      onUnlocked: window.showVault()
      onJoinRequested: stack.push(joinPage)
    }
  }

  Component {
    id: entriesPage
    EntriesPage {
      session: window.session
      updates: window.updates
      syncAvailable: window.syncView.available
      wide: window.wide
      onEdit: entryId => stack.push(editPage, {entryId: entryId})
      onReport: stack.push(reportPage)
      onOpenSync: stack.push(syncPage)
    }
  }

  Component {
    id: syncPage
    SyncPage {
      syncView: window.syncView
      onDone: stack.pop()
    }
  }

  Component {
    id: joinPage
    SyncJoinPage {
      syncView: window.syncView
      onDone: stack.pop()
      onJoined: window.showVault()
    }
  }

  Component {
    id: editPage
    EditPage {
      session: window.session
      onDone: stack.pop()
    }
  }

  Component {
    id: reportPage
    ReportPage {
      session: window.session
      onDone: stack.pop()
    }
  }
}

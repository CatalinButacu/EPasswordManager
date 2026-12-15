import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

ApplicationWindow {
  id: window

  required property var session
  required property var autoType
  readonly property bool wide: width >= 720
  property bool pendingAutoType: false

  function showAutoType() {
    window.pendingAutoType = false
    autoTypeDialog.openFor()
  }

  width: 960
  height: 680
  minimumWidth: 360
  minimumHeight: 480
  visible: true
  title: "EPasswordManager"
  Material.theme: Material.System
  Material.accent: Material.Teal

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

  StackView {
    id: stack
    anchors.fill: parent
    initialItem: unlockPage
  }

  Component {
    id: unlockPage
    UnlockPage {
      session: window.session
      onUnlocked: stack.replace(null, entriesPage)
    }
  }

  Component {
    id: entriesPage
    EntriesPage {
      session: window.session
      wide: window.wide
      onEdit: row => stack.push(editPage, {row: row})
      onReport: stack.push(reportPage)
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

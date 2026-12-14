import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material

ApplicationWindow {
  id: window

  required property var session

  width: 420
  height: 680
  visible: true
  title: "EPasswordManager"
  Material.theme: Material.System
  Material.accent: Material.Teal

  StackView {
    id: stack
    anchors.fill: parent
    initialItem: unlockPage
  }

  Component {
    id: unlockPage
    UnlockPage {
      session: window.session
      onUnlocked: stack.replace(entriesPage)
    }
  }

  Component {
    id: entriesPage
    EntriesPage {
      session: window.session
      onLocked: stack.replace(unlockPage)
      onEdit: row => stack.push(editPage, {row: row})
    }
  }

  Component {
    id: editPage
    EditPage {
      session: window.session
      onDone: stack.pop()
    }
  }
}

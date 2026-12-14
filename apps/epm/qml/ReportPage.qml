import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Page {
  id: page

  required property var session
  signal done()

  readonly property var findings: page.session.report()

  function explain(issue) {
    if (issue === "weak") {
      return "Weak: easy to guess. Generate a new password."
    }
    if (issue === "reused") {
      return "Reused: the same password is used for another login."
    }
    return "Old: not changed for more than a year."
  }

  header: ToolBar {
    RowLayout {
      anchors.fill: parent

      ToolButton {
        text: "Back"
        onClicked: page.done()
      }

      Label {
        text: "Password health"
        font.pixelSize: 18
        Layout.fillWidth: true
      }
    }
  }

  ListView {
    anchors.fill: parent
    model: page.findings

    delegate: ItemDelegate {
      required property var modelData

      width: ListView.view.width
      text: modelData.title
      ToolTip.visible: hovered
      ToolTip.text: page.explain(modelData.issue)

      Label {
        anchors.right: parent.right
        anchors.rightMargin: 16
        anchors.verticalCenter: parent.verticalCenter
        text: modelData.issue
        color: modelData.issue === "weak" ? Material.color(Material.Red) : Material.color(Material.Orange)
      }
    }

    Label {
      anchors.centerIn: parent
      visible: page.findings.length === 0
      text: "All passwords look healthy."
    }
  }
}

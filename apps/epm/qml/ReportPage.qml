import QtQuick
import QtQuick.Controls.Basic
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

  background: Rectangle { color: Theme.bg }

  header: RowLayout {
    spacing: Theme.space8

    AppButton {
      kind: "ghost"
      text: "Back"
      icon.source: "icons/back.svg"
      Layout.margins: Theme.space8
      onClicked: page.done()
    }

    Label {
      text: "Password health"
      color: Theme.text
      font.pixelSize: Theme.titleSize
      font.weight: Font.DemiBold
      Layout.fillWidth: true
    }
  }

  ListView {
    id: list

    anchors.fill: parent
    anchors.margins: Theme.space16
    spacing: Theme.space8
    clip: true
    model: page.findings

    delegate: Card {
      id: finding

      required property var modelData

      width: list.width
      implicitHeight: findingRow.implicitHeight + 2 * Theme.space12

      RowLayout {
        id: findingRow

        anchors.fill: parent
        anchors.margins: Theme.space12
        spacing: Theme.space12

        LetterTile {
          text: finding.modelData.title
        }

        ColumnLayout {
          Layout.fillWidth: true
          spacing: Theme.space4

          Label {
            text: finding.modelData.title
            textFormat: Text.PlainText
            color: Theme.text
            font.pixelSize: Theme.bodySize
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            Layout.fillWidth: true
          }

          Label {
            text: page.explain(finding.modelData.issue)
            color: Theme.muted
            font.pixelSize: Theme.smallSize
            wrapMode: Text.Wrap
            Layout.fillWidth: true
          }
        }

        Rectangle {
          implicitWidth: pill.implicitWidth + 2 * Theme.space8
          implicitHeight: pill.implicitHeight + 2 * Theme.space4
          radius: 999
          color: Qt.rgba(Theme.warn.r, Theme.warn.g, Theme.warn.b, 0.15)

          Label {
            id: pill

            anchors.centerIn: parent
            text: finding.modelData.issue === "weak" ? "Weak" : finding.modelData.issue === "reused" ? "Reused" : "Old"
            color: Theme.warn
            font.pixelSize: 11
            font.weight: Font.DemiBold
          }
        }
      }
    }

    ScrollBar.vertical: ScrollBar {}
  }

  ColumnLayout {
    anchors.centerIn: parent
    spacing: Theme.space12
    visible: page.findings.length === 0

    Rectangle {
      Layout.alignment: Qt.AlignHCenter
      implicitWidth: 56
      implicitHeight: 56
      radius: Theme.tileRadius
      color: Theme.accent

      Image {
        anchors.centerIn: parent
        width: Theme.iconSize
        height: Theme.iconSize
        source: "icons/shield.svg"
      }
    }

    Label {
      text: "All passwords look healthy."
      color: Theme.muted
      font.pixelSize: Theme.bodySize
    }
  }
}

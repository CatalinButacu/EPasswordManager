import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Page {
  id: page

  required property var session
  signal locked()
  signal edit(int row)

  header: ToolBar {
    RowLayout {
      anchors.fill: parent
      anchors.leftMargin: 8

      TextField {
        placeholderText: "Search"
        Layout.fillWidth: true
        onTextChanged: page.session.setFilter(text)
      }

      ToolButton {
        text: "Lock"
        onClicked: {
          page.session.lock()
          page.locked()
        }
      }
    }
  }

  ListView {
    anchors.fill: parent
    model: page.session.entries

    delegate: ItemDelegate {
      required property int index
      required property string title
      required property string username

      width: ListView.view.width
      text: username.length > 0 ? title + "  ·  " + username : title
      onClicked: page.edit(index)
    }

    Label {
      anchors.centerIn: parent
      visible: parent.count === 0
      text: "No entries yet"
    }
  }

  RoundButton {
    text: "+"
    font.pixelSize: 24
    highlighted: true
    anchors.right: parent.right
    anchors.bottom: parent.bottom
    anchors.margins: 24
    onClicked: page.edit(-1)
  }
}

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import QtQuick.Layouts

Page {
  id: page

  required property var session
  property bool wide: false
  property int selectedRow: -2
  signal edit(int row)
  signal report()

  function open(row) {
    if (page.wide) {
      page.selectedRow = row
    } else {
      page.edit(row)
    }
  }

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
        text: "Health"
        onClicked: page.report()
      }

      ToolButton {
        text: "Lock"
        onClicked: page.session.lock()
      }
    }
  }

  RowLayout {
    anchors.fill: parent
    spacing: 0

    ListView {
      id: list
      clip: true
      model: page.session.entries
      Layout.fillHeight: true
      Layout.fillWidth: !page.wide
      Layout.preferredWidth: page.wide ? 340 : -1

      delegate: ItemDelegate {
        id: item
        required property int index
        required property string title
        required property string username

        width: ListView.view.width
        highlighted: page.wide && index === page.selectedRow
        onClicked: page.open(index)

        contentItem: RowLayout {
          Label {
            text: item.username.length > 0 ? item.title + "  ·  " + item.username : item.title
            elide: Text.ElideRight
            Layout.fillWidth: true
          }

          ToolButton {
            text: "Copy"
            onClicked: {
              page.session.copyPassword(item.index)
              copied.open()
            }
          }
        }
      }

      Label {
        anchors.centerIn: parent
        visible: list.count === 0
        text: "No entries yet"
      }
    }

    Rectangle {
      visible: page.wide
      color: Material.dividerColor
      Layout.preferredWidth: 1
      Layout.fillHeight: true
    }

    Loader {
      visible: page.wide
      active: page.wide && page.selectedRow > -2
      Layout.fillWidth: true
      Layout.fillHeight: true

      sourceComponent: EditPage {
        session: page.session
        row: page.selectedRow
        onDone: page.selectedRow = -2
      }
    }

    Label {
      visible: page.wide && page.selectedRow === -2
      text: "Select an entry or press +"
      horizontalAlignment: Text.AlignHCenter
      Layout.fillWidth: true
    }
  }

  RoundButton {
    text: "+"
    font.pixelSize: 24
    highlighted: true
    anchors.left: parent.left
    anchors.bottom: parent.bottom
    anchors.margins: 24
    onClicked: page.open(-1)
  }

  ToolTip {
    id: copied
    text: "Password copied. It is cleared in 30 seconds."
    timeout: 3000
    x: (page.width - width) / 2
    y: page.height - height - 24
  }
}

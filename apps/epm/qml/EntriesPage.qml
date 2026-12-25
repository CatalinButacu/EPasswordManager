import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Controls.impl
import QtQuick.Layouts

Page {
  id: page

  required property var session
  required property var updates
  required property bool syncAvailable
  property bool wide: false
  property string selectedId: ""
  property bool editing: false
  signal edit(string entryId)
  signal report()
  signal openSync()

  function open(entryId) {
    if (page.wide) {
      if (page.selectedId !== entryId || !page.editing) {
        page.selectedId = entryId
        page.editing = entryId === ""
      }
    } else {
      page.edit(entryId)
    }
  }

  function showCopied(message) {
    copied.text = message + " It is cleared in 30 seconds."
    copied.open()
  }

  component AddButton: AppButton {
    icon.source: "icons/plus.svg"
    display: AbstractButton.IconOnly
    Accessible.name: "New entry"
  }

  onWideChanged: {
    if (!page.wide) {
      page.selectedId = ""
      page.editing = false
    }
  }

  background: Rectangle { color: Theme.bg }

  RowLayout {
    anchors.fill: parent
    spacing: 0

    Rectangle {
      id: sidebar

      visible: page.wide
      color: Theme.side
      Layout.preferredWidth: 232
      Layout.fillHeight: true

      Rectangle {
        anchors.top: parent.top
        anchors.bottom: parent.bottom
        anchors.right: parent.right
        width: 1
        color: Theme.border
      }

      ColumnLayout {
        anchors.fill: parent
        anchors.margins: Theme.space16
        spacing: Theme.space8

        RowLayout {
          Layout.bottomMargin: Theme.space16
          spacing: Theme.space12

          Rectangle {
            implicitWidth: 32
            implicitHeight: 32
            radius: Theme.smallRadius
            color: Theme.accent

            Image {
              anchors.centerIn: parent
              width: 20
              height: 20
              source: "icons/lock.svg"
            }
          }

          Label {
            text: "EPM"
            color: Theme.text
            font.pixelSize: Theme.titleSize
            font.weight: Font.DemiBold
          }
        }

        Rectangle {
          Layout.fillWidth: true
          implicitHeight: 40
          radius: 10
          color: Theme.accentSoft

          RowLayout {
            anchors.fill: parent
            anchors.leftMargin: Theme.space12
            anchors.rightMargin: Theme.space12

            Label {
              text: "All items"
              color: Theme.accentText
              font.pixelSize: Theme.bodySize
              font.weight: Font.DemiBold
              Layout.fillWidth: true
            }

            Label {
              text: list.count
              color: Theme.accentText
              font.pixelSize: Theme.smallSize
            }
          }
        }

        AppButton {
          id: healthReport

          kind: "ghost"
          implicitHeight: 40
          visualRadius: 10
          text: "Health report"
          icon.source: "icons/shield.svg"
          Layout.fillWidth: true

          contentItem: IconLabel {
            alignment: Qt.AlignLeft | Qt.AlignVCenter
            spacing: healthReport.spacing
            mirrored: healthReport.mirrored
            display: healthReport.display
            icon: healthReport.icon
            text: healthReport.text
            font: healthReport.font
            color: healthReport.ink
          }

          onClicked: page.report()
        }

        AppButton {
          id: syncButton

          kind: "ghost"
          implicitHeight: 40
          visualRadius: 10
          text: "Sync"
          icon.source: "icons/refresh.svg"
          visible: page.syncAvailable
          Layout.fillWidth: true

          contentItem: IconLabel {
            alignment: Qt.AlignLeft | Qt.AlignVCenter
            spacing: syncButton.spacing
            mirrored: syncButton.mirrored
            display: syncButton.display
            icon: syncButton.icon
            text: syncButton.text
            font: syncButton.font
            color: syncButton.ink
          }

          onClicked: page.openSync()
        }

        Item { Layout.fillHeight: true }

        AppButton {
          kind: "secondary"
          text: "Lock now"
          icon.source: "icons/lock.svg"
          Layout.fillWidth: true
          onClicked: page.session.lock()
        }
      }
    }

    ColumnLayout {
      Layout.preferredWidth: page.wide ? 379 : -1
      Layout.fillWidth: !page.wide
      Layout.fillHeight: true
      spacing: Theme.space8

      RowLayout {
        visible: !page.wide
        Layout.fillWidth: true
        Layout.topMargin: Theme.space8
        Layout.leftMargin: Theme.space12
        Layout.rightMargin: Theme.space12
        spacing: Theme.space4

        Label {
          text: "EPM"
          color: Theme.text
          font.pixelSize: Theme.titleSize
          font.weight: Font.DemiBold
          Layout.fillWidth: true
        }

        AppButton {
          kind: "ghost"
          text: "Health"
          onClicked: page.report()
        }

        AppButton {
          kind: "ghost"
          text: "Sync"
          visible: page.syncAvailable
          onClicked: page.openSync()
        }

        AppButton {
          kind: "ghost"
          text: "Lock"
          onClicked: page.session.lock()
        }

        AddButton {
          onClicked: page.open("")
        }
      }

      Card {
        id: updateConsent

        visible: page.updates.available && !page.updates.asked
        Layout.fillWidth: true
        Layout.topMargin: page.wide ? Theme.space16 : 0
        Layout.leftMargin: Theme.space12
        Layout.rightMargin: Theme.space12
        implicitHeight: consentContent.implicitHeight + 2 * Theme.space12

        ColumnLayout {
          id: consentContent

          anchors.fill: parent
          anchors.margins: Theme.space12
          spacing: Theme.space8

          Label {
            text: "Check for updates once a day?"
            color: Theme.text
            font.pixelSize: Theme.bodySize
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            Layout.fillWidth: true
          }

          Label {
            text: "The app contacts GitHub to read a signed version file. Nothing else is sent."
            color: Theme.muted
            font.pixelSize: Theme.smallSize
            wrapMode: Text.Wrap
            Layout.fillWidth: true
          }

          Flow {
            Layout.fillWidth: true
            spacing: Theme.space8

            AppButton {
              text: "Yes"
              onClicked: page.updates.setEnabled(true)
            }

            AppButton {
              kind: "ghost"
              text: "No"
              onClicked: page.updates.setEnabled(false)
            }
          }
        }
      }

      Card {
        id: updateBanner

        visible: page.updates.newVersion !== ""
        Layout.fillWidth: true
        Layout.topMargin: page.wide && !updateConsent.visible ? Theme.space16 : 0
        Layout.leftMargin: Theme.space12
        Layout.rightMargin: Theme.space12
        implicitHeight: bannerContent.implicitHeight + 2 * Theme.space12

        ColumnLayout {
          id: bannerContent

          anchors.fill: parent
          anchors.margins: Theme.space12
          spacing: Theme.space8

          Label {
            text: "Version " + page.updates.newVersion + " is available"
            color: Theme.text
            font.pixelSize: Theme.bodySize
            font.weight: Font.DemiBold
            wrapMode: Text.Wrap
            Layout.fillWidth: true
          }

          Label {
            visible: page.updates.canInstall && page.editing
            text: "Save or cancel your edit before you update."
            color: Theme.muted
            wrapMode: Text.Wrap
            Layout.fillWidth: true
          }

          Label {
            visible: page.updates.error !== ""
            text: page.updates.error
            color: Theme.text
            wrapMode: Text.Wrap
            Layout.fillWidth: true
          }

          Flow {
            Layout.fillWidth: true
            spacing: Theme.space8

            AppButton {
              text: page.updates.canInstall ? "Update now" : "Download"
              enabled: !page.updates.busy && !(page.updates.canInstall && page.editing)
              onClicked: {
                if (page.updates.canInstall)
                  page.updates.installUpdate()
                else
                  page.updates.openDownload()
              }
            }

            AppButton {
              visible: page.updates.notesUrl !== ""
              kind: "secondary"
              text: "Release notes"
              onClicked: page.updates.openNotes()
            }

            AppButton {
              kind: "ghost"
              text: "Skip"
              enabled: !page.updates.busy
              onClicked: page.updates.skip()
            }
          }
        }
      }

      RowLayout {
        Layout.fillWidth: true
        Layout.topMargin: page.wide && !updateConsent.visible && !updateBanner.visible ? Theme.space16 : 0
        Layout.leftMargin: Theme.space12
        Layout.rightMargin: Theme.space12
        spacing: Theme.space8

        AppField {
          id: search

          placeholderText: "Search"
          leftPadding: Theme.controlHeight
          Layout.fillWidth: true

          IconImage {
            anchors.left: search.left
            anchors.leftMargin: 14
            anchors.verticalCenter: search.verticalCenter
            width: 18
            height: 18
            source: "icons/search.svg"
            color: Theme.muted
          }

          onTextChanged: page.session.setFilter(search.text)
        }

        AddButton {
          visible: page.wide
          onClicked: page.open("")
        }
      }

      Item {
        Layout.fillWidth: true
        Layout.fillHeight: true
        Layout.leftMargin: Theme.space12
        Layout.rightMargin: Theme.space12

        ListView {
          id: list

          anchors.fill: parent
          clip: true
          spacing: Theme.space4
          model: page.session.entries

          delegate: EntryRow {
            id: item

            required property string entryId

            width: list.width
            canCopy: true
            highlighted: page.wide && item.entryId === page.selectedId
            onClicked: page.open(item.entryId)
            onCopyRequested: {
              if (page.session.copyPassword(item.entryId))
                page.showCopied("Password copied.")
            }
          }

          ScrollBar.vertical: ScrollBar {}
        }

        Label {
          anchors.centerIn: parent
          visible: list.count === 0
          text: "No entries yet"
          color: Theme.muted
          font.pixelSize: Theme.bodySize
        }
      }
    }

    Rectangle {
      visible: page.wide
      color: Theme.border
      Layout.preferredWidth: 1
      Layout.fillHeight: true
    }

    Item {
      visible: page.wide
      Layout.fillWidth: true
      Layout.fillHeight: true
      Layout.minimumWidth: 0

      Label {
        anchors.centerIn: parent
        visible: !page.editing && page.selectedId === ""
        text: "Select an entry or press +"
        color: Theme.muted
        font.pixelSize: Theme.bodySize
      }

      Loader {
        anchors.fill: parent
        active: page.wide && !page.editing && page.selectedId !== ""
        sourceComponent: EntryView {
          session: page.session
          entryId: page.selectedId
          onEdit: page.editing = true
          onCopied: message => page.showCopied(message)
        }
      }

      Loader {
        anchors.fill: parent
        active: page.wide && page.editing
        sourceComponent: EditPage {
          id: editor

          session: page.session
          entryId: page.selectedId
          onDone: {
            if (editor.deleted)
              page.selectedId = ""
            page.editing = false
          }
        }
      }
    }
  }

  ToolTip {
    id: copied

    timeout: 3000
    x: (page.width - copied.width) / 2
    y: page.height - copied.height - Theme.space24
    padding: Theme.space12

    background: Card { radius: Theme.controlRadius }

    contentItem: Label {
      text: copied.text
      color: Theme.text
      font.pixelSize: Theme.smallSize
    }
  }
}

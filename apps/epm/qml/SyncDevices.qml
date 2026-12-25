pragma ComponentBehavior: Bound
import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

SyncCard {
  id: card

  required property var syncView
  property bool requested: false

  function loadDevices() {
    if (card.visible && !card.requested && !card.syncView.busy) {
      card.requested = true
      card.syncView.refreshDevices()
    }
  }

  title: "Devices"

  onVisibleChanged: {
    if (visible)
      Qt.callLater(card.loadDevices)
    else
      requested = false
  }
  Component.onCompleted: Qt.callLater(card.loadDevices)

  Connections {
    target: card.syncView
    function onChanged() { Qt.callLater(card.loadDevices) }
  }

  AppButton {
    text: "Add a device"
    enabled: card.syncView.hasRemoteVault && !card.syncView.busy
    Layout.fillWidth: true
    onClicked: card.syncView.pairingCode()
  }

  ColumnLayout {
    visible: card.syncView.pairingCodeText !== ""
    Layout.fillWidth: true
    spacing: Theme.space8

    Label {
      text: "Enter this pairing code on the other device."
      color: Theme.muted
      wrapMode: Text.Wrap
      Layout.fillWidth: true
    }

    SyncCode {
      syncView: card.syncView
      name: "pairing code"
      code: card.syncView.pairingCodeText
    }

    Label {
      text: "Expires " + Qt.formatDateTime(new Date(card.syncView.pairingExpires * 1000),
                                          Qt.locale().dateTimeFormat(Locale.ShortFormat))
      color: Theme.muted
      wrapMode: Text.Wrap
      Layout.fillWidth: true
    }
  }

  Repeater {
    model: card.syncView.devices

    RowLayout {
      id: device

      required property var modelData
      Layout.fillWidth: true
      spacing: Theme.space8

      ColumnLayout {
        Layout.fillWidth: true
        spacing: Theme.space4

        Label {
          text: device.modelData.thisDevice ? "This device" : "Device " + device.modelData.id.slice(0, 8)
          color: Theme.text
          textFormat: Text.PlainText
          wrapMode: Text.Wrap
          Layout.fillWidth: true
        }

        Label {
          text: "Added " + Qt.formatDate(new Date(device.modelData.added * 1000),
                                        Qt.locale().dateFormat(Locale.ShortFormat))
          color: Theme.muted
          wrapMode: Text.Wrap
          Layout.fillWidth: true
        }
      }

      AppButton {
        text: "Remove"
        kind: "danger"
        enabled: !card.syncView.busy
        onClicked: {
          removeDevice.deviceId = device.modelData.id
          removeDevice.message = device.modelData.thisDevice
              ? "This stops sync here and removes this device from the account. The vault on this device stays."
              : "This device will no longer be able to sync. Its local vault stays."
          removeDevice.open()
        }
      }
    }
  }

  AppButton {
    text: "Refresh devices"
    kind: "ghost"
    enabled: !card.syncView.busy
    Layout.fillWidth: true
    onClicked: card.syncView.refreshDevices()
  }

  SyncConfirm {
    id: removeDevice

    property string deviceId
    syncView: card.syncView
    actionText: "Remove"
    title: "Remove device?"
    onAccepted: card.syncView.removeDevice(deviceId)
  }
}

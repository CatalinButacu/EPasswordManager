import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Layouts

SyncCard {
  id: card

  required property var syncView
  property bool replacing: false
  property bool restarting: false
  signal replaceRequested()
  signal cancelReplacement()
  readonly property bool hasKey: card.syncView.mfaSecret !== ""
  readonly property bool confirming: card.hasKey || card.syncView.mfaPending

  title: card.replacing || card.syncView.mfaReplacing ? "Replace authenticator" : "Set up authenticator"
  onConfirmingChanged: if (!confirming) restarting = false

  Label {
    text: card.restarting ? "Use a code from your old authenticator or a recovery code."
          : card.hasKey ? "Scan this code or enter the key in your authenticator app."
          : card.confirming ? "Enter the code from the authenticator you just set up."
          : card.replacing ? "Enter a current code or your recovery code to get a new key."
          : "Use an authenticator app to protect your sync account."
    color: Theme.muted
    wrapMode: Text.Wrap
    Layout.fillWidth: true
  }

  SyncFactorFields {
    id: authorization

    visible: card.replacing && !card.confirming
    onAccepted: if (begin.enabled) begin.clicked()
  }

  AppButton {
    id: begin

    visible: !card.confirming
    text: card.replacing ? "Get a new key" : "Set up authenticator"
    enabled: visible && !card.syncView.busy && (!card.replacing || authorization.valid)
    Layout.fillWidth: true
    onClicked: {
      if (card.replacing) {
        const code = authorization.code
        authorization.clear()
        card.syncView.replaceMfa(code, authorization.useRecovery)
      } else {
        card.syncView.beginMfa()
      }
    }
  }

  Rectangle {
    id: qr

    readonly property var modules: card.syncView.qrModules
    readonly property int count: qr.modules.length
    readonly property int moduleSize: Math.floor(200 / (qr.count + 8))

    visible: card.hasKey && !card.restarting && qr.count > 0
    color: "white"
    implicitWidth: (qr.count + 8) * qr.moduleSize
    implicitHeight: implicitWidth
    Layout.alignment: Qt.AlignHCenter
    Accessible.name: "Authenticator QR code"

    Canvas {
      id: canvas

      anchors.fill: parent
      onPaint: {
        const context = getContext("2d")
        context.clearRect(0, 0, width, height)
        context.fillStyle = "black"
        for (let y = 0; y < qr.count; ++y) {
          for (let x = 0; x < qr.count; ++x) {
            if (qr.modules[y][x] === "1")
              context.fillRect((x + 4) * qr.moduleSize, (y + 4) * qr.moduleSize,
                               qr.moduleSize, qr.moduleSize)
          }
        }
      }

      Connections {
        target: card.syncView
        function onChanged() { canvas.requestPaint() }
      }
    }
  }

  SyncCode {
    visible: card.hasKey && !card.restarting
    syncView: card.syncView
    name: "authenticator key"
    code: card.syncView.mfaSecret
  }

  AppButton {
    visible: card.hasKey && !card.restarting
    kind: "secondary"
    text: "Open authenticator"
    Layout.fillWidth: true
    onClicked: Qt.openUrlExternally(card.syncView.otpauthUri)
  }

  AuthenticatorField {
    id: confirmation

    visible: card.confirming && !card.restarting
    onAccepted: if (confirm.enabled) confirm.clicked()
  }

  AppButton {
    id: confirm

    text: "Confirm"
    visible: card.confirming && !card.restarting
    enabled: visible && !card.syncView.busy && confirmation.acceptableInput
    Layout.fillWidth: true
    onClicked: {
      const code = confirmation.text
      confirmation.clear()
      card.syncView.confirmMfa(code)
    }
  }

  SyncFactorFields {
    id: restartAuthorization

    visible: card.confirming && card.syncView.mfaReplacing && card.restarting
    onAccepted: if (restart.enabled) restart.clicked()
  }

  AppButton {
    id: restart

    text: "Make a new key"
    kind: "secondary"
    visible: card.confirming
    enabled: visible && !card.syncView.busy
             && (!card.syncView.mfaReplacing || !card.restarting || restartAuthorization.valid)
    Layout.fillWidth: true
    onClicked: {
      confirmation.clear()
      if (card.syncView.mfaReplacing) {
        if (!card.restarting) {
          card.restarting = true
          return
        }
        const code = restartAuthorization.code
        restartAuthorization.clear()
        card.restarting = false
        card.syncView.replaceMfa(code, restartAuthorization.useRecovery)
      } else {
        card.syncView.beginMfa()
      }
    }
  }

  AppButton {
    text: "Cancel"
    kind: "ghost"
    visible: card.restarting
    Layout.fillWidth: true
    onClicked: {
      restartAuthorization.clear()
      card.restarting = false
    }
  }

  AppButton {
    text: "Replace authenticator"
    kind: "ghost"
    visible: !card.confirming && !card.replacing && !card.syncView.mfaRequired
    enabled: !card.syncView.busy
    Layout.fillWidth: true
    onClicked: card.replaceRequested()
  }

  AppButton {
    text: "Cancel replacement"
    kind: "ghost"
    visible: card.replacing && !card.confirming
    enabled: !card.syncView.busy
    Layout.fillWidth: true
    onClicked: {
      authorization.clear()
      card.cancelReplacement()
    }
  }
}

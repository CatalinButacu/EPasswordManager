import QtQuick
import QtQuick.Layouts

ColumnLayout {
  id: fields

  property bool useRecovery: false
  readonly property string code: fields.useRecovery ? recovery.text.trim() : authenticator.text
  readonly property bool valid: fields.useRecovery ? fields.code !== "" : authenticator.acceptableInput
  signal accepted()

  function clear() {
    authenticator.clear()
    recovery.clear()
  }

  Layout.fillWidth: true
  spacing: Theme.space8

  AppButton {
    kind: "soft"
    text: fields.useRecovery ? "Use an authenticator code" : "Use a recovery code"
    Layout.fillWidth: true
    onClicked: {
      fields.clear()
      fields.useRecovery = !fields.useRecovery
    }
  }

  AuthenticatorField {
    id: authenticator

    visible: !fields.useRecovery
    onAccepted: fields.accepted()
  }

  AppField {
    id: recovery

    visible: fields.useRecovery
    placeholderText: "Recovery code"
    Accessible.name: placeholderText
    secret: true
    Layout.fillWidth: true
    onAccepted: fields.accepted()
  }
}

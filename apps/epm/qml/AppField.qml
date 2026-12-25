import QtQuick
import QtQuick.Controls.Basic
import QtQuick.Effects

TextField {
  id: field

  property url leadingIcon
  property bool secret: false

  // Stops the phone keyboard from learning a password, also while it is shown.
  inputMethodHints: field.secret
      ? Qt.ImhSensitiveData | Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase : Qt.ImhNone

  implicitHeight: Theme.controlHeight
  padding: Theme.space12
  leftPadding: field.leadingIcon.toString().length > 0 ? Theme.controlHeight : Theme.space12
  color: Theme.text
  placeholderTextColor: Theme.muted
  selectionColor: Theme.accent
  selectedTextColor: "white"
  font.pixelSize: Theme.inputSize
  verticalAlignment: TextInput.AlignVCenter

  background: Rectangle {
    radius: Theme.controlRadius
    color: Theme.field
    border.color: field.activeFocus ? Theme.accent : Theme.border
    border.width: 1
  }

  Image {
    anchors.left: field.left
    anchors.leftMargin: Theme.space12
    anchors.verticalCenter: field.verticalCenter
    width: 20
    height: 20
    source: field.leadingIcon
    visible: field.leadingIcon.toString().length > 0
    layer.enabled: true
    layer.effect: MultiEffect {
      colorization: 1
      colorizationColor: Theme.muted
    }
  }
}

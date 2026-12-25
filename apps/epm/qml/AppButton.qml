import QtQuick
import QtQuick.Controls.Basic

Button {
  id: button

  property string kind: "primary"
  property int visualRadius: Theme.controlRadius
  readonly property color fill: button.kind === "primary" ? Theme.accent
      : button.kind === "secondary" ? Theme.surface
      : button.kind === "soft" ? Theme.accentSoft : "transparent"
  readonly property color ink: button.kind === "primary" ? "white"
      : button.kind === "danger" ? Theme.danger
      : button.kind === "ghost" ? Theme.muted
      : button.kind === "soft" ? Theme.accentText : Theme.text

  implicitWidth: Math.max(Theme.controlHeight, button.implicitContentWidth + button.leftPadding + button.rightPadding)
  implicitHeight: Theme.controlHeight
  leftPadding: button.display === AbstractButton.IconOnly ? 0 : Theme.space12
  rightPadding: button.leftPadding
  spacing: Theme.space8
  hoverEnabled: true
  font.pixelSize: Theme.bodySize
  font.weight: Font.DemiBold
  opacity: button.enabled ? 1 : 0.5
  palette.buttonText: button.ink
  icon.color: button.ink
  icon.width: 20
  icon.height: 20

  background: Rectangle {
    radius: button.visualRadius
    color: button.colorForState()
    border.width: button.activeFocus ? 2 : button.kind === "secondary" ? 1 : 0
    border.color: button.activeFocus ? Theme.accent : Theme.border
  }

  function colorForState() {
    if (button.down) {
      return button.fill.a > 0 ? Qt.darker(button.fill, 1.15) : Theme.field
    }
    if (button.hovered) {
      return button.fill.a > 0
          ? (button.fill === Theme.surface && !Theme.dark ? Theme.field : Qt.lighter(button.fill, 1.12))
          : Theme.hoverOverlay
    }
    return button.fill
  }
}

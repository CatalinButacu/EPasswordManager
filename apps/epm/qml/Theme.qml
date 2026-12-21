pragma Singleton
import QtQuick

QtObject {
  id: theme

  readonly property bool dark: Qt.styleHints.colorScheme !== Qt.Light
  readonly property color bg: theme.dark ? "#0E1016" : "#F6F7FA"
  readonly property color side: theme.dark ? "#12151D" : "#FFFFFF"
  readonly property color surface: theme.dark ? "#171B25" : "#FFFFFF"
  readonly property color field: theme.dark ? "#1E2330" : "#EEF0F5"
  readonly property color border: theme.dark ? "#262C3A" : "#E1E4EC"
  readonly property color text: theme.dark ? "#E8EAF0" : "#141824"
  readonly property color muted: theme.dark ? "#9AA3B5" : "#5B6476"
  readonly property color warn: theme.dark ? "#F6A35C" : "#A4500F"
  readonly property color good: theme.dark ? "#4CC38A" : "#177A4E"
  readonly property color danger: theme.dark ? "#F07178" : "#B3261E"
  readonly property color accent: "#4F6BED"
  readonly property color accentSoft: theme.dark ? Qt.rgba(79 / 255, 107 / 255, 237 / 255, 0.18) : "#E4E9FD"
  readonly property color accentText: theme.dark ? "#AFC0FF" : "#3045B5"
  readonly property color hoverOverlay: theme.dark ? Qt.rgba(1, 1, 1, 0.06) : Qt.rgba(0, 0, 0, 0.05)
  readonly property color transparent: "transparent"
  readonly property color closeHover: "#E81123"
  readonly property color closeHoverText: "#FFFFFF"

  readonly property int controlRadius: 12
  readonly property int cardRadius: 16
  readonly property int tileRadius: 12
  readonly property int smallRadius: 8
  readonly property int controlHeight: 44
  readonly property int tileSize: 40
  readonly property int iconSize: 24
  readonly property int rowHeight: 60
  readonly property int windowBorderWidth: 1
  readonly property int titleBarHeight: 40
  readonly property int titleBarButtonWidth: 46
  readonly property int titleBarIconSize: 16
  readonly property int resizeEdgeWidth: 6
  readonly property int resizeCornerSize: 12

  readonly property int space4: 4
  readonly property int space8: 8
  readonly property int space12: 12
  readonly property int space16: 16
  readonly property int space24: 24
  readonly property int space32: 32

  readonly property int captionSize: 12
  readonly property int smallSize: 13
  readonly property int bodySize: 14
  readonly property int inputSize: 15
  readonly property int titleSize: 18
  readonly property int headingSize: 24
  readonly property string passwordFamily: Qt.platform.os === "windows" ? "Consolas" : "monospace"
}

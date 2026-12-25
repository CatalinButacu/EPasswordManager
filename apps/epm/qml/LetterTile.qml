import QtQuick
import QtQuick.Controls.Basic

Rectangle {
  id: tile

  property string text
  property int size: Theme.tileSize
  readonly property list<color> colors: ["#2F6FDB", "#0E9F8E", "#8B5CF6", "#C2410C", "#DB2777", "#475569"]

  implicitWidth: tile.size
  implicitHeight: tile.size
  radius: Theme.tileRadius
  color: tile.colorForText()

  function colorForText() {
    let hash = 0
    for (let i = 0; i < tile.text.length; ++i) {
      hash = (31 * hash + tile.text.charCodeAt(i)) | 0
    }
    return tile.colors[Math.abs(hash) % tile.colors.length]
  }

  Label {
    anchors.centerIn: tile
    text: (Array.from(tile.text.trim())[0] ?? "").toUpperCase()
    color: "white"
    font.pixelSize: tile.size > Theme.tileSize ? Theme.headingSize : Theme.titleSize
    font.weight: Font.DemiBold
  }
}

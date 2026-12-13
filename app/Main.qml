import QtQuick

Window {
    required property string appVersion
    required property string features

    width: 480
    height: 320
    visible: true
    title: "EPasswordManager"

    Column {
        anchors.centerIn: parent
        spacing: 8

        Text { text: "EPasswordManager"; font.pixelSize: 24 }
        Text { text: "Version " + appVersion }
        Text { text: "Features: " + (features.length > 0 ? features : "none") }
        Text { text: "Platform: " + Qt.platform.os }
    }
}

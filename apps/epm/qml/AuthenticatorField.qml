import QtQuick
import QtQuick.Layouts

AppField {
  id: field

  placeholderText: "6-digit authenticator code"
  Accessible.name: placeholderText
  secret: true
  inputMethodHints: Qt.ImhDigitsOnly | Qt.ImhSensitiveData | Qt.ImhNoPredictiveText
  maximumLength: 6
  validator: RegularExpressionValidator { regularExpression: /[0-9]{6}/ }
  Layout.fillWidth: true
}

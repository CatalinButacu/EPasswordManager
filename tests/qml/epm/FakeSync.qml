import QtQuick

QtObject {
  id: fake

  property bool available: true
  property bool busy: false
  property bool configured: false
  property bool synced: false
  property bool hasRemoteVault: synced
  property bool mfaRequired: false
  property bool mfaPending: false
  property bool mfaReplacing: false
  property bool pendingJoin: false
  property bool joinReady: false
  property string error: ""
  property string mfaSecret: ""
  property string otpauthUri: ""
  property var qrModules: []
  property string recoveryCode: ""
  property string pairingCodeText: ""
  property int pairingExpires: 0
  property var devices: []
  property string lastRemoval: ""
  property bool recoveryJoin: false
  property int setups: 0
  required property QtObject session

  signal changed()

  function createAccount(code) {
    configured = true
    changed()
  }

  function beginMfa() {
    ++setups
    mfaPending = true
    mfaSecret = "ABCDE234ABCDE234ABCDE234ABCDE234"
    const rows = []
    for (let y = 0; y < 33; ++y) {
      let row = ""
      for (let x = 0; x < 33; ++x) {
        const mx = x >= 26 && y < 7 ? x - 26 : x
        const my = y >= 26 && x < 7 ? y - 26 : y
        const edge = Math.max(Math.abs(mx - 3), Math.abs(my - 3))
        row += edge <= 3 ? (edge === 2 ? "0" : "1") : ((x * y + x + y) % 5 < 2 ? "1" : "0")
      }
      rows.push(row)
    }
    qrModules = rows
    changed()
  }

  function replaceMfa(code, recovery) {
    mfaReplacing = true
    beginMfa()
  }

  function confirmMfa(code) {
    clearSecrets()
    mfaRequired = false
    mfaPending = false
    mfaReplacing = false
    synced = true
    recoveryCode = "ABCD-EFGH-IJKL-MNOP-QRST-UVWX-YZ"
    changed()
  }

  function pairingCode() {
    pairingCodeText = "2345-6789-ABCD-EFGH-IJKL-MNOP-QR"
    pairingExpires = 1798157700
  }

  function refreshDevices() {
    devices = [
      {id: "0123456789abcdef", thisDevice: true, added: 1798100000},
      {id: "23456789abcdef01", thisDevice: false, added: 1798110000}
    ]
  }

  function removeDevice(id) {
    lastRemoval = id
  }

  function clearSecrets() {
    mfaSecret = ""
    qrModules = []
    recoveryCode = ""
    pairingCodeText = ""
    devices = []
    changed()
  }

  function join(pairing, code, recovery) {
    recoveryJoin = recovery
    busy = true
    changed()
  }

  function retryDownload() {
    error = ""
    joinReady = true
    changed()
  }

  function unlockJoined(password) {
    configured = true
    synced = true
    mfaRequired = recoveryJoin
    pendingJoin = false
    joinReady = false
    return session.open(password)
  }
}

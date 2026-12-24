pragma ComponentBehavior: Bound
import QtQuick
import QtTest
import Epm

TestCase {
  id: test

  name: "SyncScreens"
  when: windowShown

  Component {
    id: app

    Main {
      id: parentSession

      session: QtObject {
        property bool vaultExists: false
        property bool unlocked: false
        property bool backupExists: false
        property string error: ""
        property var entries: []
        onUnlockedChanged: if (!unlocked) parentSession.syncView.clearSecrets()
        function setFilter(text) {}
        function masterHint(text) { return "" }
        function open(password) {
          vaultExists = true
          unlocked = true
          return true
        }
      }
      syncView: FakeSync { session: parentSession.session }
      updates: QtObject {
        property bool available: false
        property bool busy: false
        property bool canInstall: false
        property real progress: 0
        property string newVersion: ""
        property string error: ""
        signal installChanged()
      }
      autoType: QtObject {
        signal requested()
      }
    }
  }

  function find(item, property, value, predicate) {
    if (!item.visible)
      return null
    if ((property === null || item[property] === value) && (!predicate || predicate(item)))
      return item
    for (const child of item.children) {
      const match = find(child, property, value, predicate)
      if (match)
        return match
    }
    return null
  }

  function button(window, text) {
    return find(window.contentItem.parent, "text", text, item => typeof item.click === "function")
  }

  function waitForStack(window) {
    const stack = find(window.contentItem, null, null, item => typeof item.push === "function")
    verify(stack !== null)
    tryCompare(stack, "busy", false)
  }

  function click(window, text) {
    waitForStack(window)
    tryVerify(() => !!button(window, text), 2000, text)
    const item = button(window, text)
    verify(item.enabled, text)
    item.click()
  }

  function fill(window, placeholder, value) {
    waitForStack(window)
    const item = find(window.contentItem.parent, "placeholderText", placeholder)
    verify(item !== null, placeholder)
    item.text = value
  }

  function shot(window, config, state) {
    waitForStack(window)
    wait(160)
    const image = grabImage(window.contentItem.parent)
    compare(image.width, config.width)
    compare(image.height, config.height)
    image.save(config.tag + "-" + state + ".png")
  }

  function test_screens_data() {
    return [
      {tag: "360x740-light", width: 360, height: 740, scheme: Qt.Light},
      {tag: "360x740-dark", width: 360, height: 740, scheme: Qt.Dark},
      {tag: "960x680-light", width: 960, height: 680, scheme: Qt.Light},
      {tag: "960x680-dark", width: 960, height: 680, scheme: Qt.Dark}
    ]
  }

  function test_screens(config) {
    failOnWarning(/.*/)
    Theme.dark = config.scheme === Qt.Dark
    const window = createTemporaryObject(app, null, {width: config.width, height: config.height})
    verify(window !== null)
    const sync = window.syncView

    sync.available = false
    verify(!button(window, "Add this device to my account"))
    sync.available = true
    shot(window, config, "unlock-entry")
    click(window, "Add this device to my account")
    shot(window, config, "join-authenticator")
    click(window, "Use a recovery code")
    shot(window, config, "join-recovery")
    fill(window, "Pairing code", "sample-pairing")
    fill(window, "Recovery code", "sample-recovery")
    click(window, "Add device")
    shot(window, config, "join-registering")
    sync.pendingJoin = true
    sync.changed()
    shot(window, config, "join-downloading")
    sync.busy = false
    sync.error = "Could not reach the sync server. Check your network connection."
    shot(window, config, "join-retry")
    click(window, "Try again")
    shot(window, config, "join-unlock")
    fill(window, "Master password", "test-password")
    click(window, "Unlock")
    shot(window, config, "setup-after-join")
    click(window, "Set up authenticator")
    shot(window, config, "setup-key")

    window.session.unlocked = false
    tryCompare(sync, "mfaSecret", "")
    fill(window, "Master password", "test-password")
    click(window, "Unlock")
    shot(window, config, "setup-resume")
    compare(sync.setups, 1)
    fill(window, "6-digit authenticator code", "123456")
    click(window, "Confirm")
    verify(sync.recoveryCode !== "")
    shot(window, config, "recovery-code")
    click(window, "I saved it")
    shot(window, config, "configured")
    click(window, "Add a device")
    shot(window, config, "pairing-code")
    click(window, "Remove")
    shot(window, config, "remove-confirmation")
    const surface = window.contentItem.parent
    const dialogWidth = Math.min(window.width - 32, 420)
    mouseClick(surface, (window.width + dialogWidth) / 2 - 56, window.height / 2 + 40)
    tryCompare(sync, "lastRemoval", "0123456789abcdef")
    const viewport = find(window.contentItem, null, null, item => typeof item.flick === "function")
    verify(viewport !== null)
    viewport.contentY = Math.max(0, viewport.contentHeight - viewport.height)
    shot(window, config, "account-actions")
    click(window, "Turn off sync on this device")
    shot(window, config, "turn-off-confirmation")
    mouseClick(surface, 4, 60)
    click(window, "Delete sync account")
    shot(window, config, "delete-confirmation")
    mouseClick(surface, 4, 60)
    click(window, "Replace authenticator")
    shot(window, config, "replace-authenticator")
    click(window, "Use a recovery code")
    shot(window, config, "replace-recovery")
    fill(window, "Recovery code", "sample-recovery")
    click(window, "Get a new key")
    shot(window, config, "replace-key")
    click(window, "Make a new key")
    shot(window, config, "replace-restart")
    click(window, "Back")
    tryCompare(sync, "mfaSecret", "")
    shot(window, config, "vault-entry")
    sync.available = false
    verify(!button(window, "Sync"))
    sync.available = true
    sync.configured = false
    sync.mfaPending = false
    sync.mfaReplacing = false
    sync.synced = false
    click(window, "Sync")
    shot(window, config, "invite")
    fill(window, "Invite code", "sample-invite")
    click(window, "Create sync account")
    verify(button(window, "Set up authenticator"))
    shot(window, config, "setup-after-create")
  }
}

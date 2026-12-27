import QtQuick
import QtQuick.Controls
import "../../../qml"

// The row "Send images" of Settings opens SendSheet; when AppFeatures.sending is false the row
// is removed
Item {
    id: frame
    width: 412
    height: 915

    function problems() {
        const out = []
        const has = settingsDialog.sections.some(section => section.id === "send")
        if (has !== AppFeatures.sending)
            out.push("Settings " + (has ? "shows" : "misses") + " Send images")
        if (has) {
            actionsMenu.activateEntry("send")
            // Dialog reparents into the overlay; ActionsMenu keeps activeSendSheet for tests.
            const sheet = actionsMenu.activeSendSheet
            if (!sheet || sheet.objectName !== "sendSheet")
                out.push("Send images did not open SendSheet")
            else
                sheet.close()
        }
        return out
    }

    ActionsMenu {
        id: actionsMenu
    }

    SettingsPage {
        id: settingsDialog
    }

    Component.onCompleted: settingsDialog.open()
}

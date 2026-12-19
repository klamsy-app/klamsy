import QtQuick
import QtQuick.Controls
import "../../../qml"

// Send images must be a plain MenuItem that opens SendSheet; when AppFeatures.cloudSync is false
// the entry is removed (same gate as ActionsMenu Component.onCompleted).
Item {
    id: frame
    width: 412
    height: 915

    function menuEntryTexts(menu) {
        const texts = []
        for (let i = 0; i < menu.count; ++i) {
            const it = menu.itemAt(i)
            if (!it)
                continue
            if (it.text)
                texts.push(it.text)
        }
        return texts
    }

    function findSendEntry(menu) {
        for (let i = 0; i < menu.count; ++i) {
            const it = menu.itemAt(i)
            if (!it)
                continue
            if (it.objectName === "sendImagesItem" || it.text === qsTr("Send images"))
                return it
            // Reject a leftover submenu titled "Send images"
            if (it.subMenu && it.text === qsTr("Send images"))
                return it
        }
        return null
    }

    function problems() {
        const out = []
        const wantSend = AppFeatures.cloudSync === true
        const entry = findSendEntry(actionsMenu)
        const texts = menuEntryTexts(actionsMenu)

        if (wantSend) {
            if (!entry) {
                out.push("menu missing 'Send images' (entries: " + texts.join(", ") + ")")
            } else if (entry.subMenu && entry.objectName !== "sendImagesItem") {
                out.push("'Send images' is still a submenu, not a MenuItem")
            } else if (typeof entry.count === "number" && entry.count > 0
                       && typeof entry.itemAt === "function"
                       && entry.objectName !== "sendImagesItem") {
                out.push("'Send images' still has submenu items (count=" + entry.count + ")")
            } else {
                actionsMenu.openSendSheet()
                // Dialog reparents into the overlay; ActionsMenu keeps activeSendSheet for tests.
                const sheet = actionsMenu.activeSendSheet
                if (!sheet || sheet.objectName !== "sendSheet")
                    out.push("Send images MenuItem did not open SendSheet")
                else
                    sheet.close()
            }
        } else if (entry) {
            out.push("menu still shows 'Send images' when AppFeatures.cloudSync is false")
        }

        return out
    }

    ActionsMenu {
        id: actionsMenu
    }

    Component.onCompleted: actionsMenu.open()
}

import QtQuick
import QtQuick.Controls
import "../../../qml"
import "Checks.js" as Checks

// Guards AppFeatures: restricted UI must follow the feature table. Menu entries use
// itemAt + it.text / it.subMenu — QQC2 Menu.visible is the popup open state.
Item {
    id: frame
    width: 412
    height: 915

    function namedItems(name) {
        const found = []
        function search(root) {
            if (!root)
                return
            const items = Checks.allItems(root, [])
            for (let i = 0; i < items.length; ++i) {
                if (items[i].objectName === name)
                    found.push(items[i])
            }
        }
        search(settingsDialog)
        search(settingsDialog.contentItem)
        search(settingsDialog.footer)
        search(settingsDialog.header)
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            search(Overlay.overlay)
        return found
    }

    function expectVisible(name, want, out) {
        const found = namedItems(name)
        if (found.length === 0) {
            out.push(name + ": not in the tree")
            return
        }
        let any = false
        for (let i = 0; i < found.length; ++i) {
            if (Checks.visibleInChain(found[i]))
                any = true
        }
        if (want && !any)
            out.push(name + ": should be visible when feature requires it")
        if (!want && any)
            out.push(name + ": should be hidden when feature is off")
    }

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

    function findSubMenu(menu, title) {
        for (let i = 0; i < menu.count; ++i) {
            const it = menu.itemAt(i)
            if (it && it.text === title && it.subMenu)
                return it.subMenu
        }
        return null
    }

    function expectMenuHas(menu, title, want, out) {
        const texts = menuEntryTexts(menu)
        const has = texts.indexOf(title) >= 0
        if (want && !has)
            out.push("menu missing '" + title + "' (entries: " + texts.join(", ") + ")")
        if (!want && has)
            out.push("menu still shows '" + title + "' (entries: " + texts.join(", ") + ")")
    }

    function problems() {
        const out = []

        expectMenuHas(actionsMenu, qsTr("Send images"), AppFeatures.sending, out)

        let sendEntry = null
        for (let i = 0; i < actionsMenu.count; ++i) {
            const it = actionsMenu.itemAt(i)
            if (it && (it.objectName === "sendImagesItem" || it.text === qsTr("Send images"))) {
                sendEntry = it
                break
            }
        }
        if (sendEntry && sendEntry.subMenu && sendEntry.objectName !== "sendImagesItem")
            out.push("'Send images' must be a MenuItem, not a submenu")

        if (actionsMenu.opened) {
            for (let i = 0; i < actionsMenu.count; ++i) {
                const it = actionsMenu.itemAt(i)
                if (it && it.subMenu && it.subMenu.opened)
                    out.push("submenu '" + (it.text || "") + "' opened with the actions menu")
            }
        } else {
            out.push("actionsMenu should be open for the entry check")
        }

        // Service and sync actions are listed in Settings → Diagnostics, not in the menu
        const actions = actionsMenu.diagnosticsActions().map(action => action.kind)
        const expectAction = (kind, want) => {
            if (actions.indexOf(kind) >= 0 !== want)
                out.push("Diagnostics actions " + (want ? "miss " : "still have ") + kind
                         + " (" + actions.join(", ") + ")")
        }
        expectAction("clearCache", AppFeatures.serviceMenu)
        expectAction("backup", AppFeatures.serviceMenu)
        expectAction("sendBackup", AppFeatures.backupUpload)
        expectAction("syncData", AppFeatures.classListSync)
        expectAction("syncSettings", AppFeatures.settingsSync)
        expectAction("sendLog", AppFeatures.logUpload)
        expectMenuHas(actionsMenu, qsTr("Service"), false, out)
        expectMenuHas(actionsMenu, qsTr("Sync with server"), false, out)

        expectMenuHas(actionsMenu, qsTr("Export annotations (YOLO + COCO)"),
                      AppFeatures.serviceMenu || AppFeatures.localExport, out)

        // No two separators in a row. MenuSeparator has empty text and no subMenu;
        // entries and submenus have text.
        let prevSep = false
        for (let i = 0; i < actionsMenu.count; ++i) {
            const it = actionsMenu.itemAt(i)
            if (!it)
                continue
            const sep = !it.text && !it.subMenu
            if (sep && prevSep)
                out.push("adjacent menu separators at index " + (i - 1) + "/" + i)
            prevSep = sep
        }

        // A model's page: Edit/Delete follow packEditing, for a pack the user installed
        settingsDialog.openModel(packManager.packs.find(pack => !pack.bundled).id)
        expectVisible("packEditButton", AppFeatures.packEditing, out)
        expectVisible("packDeleteButton", AppFeatures.packEditing, out)

        settingsDialog.currentSection = "models"
        expectVisible("addZipPackButton", AppFeatures.packAdding, out)
        expectVisible("addCloudPackButton", AppFeatures.cloudPackAdding, out)

        // Enable Logging is on the Diagnostics screen
        settingsDialog.currentSection = "diagnostics"
        expectVisible("enableLoggingCheck", AppFeatures.logging, out)
        return out
    }

    SettingsPage {
        id: settingsDialog
        currentSection: "models"
    }

    ActionsMenu {
        id: actionsMenu
    }

    Component.onCompleted: {
        settingsDialog.open()
        actionsMenu.open()
    }
}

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

    function findSubMenu(menu, title) {
        for (let i = 0; i < menu.count; ++i) {
            const it = menu.itemAt(i)
            if (it && it.text === title && it.subMenu)
                return it.subMenu
        }
        return null
    }

    function problems() {
        const out = []

        const rows = settingsDialog.sections.map(section => section.id)
        if (rows.indexOf("send") >= 0 !== AppFeatures.sending)
            out.push("Settings " + (AppFeatures.sending ? "misses" : "shows") + " Send images")
        if (rows.indexOf("export") >= 0 !== (AppFeatures.serviceMenu || AppFeatures.localExport))
            out.push("Settings shows Export wrongly (" + rows.join(", ") + ")")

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
    }
}

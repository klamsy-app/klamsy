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

        expectMenuHas(actionsMenu, qsTr("Service"), AppFeatures.serviceMenu, out)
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

        const syncTitle = qsTr("Sync with server")
        if (AppFeatures.classListSync) {
            // Sync opens in-place (Back row), not as a cascading submenu.
            if (findSubMenu(actionsMenu, syncTitle))
                out.push("Sync with server must not cascade as a nested Menu")
            actionsMenu.showPanel("sync")
            if (actionsMenu.panel !== "sync")
                out.push("showPanel(sync) did not switch panel")
            // Wait for reopen; panel model is rebuilt synchronously.
            expectMenuHas(actionsMenu, syncTitle, true, out) // Back row title
            expectMenuHas(actionsMenu, qsTr("Send backup"), AppFeatures.backupUpload, out)
            expectMenuHas(actionsMenu, qsTr("Sync Settings"), AppFeatures.settingsSync, out)
            expectMenuHas(actionsMenu, qsTr("Send Log"), AppFeatures.logUpload, out)
            actionsMenu.showPanel("root")
        } else {
            expectMenuHas(actionsMenu, syncTitle, false, out)
        }

        // Local export: Service panel in full, or its own top-level item when Service is off
        const exportTitle = qsTr("Export annotations (YOLO + COCO)")
        if (AppFeatures.localExport) {
            if (AppFeatures.serviceMenu) {
                if (findSubMenu(actionsMenu, qsTr("Service")))
                    out.push("Service must not cascade as a nested Menu")
                actionsMenu.showPanel("service")
                expectMenuHas(actionsMenu, qsTr("Service"), true, out) // Back row title
                expectMenuHas(actionsMenu, exportTitle, true, out)
                actionsMenu.showPanel("root")
            } else {
                expectMenuHas(actionsMenu, exportTitle, true, out)
            }
        }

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

        // Models screen: Edit/Delete follow packEditing (user-installed rows in the mock)
        settingsDialog.currentSection = "models"
        expectVisible("packEditButton", AppFeatures.packEditing, out)
        expectVisible("packDeleteButton", AppFeatures.packEditing, out)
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

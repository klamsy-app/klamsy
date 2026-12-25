import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Controls as Controls
import QtQuick.Controls.impl
import QtQuick.Dialogs
import Qt.labs.qmlmodels
import "../components/RotatedAnchor.js" as RotatedAnchor

// Actions menu built from AppFeatures via Instantiator. Opens as a dropdown anchored
// to the ⋮ that invoked it. Service / Sync replace the same popup with a Back row
// (no cascading submenu). When the phone is turned (deviceOrientation.rotation
// 90/180/270), a rotated overlay is used instead so the menu reads upright.
// Root is Controls.Menu so a sibling that imports Qt.labs.platform cannot shadow Menu.
Controls.Menu {
    id: actionsMenu
    objectName: "actionsMenu"
    // The open Menu holds key focus, so Android Back reaches it before Main.onClosing.
    closePolicy: Controls.Popup.CloseOnPressOutside | Controls.Popup.CloseOnEscape
    topMargin: systemBarsInsets.top
    bottomMargin: systemBarsInsets.bottom
    leftMargin: systemBarsInsets.left
    rightMargin: systemBarsInsets.right
    width: preferredMenuWidth
    // No exit animation: popup() is ignored while one runs, even after visible = false, and
    // panels and reopening call popup() straight after close(). close() emits closed at once.
    exit: null

    readonly property string exportTitle: qsTr("Export annotations (YOLO + COCO)")
    function popupHost() {
        // Prefer a sized Overlay; an empty Overlay (some QQuickView / early Popup hosts)
        // makes popup() open with zero width and appear closed.
        if (typeof Overlay !== "undefined" && Overlay.overlay
                && Overlay.overlay.width > 0 && Overlay.overlay.height > 0)
            return Overlay.overlay
        // Visual golden host publishes ApplicationWindow.Overlay when Loader children
        // cannot see Overlay.overlay.
        if (typeof visualOverlay !== "undefined" && visualOverlay
                && visualOverlay.width > 0 && visualOverlay.height > 0)
            return visualOverlay
        return parent
    }

    readonly property int preferredMenuWidth: {
        const host = popupHost()
        const winW = host ? host.width : 280
        return Math.min(280, Math.max(0, winW - 2 * Theme.space2))
    }

    // root | service | sync
    property string panel: "root"
    property var anchorButton: null
    property real lastPopupX: 0
    property real lastPopupY: 0
    property bool restoringPopup: false

    // Rotated overlay session (portrait-locked window, phone turned).
    property bool overlayOpen: false
    property int openRotation: 0
    property int settingsOpenCount: 0
    // When false, openSettings only counts (ui-layout scenes stub Settings).
    property bool openSettingsUi: true
    // Visual / offscreen hosts: upright Qt Menu can open with height 0 under the
    // software backend, so force the rotated overlay even at rotation 0. Device builds
    // leave this false and keep the normal upright Menu at rotation 0.
    property bool preferRotatedOverlay: false
    readonly property int rotatedRowHeight: Theme.tapTarget
    readonly property int rotatedSepHeight: Theme.space2
    readonly property int rotatedPad: Theme.space2

    readonly property int liveDeviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return RotatedAnchor.liveRotation(deviceOrientation)
    }

    readonly property bool menuOpen: opened || overlayOpen

    signal classesRequested()
    signal projectsRequested()
    signal photoHeaderPackTapped(var anchor)
    // Service → Clear Cache: the host asks before anything is removed.
    signal clearCacheRequested(var anchor)

    // Which screen opened the menu: photo keeps Clear; camera drops it.
    // "photo" | "camera" — set by the opener before forceOpenFrom.
    property string context: "photo"
    // When the photo/camera chrome pack line is hidden (phone turned), show it here.
    property bool showPhotoHeader: false
    property string photoHeaderTitle: ""
    property string photoHeaderSubtitle: ""
    onContextChanged: rebuildModel()
    onShowPhotoHeaderChanged: rebuildModel()
    onPhotoHeaderTitleChanged: {
        if (menuOpen && showPhotoHeader)
            rebuildModel()
    }
    onPhotoHeaderSubtitleChanged: {
        if (menuOpen && showPhotoHeader)
            rebuildModel()
    }

    onLiveDeviceRotationChanged: {
        if (!menuOpen)
            return
        if (liveDeviceRotation === openRotation)
            return
        openRotation = liveDeviceRotation
        if (openRotation === 0) {
            // Drop the rotated overlay; reopen as the upright Menu from the same ⋮.
            const btn = anchorButton
            overlayOpen = false
            if (btn)
                Qt.callLater(function() { openFrom(btn) })
            else
                dismiss()
            return
        }
        if (overlayOpen) {
            layoutRotatedOverlay(anchorButton)
            Qt.callLater(function() {
                if (overlayOpen)
                    layoutRotatedOverlay(anchorButton)
            })
            return
        }
        // Upright Menu while the phone turns: switch to the rotated overlay.
        openRotated(anchorButton)
    }

    // Close the upright Menu while the same session goes on: onClosed keeps panel and anchor.
    function closeForReopen() {
        restoringPopup = true
        if (opened)
            close()
        if (visible)
            visible = false
        restoringPopup = false
    }

    function buildEntries() {
        if (panel === "service")
            return buildServiceEntries()
        if (panel === "sync")
            return buildSyncEntries()
        return buildRootEntries()
    }

    function buildRootEntries() {
        const raw = []
        if (showPhotoHeader) {
            // Photo: title + pack. Camera: pack row only (no redundant "Camera" title).
            if (context === "photo")
                raw.push({ kind: "photoTitle" })
            raw.push({ kind: "photoPack" })
            raw.push({ kind: "sep" })
        }
        if (AppFeatures.sending)
            raw.push({ kind: "send" })
        raw.push({ kind: "projects" })
        raw.push({ kind: "classes" })
        raw.push({ kind: "settings" })
        raw.push({ kind: "sep" })
        if (context !== "camera")
            raw.push({ kind: "clear" })
        if (AppFeatures.serviceMenu)
            raw.push({ kind: "service" })
        else if (AppFeatures.localExport)
            raw.push({ kind: "export" })
        if (buildSyncEntries().length > 1) // more than the back row
            raw.push({ kind: "sync" })
        raw.push({ kind: "sep" })
        raw.push({ kind: "about" })
        return collapseSeparators(raw)
    }

    function buildServiceEntries() {
        return [
            { kind: "back" },
            { kind: "clearCache" },
            { kind: "checkInternet" },
            { kind: "backup" },
            { kind: "export" }
        ]
    }

    function buildSyncEntries() {
        const raw = [{ kind: "back" }]
        if (AppFeatures.backupUpload)
            raw.push({ kind: "sendBackup" })
        if (AppFeatures.classListSync)
            raw.push({ kind: "syncData" })
        if (AppFeatures.settingsSync)
            raw.push({ kind: "syncSettings" })
        if (AppFeatures.logUpload)
            raw.push({ kind: "sendLog" })
        return raw
    }

    readonly property string backRowTitle: panel === "sync" ? qsTr("Sync with server")
                                           : qsTr("Service")

    function collapseSeparators(raw) {
        const out = []
        for (let i = 0; i < raw.length; ++i) {
            const e = raw[i]
            if (e.kind === "sep") {
                if (out.length === 0 || out[out.length - 1].kind === "sep")
                    continue
            }
            out.push(e)
        }
        while (out.length > 0 && out[out.length - 1].kind === "sep")
            out.pop()
        return out
    }

    function rebuildModel() {
        entryModel.clear()
        const list = buildEntries()
        for (let i = 0; i < list.length; ++i)
            entryModel.append(list[i])
    }

    function showPanel(name) {
        enterPanel(name || "root")
    }

    function showRoot() {
        enterPanel("root")
    }

    function rotatedContentHeight() {
        let h = rotatedPad * 2
        for (let i = 0; i < entryModel.count; ++i) {
            const kind = entryModel.get(i).kind
            h += (kind === "sep") ? rotatedSepHeight : rotatedRowHeight
        }
        return h
    }

    function holderReadingSize(host, rot) {
        return RotatedAnchor.readingSize(host.width, host.height, rot, 280,
                                         (typeof systemBarsInsets !== "undefined")
                                         ? systemBarsInsets : null, Theme.space2)
    }

    function safeBounds(host) {
        return RotatedAnchor.safeBounds(host.width, host.height,
                                        (typeof systemBarsInsets !== "undefined")
                                        ? systemBarsInsets : null, Theme.space2)
    }

    // Outer corner of the ⋮ visual rect (farthest from the window centre).
    function buttonOuterCorner(button, host) {
        return RotatedAnchor.outerCorner(button, host)
    }

    function layoutRotatedOverlay(button) {
        const host = rotatedChrome
        if (!host)
            return
        const rot = openRotation
        const reading = holderReadingSize(host, rot)
        const contentW = reading.width
        let contentH = Math.min(rotatedContentHeight(), reading.maxHeight)
        if (contentH < rotatedRowHeight + rotatedPad * 2)
            contentH = Math.min(reading.maxHeight, rotatedRowHeight + rotatedPad * 2)

        const insets = (typeof systemBarsInsets !== "undefined") ? systemBarsInsets : null
        const safe = safeBounds(host)
        let outer
        if (button)
            outer = buttonOuterCorner(button, host)
        else
            outer = { x: safe.right, y: safe.top }

        const placed = RotatedAnchor.layout(host.width, host.height, rot, contentW, contentH,
                                            insets, Theme.space2, "corner", outer)
        rotatedChrome.chromeBox.x = placed.box.x
        rotatedChrome.chromeBox.y = placed.box.y
        rotatedChrome.chromeBox.width = placed.box.width
        rotatedChrome.chromeBox.height = placed.box.height
        rotatedChrome.chromePanel.width = placed.panel.width
        rotatedChrome.chromePanel.height = placed.panel.height
        rotatedChrome.chromePanel.rotation = placed.rotation
        lastPopupX = placed.box.x
        lastPopupY = placed.box.y
    }

    // Visual AABB of the rotated menu in overlay/host coordinates.
    function rotatedVisualRect() {
        if (!rotatedChrome)
            return Qt.rect(0, 0, 0, 0)
        const box = rotatedChrome.chromeBox
        return Qt.rect(box.x, box.y, box.width, box.height)
    }

    function findRotatedRow(objectName) {
        if (!rotatedChrome)
            return null
        const list = rotatedChrome.chromeList
        for (let i = 0; i < list.count; ++i) {
            const row = list.itemAtIndex(i)
            if (row && row.objectName === objectName)
                return row
        }
        return null
    }

    // Replace the open menu with another panel at the same place (Back / Service / Sync).
    function enterPanel(name) {
        if (overlayOpen) {
            panel = name || "root"
            rebuildModel()
            Qt.callLater(function() {
                layoutRotatedOverlay(anchorButton)
            })
            return
        }
        restoringPopup = true
        if (opened)
            close()
        if (visible)
            visible = false
        panel = name || "root"
        rebuildModel()
        const host = popupHost()
        Qt.callLater(function() {
            width = preferredMenuWidth
            let px = lastPopupX
            let py = lastPopupY
            if (host) {
                const topMin = (typeof systemBarsInsets !== "undefined") ? systemBarsInsets.top : 0
                px = Math.max(Theme.space2, Math.min(px, host.width - width - Theme.space2))
                py = Math.max(topMin, Math.min(py, host.height - implicitHeight - Theme.space2))
                lastPopupX = px
                lastPopupY = py
                popup(host, px, py)
            } else {
                popup()
            }
            restoringPopup = false
        })
    }

    // Close the upright Menu and/or the rotated overlay.
    function dismiss() {
        const wasOverlay = overlayOpen
        restoringPopup = false
        overlayOpen = false
        if (opened)
            close()
        // Also ends a menu that is still in its enter transition.
        if (visible)
            visible = false
        if (wasOverlay || panel !== "root")
            panel = "root"
        anchorButton = null
    }

    function openRotated(button) {
        closeForReopen()
        overlayOpen = false
        openRotation = liveDeviceRotation
        Qt.callLater(function() {
            layoutRotatedOverlay(button)
            overlayOpen = true
        })
    }

    function popupUpright(button) {
        const host = popupHost()
        if (!button || !host) {
            open()
            return
        }
        width = preferredMenuWidth
        const br = button.mapToItem(host, button.width, 0)
        let px = br.x - width
        let py = br.y
        const topMin = (typeof systemBarsInsets !== "undefined") ? systemBarsInsets.top : 0
        px = Math.max(Theme.space2, Math.min(px, host.width - width - Theme.space2))
        py = Math.max(topMin, Math.min(py, host.height - Theme.space2))
        lastPopupX = px
        lastPopupY = py
        popup(host, px, py)
    }

    // Reset every open-related flag and show the menu. No early return that can leave
    // it closed after a tap (rotation mid-close, Settings dismiss, exit transition).
    function forceOpenFrom(button) {
        console.log("Menu: tap opened=" + opened
                    + " visible=" + visible
                    + " overlayOpen=" + overlayOpen
                    + " restoring=" + restoringPopup
                    + " panel=" + panel
                    + " anchor=" + (button ? true : false))
        restoringPopup = false
        overlayOpen = false
        if (opened)
            close()
        if (visible)
            visible = false
        panel = "root"
        anchorButton = button
        rebuildModel()
        openRotation = liveDeviceRotation
        if (openRotation !== 0 || preferRotatedOverlay) {
            openRotated(button)
            Qt.callLater(function() {
                console.log("Menu: shown=" + (actionsMenu.overlayOpen || actionsMenu.opened
                                              || actionsMenu.visible))
            })
            return
        }
        // Always attempt upright open after the close settles — do not bail if a
        // stale opened/visible/overlayOpen flag is still true mid-transition.
        Qt.callLater(function() {
            if (actionsMenu.opened)
                actionsMenu.close()
            actionsMenu.visible = false
            actionsMenu.overlayOpen = false
            actionsMenu.restoringPopup = false
            popupUpright(button)
            Qt.callLater(function() {
                console.log("Menu: shown=" + (actionsMenu.opened || actionsMenu.visible
                                              || actionsMenu.overlayOpen))
            })
        })
    }

    // Top-right of the menu at the button's top-right (menu covers the ⋮).
    function openFrom(button) {
        forceOpenFrom(button)
    }

    // Android back / Escape: submenu → root; root → close. Returns true if handled.
    function handleBack() {
        if (!menuOpen)
            return false
        if (panel !== "root") {
            showRoot()
            return true
        }
        dismiss()
        return true
    }

    function activateEntry(kind) {
        switch (kind) {
        case "photoPack": {
            let anchor = null
            if (overlayOpen) {
                anchor = findRotatedRow("actionsMenuPhotoPack")
            } else {
                for (let i = 0; i < count; ++i) {
                    const it = itemAt(i)
                    if (it && it.objectName === "actionsMenuPhotoPack") {
                        anchor = it
                        break
                    }
                }
            }
            photoHeaderPackTapped(anchor)
            dismiss()
            break
        }
        case "back":
            enterPanel("root")
            break
        case "clear":
            dismiss()
            confirmClearAnnotations()
            break
        case "export":
            dismiss()
            exportDialog.open()
            break
        case "send":
            dismiss()
            openSendSheet()
            break
        case "projects":
            dismiss()
            projectsRequested()
            break
        case "classes":
            dismiss()
            classesRequested()
            break
        case "settings":
            dismiss()
            openSettings()
            break
        case "service":
            enterPanel("service")
            break
        case "sync":
            enterPanel("sync")
            break
        case "clearCache":
            dismiss()
            clearCacheRequested(anchorButton)
            break
        case "checkInternet":
            dismiss()
            internetChecker.checkConnection()
            break
        case "backup":
            dismiss()
            dataController.backupDatabase()
            break
        case "sendBackup":
            dismiss()
            withAccount(function() {
                dataController.sendDatabaseBackup()
            })
            break
        case "syncData":
            dismiss()
            dataController.fetchObjectsInfo()
            break
        case "syncSettings":
            dismiss()
            withAccount(function() {
                dataController.fetchUserSettings(SettingsManager.userName, true)
            })
            break
        case "sendLog":
            dismiss()
            withAccount(function() {
                dataController.uploadLog(SettingsManager.userName)
            })
            break
        case "about":
            dismiss()
            if (typeof openAboutSheet === "function")
                openAboutSheet()
            break
        }
    }

    function projectsTitle() {
        const dc = (typeof dataController !== "undefined") ? dataController : null
        const name = dc && dc.currentProjectName ? dc.currentProjectName : ""
        return name !== "" ? qsTr("Project: %1").arg(name) : qsTr("Projects")
    }

    // Counts what the Classes entry opens: the classes of the open photo's pack, else of the
    // one in use, those a person added included
    function classesTitle() {
        const pm = (typeof packManager !== "undefined") ? packManager : null
        const dc = (typeof dataController !== "undefined") ? dataController : null
        const window = (typeof mainWindow !== "undefined") ? mainWindow : null
        const edits = window ? window.classesEdits : 0 // asked again after classes are edited
        const packId = (window && window.photoPackId) || (pm && pm.activeId) || ""
        // A project of one's own has classes with or without a pack
        const inProject = !!dc && dc.currentProject > 0
        let n = 0
        if ((packId || inProject) && dc && typeof dc.classNamesOfPack === "function")
            n = Object.keys(dc.classNamesOfPack(packId)).length
        else if (packId && pm)
            n = pm.classList(packId).length
        return n > 0 ? qsTr("Classes (%1)").arg(n) : qsTr("Classes")
    }

    function entryTitle(kind) {
        switch (kind) {
        case "photoTitle":
            return photoHeaderTitle
        case "photoPack":
            return photoHeaderSubtitle
        case "back":
            return backRowTitle
        case "clear":
            return qsTr("Clear current annotations")
        case "export":
            return exportTitle
        case "send":
            return qsTr("Send images")
        case "projects":
            return projectsTitle()
        case "classes":
            return classesTitle()
        case "settings":
            return qsTr("Settings")
        case "service":
            return qsTr("Service")
        case "sync":
            return qsTr("Sync with server")
        case "clearCache":
            return qsTr("Clear Cache")
        case "checkInternet":
            return qsTr("Check internet")
        case "backup":
            return qsTr("Backup")
        case "sendBackup":
            return qsTr("Send backup")
        case "syncData":
            return qsTr("Sync Data")
        case "syncSettings":
            return qsTr("Sync Settings")
        case "sendLog":
            return qsTr("Send Log")
        case "about": {
            const name = (typeof brandAppName !== "undefined" && brandAppName)
                         ? brandAppName : "Klamsy"
            return qsTr("About %1").arg(name)
        }
        }
        return ""
    }

    function entryIcon(kind) {
        switch (kind) {
        case "back":
            return "qrc:/icons/material/arrow_back.svg"
        case "about":
            return "qrc:/icons/material/info.svg"
        case "clear":
            return "qrc:/icons/material/ink_eraser.svg"
        case "export":
            return "qrc:/icons/material/file_export.svg"
        case "send":
            return "qrc:/icons/material/send.svg"
        case "projects":
            return "qrc:/icons/material/folder.svg"
        case "classes":
            return "qrc:/icons/material/label.svg"
        case "settings":
            return "qrc:/icons/material/settings.svg"
        case "service":
            return "qrc:/icons/material/build.svg"
        case "sync":
            return "qrc:/icons/material/sync.svg"
        case "clearCache":
            return "qrc:/icons/material/cleaning_services.svg"
        case "checkInternet":
            return "qrc:/icons/material/wifi.svg"
        case "backup":
            return "qrc:/icons/material/backup.svg"
        case "sendBackup":
            return "qrc:/icons/material/cloud_upload.svg"
        case "syncData":
            return "qrc:/icons/material/cloud_sync.svg"
        case "syncSettings":
            return "qrc:/icons/material/manage_accounts.svg"
        case "sendLog":
            return "qrc:/icons/material/description.svg"
        }
        return ""
    }

    function entryObjectName(kind) {
        switch (kind) {
        case "photoTitle":
            return "actionsMenuPhotoTitle"
        case "photoPack":
            return "actionsMenuPhotoPack"
        case "back":
            return "menuBackItem"
        case "clear":
            return "clearAnnotationsItem"
        case "export":
            return "exportAnnotationsItem"
        case "send":
            return "sendImagesItem"
        case "projects":
            return "projectsItem"
        case "classes":
            return "classesItem"
        case "settings":
            return "actionsMenuSettingsRow"
        case "service":
            return "serviceMenu"
        case "sync":
            return "syncMenu"
        case "clearCache":
            return "clearCacheItem"
        case "checkInternet":
            return "checkInternetItem"
        case "backup":
            return "backupItem"
        case "sendBackup":
            return "sendBackupItem"
        case "syncData":
            return "syncDataItem"
        case "syncSettings":
            return "syncSettingsItem"
        case "sendLog":
            return "sendLogItem"
        case "about":
            return "aboutItem"
        }
        return ""
    }

    function entryEnabled(kind) {
        if (kind === "photoTitle")
            return false
        if (kind === "classes") {
            const pm = (typeof packManager !== "undefined") ? packManager : null
            const dc = (typeof dataController !== "undefined") ? dataController : null
            return !!(pm && pm.activeId) || !!(dc && dc.currentProject > 0)
        }
        return true
    }

    onAboutToShow: {
        if (!restoringPopup && panel !== "root" && !anchorButton)
            panel = "root"
        openRotation = liveDeviceRotation
        // open() at a non-zero rotation (no openFrom): switch to the rotated overlay.
        if (openRotation !== 0 && !overlayOpen && !restoringPopup) {
            const btn = anchorButton
            Qt.callLater(function() {
                closeForReopen()
                layoutRotatedOverlay(btn)
                overlayOpen = true
            })
        }
    }

    onClosed: {
        if (restoringPopup)
            return
        if (overlayOpen)
            return
        panel = "root"
        anchorButton = null
        // Never leave the Menu visible but not opened.
        if (visible)
            visible = false
    }

    ListModel { id: entryModel }

    // Rotated menu: modal dim + panel rotated by -deviceOrientation.rotation.
    // Created at runtime with the popup host as its QObject parent. An Item owned by this
    // Menu would make QQuickOverlay treat the closed Menu as a stacked popup and swallow
    // presses inside the rectangle where the menu was last shown.
    property Item rotatedChrome: null
    property Component rotatedChromeComponent: Component {
        Item {
            id: rotatedChrome
            property alias chromeBox: visualBox
            property alias chromePanel: rotatedPanel
            property alias chromeList: rotatedList
            parent: actionsMenu.popupHost()
            anchors.fill: parent
            visible: actionsMenu.overlayOpen
            z: 10000

            MouseArea {
                anchors.fill: parent
                onClicked: actionsMenu.dismiss()
            }

            Rectangle {
                anchors.fill: parent
                color: Theme.photoScrim
                opacity: 0.35
            }

            Item {
                id: visualBox
                objectName: "actionsMenuRotatedBox"

                Item {
                    id: rotatedPanel
                    objectName: "actionsMenuRotatedPanel"
                    anchors.centerIn: parent
                    transformOrigin: Item.Center

                    // Hit-test follows the rotated panel (not the AABB), so taps beside
                    // the menu on the photo reach the scrim and close it.
                    MouseArea {
                        anchors.fill: parent
                        onClicked: { }
                    }

                    Rectangle {
                        anchors.fill: parent
                        radius: Theme.radiusSmall
                        color: Theme.surface
                        border.color: Theme.outline
                        border.width: 1
                    }

                    ListView {
                        id: rotatedList
                        anchors.fill: parent
                        anchors.margins: actionsMenu.rotatedPad
                        clip: true
                        model: entryModel
                        boundsBehavior: Flickable.StopAtBounds
                        spacing: 0

                        delegate: Item {
                            id: rowRoot
                            property var menu: actionsMenu
                            property string kind: model.kind
                            width: ListView.view ? ListView.view.width : 0
                            height: kind === "sep" ? menu.rotatedSepHeight
                                                   : menu.rotatedRowHeight
                            objectName: menu.entryObjectName(kind)

                            Rectangle {
                                visible: rowRoot.kind === "sep"
                                anchors.left: parent.left
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                height: 1
                                color: Theme.outline
                                opacity: 0.5
                            }

                            Row {
                                visible: rowRoot.kind !== "sep"
                                anchors.fill: parent
                                anchors.leftMargin: Theme.space2
                                anchors.rightMargin: Theme.space2
                                spacing: Theme.space3
                                opacity: rowRoot.menu.entryEnabled(rowRoot.kind) ? 1 : 0.45

                                IconImage {
                                    anchors.verticalCenter: parent.verticalCenter
                                    visible: rowRoot.menu.entryIcon(rowRoot.kind) !== ""
                                    source: rowRoot.menu.entryIcon(rowRoot.kind)
                                    sourceSize.width: 28
                                    sourceSize.height: 28
                                    color: Theme.ink
                                    width: 28
                                    height: 28
                                }

                                Text {
                                    anchors.verticalCenter: parent.verticalCenter
                                    width: parent.width - (rowRoot.menu.entryIcon(rowRoot.kind) !== ""
                                                           ? (28 + Theme.space3) : 0)
                                    text: rowRoot.menu.entryTitle(rowRoot.kind)
                                    color: Theme.ink
                                    font.pixelSize: Theme.fontBody
                                    font.weight: rowRoot.kind === "photoTitle" ? Font.Bold : Font.Normal
                                    elide: Text.ElideRight
                                    wrapMode: rowRoot.kind === "photoTitle" || rowRoot.kind === "photoPack"
                                              ? Text.WordWrap : Text.NoWrap
                                    maximumLineCount: 2
                                }
                            }

                            function trigger() {
                                if (rowRoot.kind !== "sep"
                                        && rowRoot.menu.entryEnabled(rowRoot.kind))
                                    rowRoot.menu.activateEntry(rowRoot.kind)
                            }

                            MouseArea {
                                anchors.fill: parent
                                enabled: rowRoot.kind !== "sep"
                                         && rowRoot.menu.entryEnabled(rowRoot.kind)
                                onClicked: rowRoot.trigger()
                            }
                        }
                    }
                }
            }
        }
    }

    Component.onCompleted: {
        rotatedChrome = rotatedChromeComponent.createObject(popupHost())
        rebuildModel()
        dataController.annotationsExportFinished.connect(showResult)
        dataController.uploadLogFinished.connect(showResult)
        dataController.backupDatabaseSucceeded.connect(function(name) {
            showResult(true, qsTr("Backup saved as %1").arg(name))
        })
        dataController.backupDatabaseFailed.connect(function(text) {
            showResult(false, text)
        })
        console.log("actionsMenu completed")
    }

    Instantiator {
        model: entryModel
        asynchronous: false

        delegate: DelegateChooser {
            role: "kind"

            DelegateChoice {
                roleValue: "photoTitle"
                MenuItem {
                    objectName: "actionsMenuPhotoTitle"
                    text: actionsMenu.photoHeaderTitle
                    width: actionsMenu.width
                    enabled: false
                    font.weight: Font.Bold
                }
            }
            DelegateChoice {
                roleValue: "photoPack"
                MenuItem {
                    objectName: "actionsMenuPhotoPack"
                    text: actionsMenu.photoHeaderSubtitle
                    width: actionsMenu.width
                    onTriggered: actionsMenu.activateEntry("photoPack")
                }
            }
            DelegateChoice {
                roleValue: "back"
                MenuItem {
                    objectName: "menuBackItem"
                    text: actionsMenu.backRowTitle
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/arrow_back.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: actionsMenu.enterPanel("root")
                }
            }
            DelegateChoice {
                roleValue: "clear"
                MenuItem {
                    objectName: actionsMenu.entryObjectName("clear")
                    text: qsTr("Clear current annotations")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/ink_eraser.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        confirmClearAnnotations()
                    }
                }
            }
            DelegateChoice {
                roleValue: "sep"
                MenuSeparator { }
            }
            DelegateChoice {
                roleValue: "export"
                MenuItem {
                    objectName: "exportAnnotationsItem"
                    text: actionsMenu.exportTitle
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/file_export.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        exportDialog.open()
                    }
                }
            }
            DelegateChoice {
                roleValue: "send"
                MenuItem {
                    objectName: "sendImagesItem"
                    text: qsTr("Send images")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/send.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        openSendSheet()
                    }
                }
            }
            DelegateChoice {
                roleValue: "projects"
                MenuItem {
                    objectName: "projectsItem"
                    text: actionsMenu.projectsTitle()
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/folder.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        actionsMenu.projectsRequested()
                    }
                }
            }
            DelegateChoice {
                roleValue: "classes"
                MenuItem {
                    objectName: "classesItem"
                    enabled: actionsMenu.entryEnabled("classes")
                    text: actionsMenu.classesTitle()
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/label.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        actionsMenu.classesRequested()
                    }
                }
            }
            DelegateChoice {
                roleValue: "settings"
                MenuItem {
                    objectName: actionsMenu.entryObjectName("settings")
                    text: qsTr("Settings")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/settings.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        actionsMenu.openSettings()
                    }
                }
            }
            DelegateChoice {
                roleValue: "service"
                MenuItem {
                    objectName: "serviceMenu"
                    text: qsTr("Service")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/build.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: actionsMenu.showPanel("service")
                }
            }
            DelegateChoice {
                roleValue: "sync"
                MenuItem {
                    objectName: actionsMenu.entryObjectName("sync")
                    text: qsTr("Sync with server")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/sync.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: actionsMenu.showPanel("sync")
                }
            }
            DelegateChoice {
                roleValue: "clearCache"
                MenuItem {
                    objectName: actionsMenu.entryObjectName("clearCache")
                    text: qsTr("Clear Cache")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/cleaning_services.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        console.log("Clear Cache clicked")
                        actionsMenu.dismiss()
                        actionsMenu.clearCacheRequested(actionsMenu.anchorButton)
                    }
                }
            }
            DelegateChoice {
                roleValue: "checkInternet"
                MenuItem {
                    objectName: actionsMenu.entryObjectName("checkInternet")
                    text: qsTr("Check internet")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/wifi.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        internetChecker.checkConnection()
                    }
                }
            }
            DelegateChoice {
                roleValue: "backup"
                MenuItem {
                    objectName: actionsMenu.entryObjectName("backup")
                    text: qsTr("Backup")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/backup.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        dataController.backupDatabase()
                        console.log("Backup Database clicked")
                    }
                }
            }
            DelegateChoice {
                roleValue: "sendBackup"
                MenuItem {
                    objectName: actionsMenu.entryObjectName("sendBackup")
                    text: qsTr("Send backup")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/cloud_upload.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        withAccount(function() {
                            dataController.sendDatabaseBackup()
                            console.log("Send Database Backup clicked")
                        })
                    }
                }
            }
            DelegateChoice {
                roleValue: "syncData"
                MenuItem {
                    objectName: actionsMenu.entryObjectName("syncData")
                    text: qsTr("Sync Data")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/cloud_sync.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        dataController.fetchObjectsInfo()
                    }
                }
            }
            DelegateChoice {
                roleValue: "syncSettings"
                MenuItem {
                    objectName: actionsMenu.entryObjectName("syncSettings")
                    text: qsTr("Sync Settings")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/manage_accounts.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        withAccount(function() {
                            dataController.fetchUserSettings(SettingsManager.userName, true)
                        })
                    }
                }
            }
            DelegateChoice {
                roleValue: "sendLog"
                MenuItem {
                    objectName: "sendLogItem"
                    text: qsTr("Send Log")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/description.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        withAccount(function() {
                            dataController.uploadLog(SettingsManager.userName)
                        })
                    }
                }
            }
            DelegateChoice {
                roleValue: "about"
                MenuItem {
                    objectName: actionsMenu.entryObjectName("about")
                    text: actionsMenu.entryTitle("about")
                    width: actionsMenu.width
                    icon.source: actionsMenu.entryIcon("about")
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        if (typeof openAboutSheet === "function")
                            openAboutSheet()
                    }
                }
            }
        }

        onObjectAdded: function(index, object) {
            actionsMenu.insertItem(index, object)
        }
        onObjectRemoved: function(index, object) {
            actionsMenu.removeItem(object)
        }
    }

    function openSettings(section) {
        settingsOpenCount += 1
        if (!openSettingsUi)
            return
        const component = Qt.createComponent("../settings/SettingsPage.qml")
        if (component.status === Component.Ready) {
            const page = component.createObject(frame)
            if (section !== undefined)
                page.currentSection = section
            page.open()
        }
        else
            console.log("SettingsPage failed to load:", component.errorString())
    }

    function hasAccount() {
        return !!(typeof SettingsManager !== "undefined" && SettingsManager
                  && SettingsManager.userName && String(SettingsManager.userName).trim())
    }

    function withAccount(action) {
        if (hasAccount()) {
            action()
            return
        }
        if (typeof registrationDialog === "undefined" || !registrationDialog) {
            console.log("withAccount: no registrationDialog")
            return
        }
        let onRegistered
        let onCancelled
        onRegistered = function() {
            registrationDialog.registered.disconnect(onRegistered)
            registrationDialog.cancelled.disconnect(onCancelled)
            if (hasAccount())
                action()
        }
        onCancelled = function() {
            registrationDialog.registered.disconnect(onRegistered)
            registrationDialog.cancelled.disconnect(onCancelled)
        }
        registrationDialog.registered.connect(onRegistered)
        registrationDialog.cancelled.connect(onCancelled)
        registrationDialog.openWithReason(qsTr("Register to send to %1 cloud").arg(brandAppName))
    }

    property var activeSendSheet: null

    function openSendSheet() {
        // The results panel calls this directly. Menu entries are already hidden
        // when the app cannot send; this is the same gate for every other caller.
        if (typeof AppFeatures === "undefined" || !AppFeatures || !AppFeatures.sending)
            return
        const component = Qt.createComponent("SendSheet.qml")
        if (component.status !== Component.Ready) {
            console.log("SendSheet failed to load:", component.errorString())
            return
        }
        const host = (typeof frame !== "undefined" && frame) ? frame : parent
        const dialog = component.createObject(host, {
            "aiController": controller,
            "packs": packManager
        })
        activeSendSheet = dialog
        let sendStarted = false
        function scheduleDestroy() {
            Qt.callLater(function() {
                if (activeSendSheet === dialog)
                    activeSendSheet = null
                dialog.destroy()
            })
        }
        dialog.sendRequested.connect(function(mode, checkedPackIds, destinationOwnerByPackId) {
            const capturedMode = mode
            const capturedIds = checkedPackIds
            const capturedOwners = destinationOwnerByPackId || {}
            sendStarted = true
            dialog.exit = null
            dialog.close()
            dialog.visible = false
            Qt.callLater(function() {
                startProcessing()
                sendingFilesPopup.openWithState("sendSheet")
                controller.startSendFromSheet(capturedMode, capturedIds, capturedOwners)
                scheduleDestroy()
            })
        })
        dialog.registrationNeeded.connect(function(reason) {
            if (typeof registrationDialog === "undefined" || !registrationDialog) {
                dialog.onRegistrationFinished(false)
                return
            }
            let onRegistered
            let onCancelled
            onRegistered = function() {
                registrationDialog.registered.disconnect(onRegistered)
                registrationDialog.cancelled.disconnect(onCancelled)
                dialog.onRegistrationFinished(true)
            }
            onCancelled = function() {
                registrationDialog.registered.disconnect(onRegistered)
                registrationDialog.cancelled.disconnect(onCancelled)
                dialog.onRegistrationFinished(false)
            }
            registrationDialog.registered.connect(onRegistered)
            registrationDialog.cancelled.connect(onCancelled)
            registrationDialog.openWithReason(reason)
        })
        dialog.closed.connect(function() {
            if (!sendStarted)
                scheduleDestroy()
        })
        dialog.openSheet()
    }

    property FileDialog exportDialog: FileDialog {
        title: qsTr("Save annotations")
        fileMode: FileDialog.SaveFile
        nameFilters: [ "Zip (*.zip)" ]
        defaultSuffix: "zip"
        currentFile: "annotations.zip"
        onAccepted: dataController.exportAnnotations(selectedFile.toString())
    }

    function showResult(success, message) {
        console.log("Finished with message:", message)
        dismiss()
        if (typeof showPopupMessage === "function") {
            showPopupMessage(success ? qsTr("Success") : qsTr("Error"), message)
            return
        }
        const component = Qt.createComponent("PopupMessage.qml")
        const popupDialogTitleType = success ? qsTr("Success") : qsTr("Error")
        const popupMessage = component.createObject(frame, {
            "popupDialogTitle": popupDialogTitleType,
            "popupDialogText": message
        })
        if (popupMessage) {
            popupMessage.closed.connect(function() { popupMessage.destroy() })
            popupMessage.open()
            console.log("Shown result popup", popupDialogTitleType)
        } else {
            console.log("Result popup has not been shown: ", popupDialogTitleType)
        }
    }
}

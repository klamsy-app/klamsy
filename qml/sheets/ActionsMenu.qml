import "../.."
import ".."
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Controls as Controls
import QtQuick.Controls.impl
import QtQuick.Dialogs
import Qt.labs.qmlmodels
import "../components/RotatedAnchor.js" as RotatedAnchor

// Actions menu built from AppFeatures via Instantiator. Opens as a dropdown anchored
// to the ⋮ that invoked it. The service actions are listed on the Diagnostics screen of
// Settings and run here. When the phone is turned (deviceOrientation.rotation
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
    // reopening calls popup() straight after close(). close() emits closed at once.
    exit: null

    readonly property string exportTitle: qsTr("Export (YOLO + COCO)")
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
    signal settingsClosed()
    signal projectsRequested()
    signal copyPhotoRequested()
    signal photoHeaderPackTapped(var anchor)
    // Clear Cache: the host asks before anything is removed.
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

    // Close the upright Menu while the same session goes on: onClosed keeps the anchor.
    function closeForReopen() {
        restoringPopup = true
        if (opened)
            close()
        if (visible)
            visible = false
        restoringPopup = false
    }

    function buildEntries() {
        const raw = []
        if (showPhotoHeader) {
            // Photo: title + pack. Camera: pack row only (no redundant "Camera" title).
            if (context === "photo")
                raw.push({ kind: "photoTitle" })
            raw.push({ kind: "photoPack" })
            raw.push({ kind: "sep" })
        }
        raw.push({ kind: "projects" })
        if (AppFeatures.sending)
            raw.push({ kind: "send" })
        if (AppFeatures.serviceMenu || AppFeatures.localExport)
            raw.push({ kind: "export" })
        raw.push({ kind: "sep" })
        raw.push({ kind: "settings" })
        return collapseSeparators(raw)
    }

    // The actions listed on the Diagnostics screen of Settings
    function diagnosticsActions() {
        const kinds = []
        if (AppFeatures.serviceMenu)
            kinds.push("clearCache", "checkInternet", "backup")
        if (AppFeatures.backupUpload)
            kinds.push("sendBackup")
        if (AppFeatures.classListSync)
            kinds.push("syncData")
        if (AppFeatures.settingsSync)
            kinds.push("syncSettings")
        if (AppFeatures.logUpload)
            kinds.push("sendLog")
        return kinds.map(kind => ({ kind: kind, title: entryTitle(kind) }))
    }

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

    // Close the upright Menu and/or the rotated overlay.
    function dismiss() {
        restoringPopup = false
        overlayOpen = false
        if (opened)
            close()
        // Also ends a menu that is still in its enter transition.
        if (visible)
            visible = false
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
                    + " anchor=" + (button ? true : false))
        restoringPopup = false
        overlayOpen = false
        if (opened)
            close()
        if (visible)
            visible = false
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

    // Android back / Escape closes the menu. Returns true if handled.
    function handleBack() {
        if (!menuOpen)
            return false
        dismiss()
        return true
    }

    // The Back key is taken here: left to the window, it may send the app to the background
    onOpened: contentItem.forceActiveFocus()
    Connections {
        target: actionsMenu.contentItem.Keys
        function onPressed(event) {
            if (event.key === Qt.Key_Back || event.key === Qt.Key_Escape)
                event.accepted = actionsMenu.handleBack()
        }
    }

    // The page opened from this menu, and where the menu was: leaving the page by Back
    // brings the menu back
    property string openedPage: ""
    property var pageButton: null
    readonly property var pageKinds: ["projects", "classes", "settings", "about"]

    function pageLeft(kind) {
        if (openedPage !== kind)
            return
        openedPage = ""
        openFrom(pageButton)
    }

    function activateEntry(kind) {
        const fromMenu = menuOpen && pageKinds.indexOf(kind) >= 0
        if (fromMenu) {
            openedPage = kind
            pageButton = anchorButton
        } else if (kind === "about" && openedPage === "settings") {
            openedPage = kind
        }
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
        case "copyPhoto":
            dismiss()
            copyPhotoRequested()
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
            if (fromMenu && settingsPage)
                settingsPage.rejected.connect(() => pageLeft("settings"))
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

    component AboutButton: AbstractButton {
        objectName: "actionsMenuAboutButton"
        width: Theme.tapTarget
        height: Theme.tapTarget
        Accessible.name: actionsMenu.entryTitle("about")
        contentItem: Item {
            IconImage {
                anchors.centerIn: parent
                source: "qrc:/icons/material/info.svg"
                sourceSize.width: 24
                sourceSize.height: 24
                width: 24
                height: 24
                color: Theme.ink2
            }
        }
    }

    function entryTitle(kind) {
        switch (kind) {
        case "photoTitle":
            return photoHeaderTitle
        case "photoPack":
            return photoHeaderSubtitle
        case "copyPhoto":
            return qsTr("Copy to another project")
        case "clear":
            return qsTr("Clear current annotations")
        case "export":
            return exportTitle
        case "send":
            return qsTr("Send images")
        case "projects":
            return qsTr("Projects")
        case "settings":
            return qsTr("Settings")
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
        case "copyPhoto":
            return "qrc:/icons/material/folder.svg"
        case "clear":
            return "qrc:/icons/material/ink_eraser.svg"
        case "export":
            return "qrc:/icons/material/file_export.svg"
        case "send":
            return "qrc:/icons/material/send.svg"
        case "projects":
            return "qrc:/icons/material/folder.svg"
        case "settings":
            return "qrc:/icons/material/settings.svg"
        }
        return ""
    }

    function entryObjectName(kind) {
        switch (kind) {
        case "photoTitle":
            return "actionsMenuPhotoTitle"
        case "photoPack":
            return "actionsMenuPhotoPack"
        case "copyPhoto":
            return "copyPhotoItem"
        case "clear":
            return "clearAnnotationsItem"
        case "export":
            return "exportAnnotationsItem"
        case "send":
            return "sendImagesItem"
        case "projects":
            return "projectsItem"
        case "settings":
            return "actionsMenuSettingsRow"
        }
        return ""
    }

    function entryEnabled(kind) {
        if (kind === "photoTitle")
            return false
        return true
    }

    onAboutToShow: {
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
            onVisibleChanged: if (visible) forceActiveFocus()
            Keys.onPressed: (event) => {
                if (event.key === Qt.Key_Back || event.key === Qt.Key_Escape)
                    event.accepted = actionsMenu.handleBack()
            }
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
                        border.color: Theme.edge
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
                                    wrapMode: Text.WordWrap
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

                            AboutButton {
                                visible: rowRoot.kind === "projects"
                                anchors.right: parent.right
                                anchors.verticalCenter: parent.verticalCenter
                                onClicked: rowRoot.menu.activateEntry("about")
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
                roleValue: "copyPhoto"
                MenuItem {
                    objectName: "copyPhotoItem"
                    text: qsTr("Copy to another project")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/folder.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: {
                        actionsMenu.dismiss()
                        actionsMenu.copyPhotoRequested()
                    }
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
                    text: qsTr("Projects")
                    width: actionsMenu.width
                    icon.source: "qrc:/icons/material/folder.svg"
                    icon.color: enabled ? Theme.ink : Theme.ink2
                    icon.width: 28
                    icon.height: 28
                    onTriggered: actionsMenu.activateEntry("projects")
                    AboutButton {
                        anchors.right: parent.right
                        anchors.verticalCenter: parent.verticalCenter
                        onClicked: actionsMenu.activateEntry("about")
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
                    onTriggered: actionsMenu.activateEntry("settings")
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

    property var settingsPage: null // the one opened last

    function openSettings(section, projectId) {
        settingsOpenCount += 1
        if (!openSettingsUi)
            return
        const component = Qt.createComponent("../settings/SettingsPage.qml")
        if (component.status === Component.Ready) {
            const page = component.createObject(frame, {
                diagnostics: diagnosticsActions(),
                aboutTitle: entryTitle("about"),
                projectId: projectId || 0
            })
            settingsPage = page
            // Settings closes first: what an action says or asks appears over the photo.
            // Closing saves what was changed there
            page.closed.connect(() => settingsClosed())
            page.actionRequested.connect(kind => {
                // The classes open over the page they were asked from, and Back returns to it
                if (kind !== "classes")
                    page.accept()
                activateEntry(kind)
            })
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
    // The project's photos have nowhere to go: why, in place of the Send window
    signal destinationMissing(string code)

    // The destination's own settings; Back from them leaves Settings
    function openDestination() {
        openSettings("send", dataController.currentProject)
        if (settingsPage)
            settingsPage.entrySection = "send"
        return settingsPage
    }
    // The photos the filter of the strip lists, empty without a filter
    property var filteredPaths: []

    function openSendSheet(selectedPaths) {
        // The results panel calls this directly. Menu entries are already hidden
        // when the app cannot send; this is the same gate for every other caller.
        if (typeof AppFeatures === "undefined" || !AppFeatures || !AppFeatures.sending)
            return
        if (typeof dataController !== "undefined" && dataController.currentProject > 0
                && typeof uploadManager !== "undefined" && uploadManager) {
            const code = uploadManager.cannotSendPackStatus(packManager.activeId, SettingsManager.userName || "").code
            if (code === "NotSetUp" || code === "NoConsent") {
                destinationMissing(code)
                return
            }
        }
        const component = Qt.createComponent("SendSheet.qml")
        if (component.status !== Component.Ready) {
            console.log("SendSheet failed to load:", component.errorString())
            return
        }
        const host = (typeof frame !== "undefined" && frame) ? frame : parent
        const selected = selectedPaths || []
        const filtered = selected.length > 0 ? [] : filteredPaths
        if (selected.length > 0 || filtered.length > 0)
            controller.setSelectedPhotos(selected.length > 0 ? selected : filtered)
        const dialog = component.createObject(host, {
            "startMode": selected.length > 0 ? "selected" : "newChanged",
            "filterCount": filtered.length,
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
        dialog.destinationRequested.connect(function() {
            const page = openDestination()
            if (page)
                page.closed.connect(() => dialog.refresh())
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
        currentFile: StandardPaths.writableLocation(StandardPaths.DocumentsLocation) + "/annotations.zip"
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

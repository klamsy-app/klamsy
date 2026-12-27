import "../.."
import ".."
import QtCore
import QtQuick
import QtQuick.Controls
import QtQuick.Dialogs

// What the app does beyond the photo: the ⋮ opens Settings at once, and the rows there ask for
// these. The service actions are listed on the Diagnostics screen of Settings and run here.
Item {
    id: actionsMenu
    objectName: "actionsMenu"

    // Which screen Settings was opened from: "photo" | "camera", set before openFrom
    property string context: "photo"
    // While the phone is turned the title over the photo is hidden, and Settings leads where it did
    property bool showPhotoHeader: false

    property var anchorButton: null
    property int settingsOpenCount: 0
    // When false, openSettings only counts (ui-layout scenes stub Settings)
    property bool openSettingsUi: true

    signal classesRequested()
    signal settingsClosed()
    signal projectsRequested()
    signal photoHeaderPackTapped(var anchor)
    // Clear Cache: the host asks before anything is removed.
    signal clearCacheRequested(var anchor)

    function openFrom(button) {
        anchorButton = button
        if (!settingsPage || !settingsPage.visible)
            openSettings()
    }

    function closeSettings() {
        if (settingsPage && settingsPage.opened)
            settingsPage.close()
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

    function activateEntry(kind) {
        switch (kind) {
        case "photo":
            photoHeaderPackTapped(anchorButton)
            break
        case "export":
            exportDialog.open()
            break
        case "send":
            openSendSheet()
            break
        case "projects":
            projectsRequested()
            break
        case "models":
            openSettings("models")
            if (settingsPage)
                settingsPage.entrySection = "models"
            break
        case "classes":
            classesRequested()
            break
        case "clearCache":
            clearCacheRequested(anchorButton)
            break
        case "checkInternet":
            internetChecker.checkConnection()
            break
        case "backup":
            dataController.backupDatabase()
            break
        case "sendBackup":
            withAccount(function() {
                dataController.sendDatabaseBackup()
            })
            break
        case "syncData":
            dataController.fetchObjectsInfo()
            break
        case "syncSettings":
            withAccount(function() {
                dataController.fetchUserSettings(SettingsManager.userName, true)
            })
            break
        case "sendLog":
            withAccount(function() {
                dataController.uploadLog(SettingsManager.userName)
            })
            break
        case "about":
            if (typeof openAboutSheet === "function")
                openAboutSheet()
            break
        }
    }

    function entryTitle(kind) {
        switch (kind) {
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

    Component.onCompleted: {
        dataController.annotationsExportFinished.connect(showResult)
        dataController.uploadLogFinished.connect(showResult)
        dataController.backupDatabaseSucceeded.connect(function(name) {
            showResult(true, qsTr("Backup saved as %1").arg(name))
        })
        dataController.backupDatabaseFailed.connect(function(text) {
            showResult(false, text)
        })
    }

    property var settingsPage: null // the one opened last

    function openSettings(section, projectId) {
        settingsOpenCount += 1
        if (!openSettingsUi)
            return
        const component = Qt.createComponent("../settings/SettingsPage.qml")
        if (component.status === Component.Ready) {
            // Over the whole window: the frame may already stand clear of the status bar, and the
            // page does that itself
            const page = component.createObject(frame, {
                parent: Overlay.overlay,
                diagnostics: diagnosticsActions(),
                aboutTitle: entryTitle("about"),
                headingOpensProject: showPhotoHeader,
                projectId: projectId || 0
            })
            const previous = settingsPage
            settingsPage = page
            // Closing saves what was changed there
            page.closed.connect(() => settingsClosed())
            // A page is made at every opening. The last one is kept for those who ask it what was
            // open; the ones before it go once they are off the screen
            page.closed.connect(() => Qt.callLater(() => {
                if (page !== settingsPage)
                    page.destroy()
            }))
            if (previous && !previous.visible)
                previous.destroy()
            page.actionRequested.connect(kind => {
                // These open over the page they were asked from, and Back returns to it. What
                // another action says or asks appears over the photo, so Settings closes first
                if (["send", "export", "classes", "projects", "about"].indexOf(kind) < 0)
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
                closeSettings() // the progress is shown over the photo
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

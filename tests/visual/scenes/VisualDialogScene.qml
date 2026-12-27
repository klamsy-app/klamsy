import QtQuick
import QtQuick.Controls
import "../../../qml"

// Settings tabs, pack edit, class properties, cloud wizard steps, PopupMessage.
// Dialogs are direct children (not Loader) so contentItem implicit height matches
// DialogFormHeightScene and form fields lay out under the software/offscreen backend.
Item {
    id: frame
    width: 390
    height: 844
    property string variant: "settings-0"
    // Screen per number in a settings variant
    readonly property var settingsScreens: ["models", "look", "account", "list", "send",
                                            "photos", "camera", "diagnostics",
                                            "boxes"]
    property string colorScheme: "Light"
    property bool ready: false
    readonly property string targetObjectName: {
        if (variant.indexOf("settings-") === 0)
            return "settingsVisualBox"
        if (variant === "pack-edit")
            return "packEditVisualBox"
        if (variant === "class-props")
            return "classPropsVisualBox"
        if (variant.indexOf("wizard-") === 0)
            return "wizardVisualBox"
        if (variant === "popup-check-internet")
            return "popupMessagePanel"
        return ""
    }

    onColorSchemeChanged: Theme.setColorScheme(colorScheme)
    Component.onCompleted: Theme.setColorScheme(colorScheme)

    Rectangle {
        anchors.fill: parent
        color: Theme.background
    }

    // The Boxes page offers what only the app window has
    QtObject {
        id: mainWindow
        property bool showConfidence: false
    }

    SettingsPage {
        id: settingsDialog
        parent: frame
        // What the ⋮ menu hands over in the app
        aboutTitle: qsTr("About %1").arg("Klamsy")
        diagnostics: [
            { kind: "clearCache", title: qsTr("Clear Cache") },
            { kind: "checkInternet", title: qsTr("Check internet") },
            { kind: "backup", title: qsTr("Backup") },
            { kind: "sendBackup", title: qsTr("Send backup") },
            { kind: "syncData", title: qsTr("Sync Data") },
            { kind: "syncSettings", title: qsTr("Sync Settings") },
            { kind: "sendLog", title: qsTr("Send Log") }
        ]
    }
    PackEditDialog {
        id: packEditDialog
        parent: frame
    }
    ClassPropertiesDialog {
        id: classPropsDialog
        parent: frame
    }
    CloudPackWizard {
        id: wizardDialog
        parent: frame
    }
    PopupMessage {
        id: popupDialog
        parent: frame
        popupDialogTitle: qsTr("Check internet")
        popupDialogText: qsTr("No connection. Check Wi‑Fi or mobile data, then try again.")
    }

    function fieldNamesForVariant() {
        const settingsFields = {
            "settings-0": ["addCloudPackButton", "settingsBack"],
            "settings-1": ["colorSchemeSegments"],
            "settings-2": ["settingsUserNameField"],
            "settings-3": ["settingsSection-models", "settingsBack"],
            "settings-4": ["settingsBack"],
            "settings-5": ["photosPackName"],
            "settings-6": ["usePreviewCheck", "useFlashCheck"],
            "settings-7": ["enableLoggingCheck"],
            "settings-8": ["showConfidenceCheck"]
        }
        if (settingsFields[variant])
            return settingsFields[variant]
        if (variant === "pack-edit")
            return ["packEditClassChip", "packEditClose"]
        if (variant === "class-props")
            return ["classPropsAliasField", "classPropsDescriptionField", "classPropsSave"]
        if (variant === "wizard-0")
            return ["wizardServiceCombo", "wizardNext", "wizardCancel"]
        if (variant === "wizard-1")
            return ["wizardModelField", "wizardUrlField", "wizardBack"]
        if (variant === "wizard-2")
            return ["wizardKeyField", "wizardConsentCheck"]
        if (variant === "wizard-3")
            return ["wizardChoosePhoto", "wizardSave"]
        if (variant === "popup-check-internet")
            return ["popupMessageOk"]
        return []
    }

    function findNamed(item, name) {
        if (!item || !name)
            return null
        if (item.objectName === name)
            return item
        if (item.contentItem) {
            const c = findNamed(item.contentItem, name)
            if (c)
                return c
        }
        if (item.footer) {
            const ftr = findNamed(item.footer, name)
            if (ftr)
                return ftr
        }
        if (item.header) {
            const hdr = findNamed(item.header, name)
            if (hdr)
                return hdr
        }
        if (item.contentData) {
            for (let d = 0; d < item.contentData.length; ++d) {
                const f = findNamed(item.contentData[d], name)
                if (f)
                    return f
            }
        }
        const kids = item.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i) {
                const f = findNamed(kids[i], name)
                if (f)
                    return f
            }
        }
        return null
    }

    function activeDialog() {
        if (variant.indexOf("settings-") === 0)
            return settingsDialog
        if (variant === "pack-edit")
            return packEditDialog
        if (variant === "class-props")
            return classPropsDialog
        if (variant.indexOf("wizard-") === 0)
            return wizardDialog
        if (variant === "popup-check-internet")
            return popupDialog
        return null
    }

    function fieldsReady(names) {
        if (!names || names.length === 0)
            return true
        const dlg = activeDialog()
        for (let i = 0; i < names.length; ++i) {
            const f = findNamed(dlg, names[i]) || findNamed(frame, names[i])
            if (!f || !f.visible || f.width < 2 || f.height < 2)
                return false
        }
        return true
    }

    function forcePortraitChrome(dlg) {
        // Offscreen ApplicationWindow: keep portrait chrome so form preferredHeight
        // is not collapsed by the turned-layout branch (Layout.preferredHeight: 0).
        if (!dlg)
            return
        if (dlg.openRotation !== undefined)
            dlg.openRotation = 0
        if (typeof dlg.layoutTurned === "function")
            dlg.layoutTurned()
    }

    function forceControlGeometry(name, minW, minH, preferTapSize) {
        const f = findNamed(activeDialog(), name) || findNamed(frame, name)
        if (!f)
            return
        // ColumnLayout / StackLayout overwrite item.width/height on polish. Pin a
        // floor via Layout.minimum* / implicits so software/offscreen CheckBoxes are
        // not left at 0×0. Prefer natural Control implicits for form fields; only
        // boost preferred size for chrome (tabs/buttons) that stay 0×0.
        const floorW = 2
        const floorH = 2
        if (f.Layout !== undefined) {
            if ((f.Layout.minimumWidth || 0) < floorW)
                f.Layout.minimumWidth = floorW
            if ((f.Layout.minimumHeight || 0) < floorH)
                f.Layout.minimumHeight = floorH
        }
        if (f.implicitWidth < floorW)
            f.implicitWidth = floorW
        if (f.implicitHeight < floorH)
            f.implicitHeight = floorH
        if (preferTapSize && (f.width < minW || f.height < minH)) {
            if (f.Layout !== undefined) {
                if (f.width < minW && (f.Layout.preferredWidth || 0) < minW)
                    f.Layout.preferredWidth = minW
                if (f.height < minH && (f.Layout.preferredHeight || 0) < minH)
                    f.Layout.preferredHeight = minH
            }
            if (f.width < minW)
                f.width = minW
            if (f.height < minH)
                f.height = minH
        }
    }

    function resetSettingsScroll() {
        const flick = findNamed(settingsDialog, "settingsPagesFlick")
        if (flick && flick.contentY !== undefined)
            flick.contentY = 0
    }

    function polishKnownFields() {
        const tap = Theme.tapTarget
        // Display CheckBoxes: Layout.fillWidth + a 2px floor — do not boost preferred
        // size to tapTarget (that rewrites settings-display goldens). Other dialog
        // fields keep the tapTarget boost used when their goldens were captured.
        const checkboxFloorOnly = {
            "usePreviewCheck": true,
            "useFlashCheck": true,
            "enableLoggingCheck": true,
            "showConfidenceCheck": true
        }
        const names = fieldNamesForVariant()
        for (let i = 0; i < names.length; ++i) {
            const n = names[i]
            forceControlGeometry(n, Math.max(2, tap), Math.max(2, tap), !checkboxFloorOnly[n])
        }
        // Tabs / footer / model-tab actions often report 0×0 under software/offscreen.
        const extras = [
            "settingsBack", "settingsSection-models", "addCloudPackButton", "addZipPackButton", "settingsOk", "settingsCancel",
            "wizardNext", "wizardBack", "wizardCancel", "wizardSave",
            "packEditClose", "classPropsSave", "classPropsCancel", "popupMessageOk",
            "replayMascotTourRow"
        ]
        for (let j = 0; j < extras.length; ++j)
            forceControlGeometry(extras[j], tap, tap, true)
    }

    function openVariant() {
        const rot = (typeof deviceOrientation !== "undefined" && deviceOrientation)
                    ? deviceOrientation.rotation : 0
        if (variant.indexOf("settings-") === 0) {
            const screen = settingsScreens[Number(variant.split("-")[1] || 0)]
            // Re-apply the screen after open settles (same pattern as wizard step): a
            // pre-open currentSection can be overwritten when the Dialog first shows.
            settingsDialog.currentSection = screen
            settingsDialog.open()
            Qt.callLater(function () {
                settingsDialog.currentSection = screen
                if (rot === 0)
                    forcePortraitChrome(settingsDialog)
                resetSettingsScroll()
                waitFields.fieldNames = fieldNamesForVariant()
                waitFields.ticks = 0
                waitFields.start()
            })
            return
        }
        if (variant === "pack-edit") {
            packEditDialog.openFor("robo")
            if (rot === 0)
                forcePortraitChrome(packEditDialog)
            waitFields.fieldNames = fieldNamesForVariant()
            waitFields.ticks = 0
            waitFields.start()
            return
        }
        if (variant === "class-props") {
            classPropsDialog.openFor("robo", {
                classId: 17,
                original: "dog",
                alias: "bird",
                description: "A common bird species",
                infoUrl: ""
            })
            if (rot === 0)
                forcePortraitChrome(classPropsDialog)
            waitFields.fieldNames = fieldNamesForVariant()
            waitFields.ticks = 0
            waitFields.start()
            return
        }
        if (variant.indexOf("wizard-") === 0) {
            const step = Number(variant.split("-")[1] || 0)
            wizardDialog.open()
            // onAboutToShow resets step; set the intended page after open settles.
            Qt.callLater(function() {
                if (rot === 0)
                    forcePortraitChrome(wizardDialog)
                wizardDialog.step = step
                Qt.callLater(function() {
                    wizardDialog.step = step
                    if (rot === 0)
                        forcePortraitChrome(wizardDialog)
                    waitFields.fieldNames = fieldNamesForVariant()
                    waitFields.ticks = 0
                    waitFields.start()
                })
            })
            return
        }
        if (variant === "popup-check-internet") {
            popupDialog.open()
            waitFields.fieldNames = fieldNamesForVariant()
            waitFields.ticks = 0
            waitFields.start()
            return
        }
        frame.ready = true
    }

    Timer {
        interval: 40
        running: true
        repeat: false
        onTriggered: openVariant()
    }

    Timer {
        id: waitFields
        interval: 40
        repeat: true
        property var fieldNames: []
        property int ticks: 0
        onTriggered: {
            ticks += 1
            if (variant.indexOf("settings-") === 0) {
                const screen = settingsScreens[Number(variant.split("-")[1] || 0)]
                if (settingsDialog.currentSection !== screen)
                    settingsDialog.currentSection = screen
                resetSettingsScroll()
            }
            polishKnownFields()
            // Keep polishing until fields have real geometry; do not mark ready on a
            // short timeout while CheckBoxes are still 0×0 under software/offscreen.
            if (fieldsReady(fieldNames)) {
                stop()
                polishKnownFields()
                frame.ready = true
            } else if (ticks > 300) {
                stop()
                polishKnownFields()
                frame.ready = true
            }
        }
    }
}

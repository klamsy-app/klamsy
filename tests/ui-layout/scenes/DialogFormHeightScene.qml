import QtQuick
import QtQuick.Controls
import "../../../qml"

// Regression: turned-layout contentItem wrappers must forward the form's implicit size
// so portrait dialogs show their first field (not only title + buttons).
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    Rectangle {
        anchors.fill: parent
        color: Theme.background
    }

    CloudPackWizard {
        id: wizard
        parent: frame
        objectName: "wizardDialog"
    }
    ClassPropertiesDialog {
        id: classProps
        parent: frame
        objectName: "classPropsDialog"
    }
    PackEditDialog {
        id: packEdit
        parent: frame
        objectName: "packEditDialog"
    }
    SettingsPage {
        id: settings
        parent: frame
        objectName: "settingsDialog"
        currentSection: "account"
    }

    function findNamed(item, name) {
        if (!item)
            return null
        if (item.objectName === name)
            return item
        const kids = item.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i) {
                const f = findNamed(kids[i], name)
                if (f)
                    return f
            }
        }
        if (item.contentItem)
            return findNamed(item.contentItem, name)
        if (item.contentData) {
            for (let j = 0; j < item.contentData.length; ++j) {
                const f2 = findNamed(item.contentData[j], name)
                if (f2)
                    return f2
            }
        }
        return null
    }

    function insideDialog(field, dlg) {
        if (!field || !dlg || !dlg.background)
            return false
        const bg = dlg.background
        const tl = bg.mapToItem(frame, 0, 0)
        const p = field.mapToItem(frame, 0, 0)
        return field.visible && field.width > 0 && field.height > 0
                && p.x >= tl.x - 2 && p.y >= tl.y - 2
                && p.x + field.width <= tl.x + bg.width + 2
                && p.y + field.height <= tl.y + bg.height + 2
    }

    function checkDialog(name, dlg, fieldName, out) {
        if (!(dlg.opened || dlg.visible)) {
            out.push(name + ": not open")
            return
        }
        const content = dlg.contentItem
        const h = content ? content.implicitHeight : 0
        if (!(h > 100))
            out.push(name + ": content implicitHeight " + Math.round(h) + " <= 100")
        const field = findNamed(dlg, fieldName)
        if (!field) {
            out.push(name + ": missing first field " + fieldName)
            return
        }
        if (!insideDialog(field, dlg))
            out.push(name + ": first field not visible inside dialog")
    }

    function problems() {
        if (!ready)
            return ["DialogFormHeight checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 80
        running: true
        repeat: false
        onTriggered: {
            // Portrait-only contract; clear any rotation left by a prior test row.
            deviceOrientation.rotation = 0
            openTimer.start()
        }
    }

    Timer {
        id: openTimer
        interval: 60
        repeat: false
        onTriggered: {
            wizard.open()
            wizard.step = 0
            classProps.openFor("robo", {
                classId: 17,
                original: "vest",
                alias: "helmet",
                description: "",
                infoUrl: ""
            })
            packEdit.openFor("robo")
            settings.open()
            checkTimer.start()
        }
    }

    Timer {
        id: checkTimer
        interval: 120
        repeat: false
        onTriggered: {
            const out = []
            if (deviceOrientation.rotation !== 0)
                out.push("expected rotation 0, got " + deviceOrientation.rotation)
            checkDialog("wizard", wizard, "wizardServiceCombo", out)
            checkDialog("classProps", classProps, "classPropsAliasField", out)
            checkDialog("packEdit", packEdit, "packEditApiKeyField", out)
            checkDialog("settings", settings, "settingsUserNameField", out)
            collectedProblems = out
            ready = true
        }
    }
}

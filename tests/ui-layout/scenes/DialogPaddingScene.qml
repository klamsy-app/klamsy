import QtQuick
import QtQuick.Controls
import "../../../qml"

// Dialog inner padding (Theme.space3) and landscape window sizing for Settings,
// PackEdit, ClassProperties, and CloudPackWizard. C++ grabs PNGs via shot handshake.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []
    property string shotDir: ""
    property string pendingShot: ""
    property bool shotCaptured: false
    property bool captureReady: false

    readonly property int inset: Theme.space3
    readonly property int scrollReserve: Theme.space5

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    SettingsPage {
        id: settingsDialog
        parent: frame
        objectName: "settingsDialog"
    }
    PackEditDialog {
        id: packEdit
        parent: frame
        objectName: "packEditDialog"
    }
    ClassPropertiesDialog {
        id: classProps
        parent: frame
        objectName: "classPropsDialog"
    }
    CloudPackWizard {
        id: wizard
        parent: frame
        objectName: "wizardDialog"
    }

    function findNamed(item, name, acc) {
        if (!item)
            return
        if (item.objectName === name)
            acc.push(item)
        const kids = item.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i)
                findNamed(kids[i], name, acc)
        }
        if (item.contentItem)
            findNamed(item.contentItem, name, acc)
        if (item.contentData) {
            for (let j = 0; j < item.contentData.length; ++j)
                findNamed(item.contentData[j], name, acc)
        }
    }

    function mappedRect(item) {
        if (!item)
            return null
        const tl = item.mapToItem(frame, 0, 0)
        return Qt.rect(tl.x, tl.y, item.width, item.height)
    }

    function assertFieldInsets(dlgName, dlg, fieldNames, barName, out) {
        if (!(dlg.opened || dlg.visible)) {
            out.push(dlgName + ": not open")
            return
        }
        const bg = dlg.background
        if (!bg) {
            out.push(dlgName + ": no background")
            return
        }
        const content = mappedRect(bg)
        let barW = 0
        if (barName) {
            const bars = []
            findNamed(dlg, barName, bars)
            if (bars.length > 0 && bars[0].visible && bars[0].width > 0)
                barW = bars[0].width
        }
        const leftMin = content.x + inset - 1
        const rightMax = content.x + content.width - inset - barW + 1
        for (let i = 0; i < fieldNames.length; ++i) {
            const fields = []
            findNamed(dlg, fieldNames[i], fields)
            if (fields.length === 0) {
                out.push(dlgName + ": missing field " + fieldNames[i])
                continue
            }
            for (let j = 0; j < fields.length; ++j) {
                const f = fields[j]
                if (!f.visible || f.width <= 0)
                    continue
                const r = mappedRect(f)
                if (r.x < leftMin)
                    out.push(dlgName + " " + fieldNames[i] + ": left inset "
                             + Math.round(r.x - content.x) + " < " + inset)
                if (r.x + r.width > rightMax)
                    out.push(dlgName + " " + fieldNames[i] + ": right under/over scroll "
                             + Math.round((content.x + content.width) - (r.x + r.width))
                             + " (bar " + Math.round(barW) + ")")
            }
        }
    }

    function requestShot(name, done) {
        if (!shotDir || shotDir.length === 0) {
            if (done)
                Qt.callLater(done)
            return
        }
        shotDelay.pendingName = name + "-" + Math.round(frame.width) + "x" + Math.round(frame.height)
        shotDelay.pendingDone = done
        shotDelay.start()
    }

    Timer {
        id: shotDelay
        interval: 220
        repeat: false
        property string pendingName: ""
        property var pendingDone: null
        onTriggered: {
            pendingShot = pendingName
            shotCaptured = false
            captureReady = true
            function waitCapture() {
                if (shotCaptured) {
                    captureReady = false
                    pendingShot = ""
                    const done = pendingDone
                    pendingDone = null
                    if (done)
                        done()
                    return
                }
                Qt.callLater(waitCapture)
            }
            waitCapture()
        }
    }

    function closeAll() {
        settingsDialog.close()
        packEdit.close()
        classProps.close()
        wizard.close()
    }

    function problems() {
        if (!ready)
            return ["DialogPadding checks not finished"]
        return collectedProblems
    }

    Timer {
        id: stepTimer
        interval: 80
        running: true
        repeat: false
        property var out: []
        property int phase: 0

        onTriggered: {
            if (ready)
                return
            deviceOrientation.rotation = 0

            if (phase === 0) {
                closeAll()
                settingsDialog.currentSection = "account"
                settingsDialog.open()
                phase = 1
                stepTimer.interval = 120
                stepTimer.start()
                return
            }
            if (phase === 1) {
                assertFieldInsets("settings", settingsDialog,
                                  ["settingsAccountRow"], "settingsScrollBar", out)
                if (frame.width > frame.height) {
                    const maxW = Math.min(720, frame.width * 0.9)
                    if (settingsDialog.width + 1 < maxW * 0.85)
                        out.push("settings landscape width " + Math.round(settingsDialog.width)
                                 + " too narrow vs ~" + Math.round(maxW))
                }
                requestShot("settings", function() {
                    closeAll()
                    packEdit.openFor("robo")
                    phase = 2
                    stepTimer.start()
                })
                return
            }
            if (phase === 2) {
                assertFieldInsets("packEdit", packEdit,
                                  ["packEditApiKeyField", "packEditClassChip"],
                                  "packEditScrollBar", out)
                requestShot("pack-edit", function() {
                    closeAll()
                    classProps.openFor("robo", {
                                           classId: 3,
                                           original: "helmet",
                                           alias: "",
                                           description: "",
                                           infoUrl: ""
                                       })
                    phase = 3
                    stepTimer.start()
                })
                return
            }
            if (phase === 3) {
                assertFieldInsets("classProps", classProps,
                                  ["classPropsAliasField"], "classPropsScrollBar", out)
                if (frame.width > frame.height
                        && classProps.height + 1 < frame.height * 0.7)
                    out.push("classProps landscape height " + Math.round(classProps.height)
                             + " < 70% of " + Math.round(frame.height))
                requestShot("class-props", function() {
                    closeAll()
                    wizard.open()
                    wizard.step = 0
                    phase = 4
                    stepTimer.start()
                })
                return
            }
            if (phase === 4) {
                assertFieldInsets("wizard", wizard,
                                  ["wizardServiceCombo"], "wizardScrollBar", out)
                if (frame.width > frame.height
                        && wizard.height + 1 < frame.height * 0.7)
                    out.push("wizard landscape height " + Math.round(wizard.height)
                             + " < 70% of " + Math.round(frame.height))
                requestShot("wizard", function() {
                    closeAll()
                    collectedProblems = out
                    ready = true
                })
            }
        }
    }
}

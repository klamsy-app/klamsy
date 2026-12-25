import QtQuick
import QtQuick.Controls
import "../../../qml"

// At 390×844 rotation 90: opening Settings / Edit pack / Class N / cloud wizard must keep
// the window size (no setPortraitScreen(false)) and draw a rotated panel inside the window.
// Focusing a TextField must not release the portrait lock.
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

    readonly property int insetTop: 88
    readonly property int insetBottom: 135

    Component.onCompleted: {
        if (typeof systemBarsInsets !== "undefined" && systemBarsInsets) {
            systemBarsInsets.top = insetTop
            systemBarsInsets.bottom = insetBottom
            systemBarsInsets.left = 0
            systemBarsInsets.right = 0
        }
        if (typeof deviceOrientation !== "undefined" && deviceOrientation)
            deviceOrientation.rotation = 90
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    SettingsPage {
        id: settingsDialog
        parent: frame
        objectName: "settingsDialog"
        currentSection: "account" // a screen with text fields
    }

    PackEditDialog {
        id: classEditor
        parent: frame
        objectName: "classEditorDialog"
    }

    ClassPropertiesDialog {
        id: classProps
        parent: frame
        objectName: "classPropertiesDialog"
    }

    CloudPackWizard {
        id: cloudWizard
        parent: frame
        objectName: "cloudPackWizard"
    }

    function unlockCount() {
        if (typeof deviceOrientation.unlockCallCount === "function")
            return deviceOrientation.unlockCallCount()
        return 0
    }

    function assertRotatedNoUnlock(name, dialog, unlockBefore, out) {
        if (!(dialog.opened || dialog.visible)) {
            out.push(name + ": not open")
            return
        }
        if (dialog.openRotation !== 90)
            out.push(name + ": openRotation=" + dialog.openRotation + " expected 90")
        if (!dialog.useTurnedLayout)
            out.push(name + ": useTurnedLayout expected")
        if (frame.width !== 390 || frame.height !== 844)
            out.push(name + ": window size changed to " + frame.width + "x" + frame.height)
        if (unlockCount() !== unlockBefore)
            out.push(name + ": setPortraitScreen(false) on open")
        if (typeof dialog.visualRect === "function") {
            const r = dialog.visualRect()
            const tol = 3
            if (r.y + tol < frame.insetTop)
                out.push(name + ": overlaps status bar")
            if (r.y + r.height > frame.height - frame.insetBottom + tol)
                out.push(name + ": overlaps nav bar")
        }
    }

    function requestShot(name, done) {
        if (!shotDir || shotDir.length === 0) {
            if (done)
                Qt.callLater(done)
            return
        }
        pendingShot = name
        shotCaptured = false
        captureReady = true
        function waitCapture() {
            if (shotCaptured) {
                captureReady = false
                pendingShot = ""
                if (done)
                    done()
                return
            }
            Qt.callLater(waitCapture)
        }
        waitCapture()
    }

    function problems() {
        if (!ready)
            return ["DialogsStayPortrait checks not finished"]
        return collectedProblems
    }

    Timer {
        id: stepTimer
        interval: 80
        running: true
        repeat: true
        property var out: []
        property int phase: 0

        onTriggered: {
            if (ready)
                return
            if (phase === 0) {
                stepTimer.repeat = false
                const unlockBefore = frame.unlockCount()
                settingsDialog.open()
                Qt.callLater(function() {
                    assertRotatedNoUnlock("settings", settingsDialog, unlockBefore, out)
                    requestShot("settings-stay-portrait-90", function() {
                        let field = null
                        function findField(item) {
                            if (!item || field)
                                return
                            if (item.hasOwnProperty("placeholderTextColor")
                                    && item.hasOwnProperty("text") && item.visible)
                                field = item
                            const kids = item.children
                            if (kids) {
                                for (let i = 0; i < kids.length; ++i)
                                    findField(kids[i])
                            }
                            if (item.contentItem)
                                findField(item.contentItem)
                        }
                        findField(settingsDialog)
                        const unlockMid = frame.unlockCount()
                        if (field && typeof field.forceActiveFocus === "function") {
                            field.forceActiveFocus()
                            Qt.callLater(function() {
                                if (frame.unlockCount() !== unlockMid)
                                    out.push("settings: TextField focus released portrait")
                                settingsDialog.close()
                                phase = 1
                                stepTimer.repeat = true
                                stepTimer.start()
                            })
                        } else {
                            out.push("settings: no TextField found to focus")
                            settingsDialog.close()
                            phase = 1
                            stepTimer.repeat = true
                            stepTimer.start()
                        }
                    })
                })
                return
            }
            if (phase === 1) {
                stepTimer.repeat = false
                const unlockBefore = frame.unlockCount()
                classEditor.openFor("coco")
                Qt.callLater(function() {
                    assertRotatedNoUnlock("classEditor", classEditor, unlockBefore, out)
                    classEditor.close()
                    phase = 2
                    stepTimer.repeat = true
                    stepTimer.start()
                })
                return
            }
            if (phase === 2) {
                stepTimer.repeat = false
                const unlockBefore = frame.unlockCount()
                classProps.openFor("coco", {
                    classId: 1,
                    original: "cat",
                    alias: "Cat",
                    description: "",
                    infoUrl: ""
                })
                Qt.callLater(function() {
                    assertRotatedNoUnlock("classProps", classProps, unlockBefore, out)
                    classProps.close()
                    phase = 3
                    stepTimer.repeat = true
                    stepTimer.start()
                })
                return
            }
            if (phase === 3) {
                stepTimer.repeat = false
                const unlockBefore = frame.unlockCount()
                cloudWizard.open()
                Qt.callLater(function() {
                    assertRotatedNoUnlock("cloudWizard", cloudWizard, unlockBefore, out)
                    requestShot("cloudWizard-stay-portrait-90", function() {
                        cloudWizard.close()
                        collectedProblems = out
                        ready = true
                    })
                })
            }
        }
    }
}

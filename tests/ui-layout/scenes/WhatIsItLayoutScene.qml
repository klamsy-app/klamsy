import QtQuick
import QtQuick.Controls
import "../../../qml"

// "What is it?" sheet: list fills most of the sheet; screenshots at 0/90/270.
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

    Component.onCompleted: {
        if (typeof systemBarsInsets !== "undefined" && systemBarsInsets) {
            systemBarsInsets.top = 24
            systemBarsInsets.bottom = 48
            systemBarsInsets.left = 0
            systemBarsInsets.right = 0
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    AnnotationEditorDialog {
        id: editor
        parent: frame
        objectName: "annotationEditorDialog"
        names: ({
            1: "cat", 2: "dog", 3: "bird", 4: "car", 5: "cup",
            6: "boat", 7: "bus", 8: "train", 9: "truck", 10: "bike"
        })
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
        return null
    }

    function requestShot(name, done) {
        if (!shotDir || shotDir.length === 0) {
            if (done)
                Qt.callLater(done)
            return
        }
        shotDelay.pendingName = name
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

    function problems() {
        if (!ready)
            return ["WhatIsItLayout checks not finished"]
        return collectedProblems
    }

    function checkLayout(rot, out) {
        const list = findNamed(editor, "classListView")
        const col = findNamed(editor, "annotationEditorColumn")
        const panel = findNamed(editor, "annotationEditorVisualBox")
        if (!list) {
            out.push("what-is-it @" + rot + ": classListView missing")
            return
        }
        if (!panel) {
            out.push("what-is-it @" + rot + ": visual box missing")
            return
        }
        const sheetH = panel.height
        const listH = list.height
        if (sheetH <= 0) {
            out.push("what-is-it @" + rot + ": sheet height 0")
            return
        }
        if (listH < sheetH * 0.60 - 1)
            out.push("what-is-it @" + rot + ": list height " + Math.round(listH)
                     + " < 60% of sheet " + Math.round(sheetH))
        if (editor.portraitSheetHeight > frame.height * 0.70 + 1 && rot === 0)
            out.push("what-is-it @0: sheet taller than 70% of screen")
        const del = findNamed(editor, "annotationEditorDelete")
        if (!del)
            out.push("what-is-it @" + rot + ": Delete control missing")
        const saveBtn = findNamed(editor, "annotationEditorSave")
        if (saveBtn && saveBtn.visible)
            out.push("what-is-it @" + rot + ": Save button must not be shown")
    }

    Timer {
        id: stepTimer
        interval: 80
        running: true
        repeat: true
        property var out: []
        property int rotIndex: 0
        property var rotations: [0, 90, 270]
        property int phase: 0

        onTriggered: {
            if (ready)
                return
            const rot = rotations[rotIndex]
            if (phase === 0) {
                editor.close()
                deviceOrientation.rotation = rot
                phase = 1
                return
            }
            if (phase === 1) {
                editor.open()
                phase = 2
                stepTimer.interval = 280
                return
            }
            if (phase === 2) {
                checkLayout(rot, out)
                requestShot("what-is-it-" + rot, function() {
                    editor.close()
                    rotIndex += 1
                    phase = 0
                    stepTimer.interval = 80
                    if (rotIndex >= rotations.length) {
                        collectedProblems = out
                        ready = true
                        stepTimer.repeat = false
                    }
                })
                phase = 3
                return
            }
        }
    }
}

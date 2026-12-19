import QtQuick
import QtQuick.Controls
import "../../../qml"

// "What is it?" class list: yellow bracket frame must leave inner padding before the rows.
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

    Rectangle {
        anchors.fill: parent
        color: Theme.background
    }

    AnnotationEditorDialog {
        id: editor
        parent: frame
        objectName: "annotationEditorDialog"
        names: ({
            1: "cat",
            2: "dog",
            3: "bird",
            4: "car",
            5: "cup"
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
            return ["ClassListPadding checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 120
        running: true
        repeat: false
        onTriggered: {
            editor.open()
            Qt.callLater(function() {
                const out = []
                if (!(editor.opened || editor.visible))
                    out.push("annotation editor not open")
                const list = findNamed(editor, "classListView")
                if (!list) {
                    out.push("classListView missing")
                } else {
                    // ListView margins inset the rows from the yellow Frame border.
                    if (!(list.anchors && list.anchors.leftMargin >= Theme.space2 - 0.5))
                        out.push("class list left margin < Theme.space2")
                    else {
                        let listFrame = list.parent
                        for (let i = 0; i < 4 && listFrame; ++i) {
                            if (listFrame.background && listFrame.background.border)
                                break
                            listFrame = listFrame.parent
                        }
                        if (listFrame && listFrame.background) {
                            const listPos = list.mapToItem(listFrame, 0, 0)
                            if (listPos.x < Theme.space2 - 1)
                                out.push("list rows overlap frame padding (x="
                                         + Math.round(listPos.x) + ")")
                        }
                    }
                }
                collectedProblems = out
                requestShot("class-list-padding-0", function() {
                    ready = true
                })
            })
        }
    }
}

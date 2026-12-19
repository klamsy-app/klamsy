import QtQuick
import QtQuick.Controls
import "../../../qml"
import "../../../qml/components/LetterIndex.js" as LetterIndex

// Letter-set helper + turned "What is it?" strip: mixed scripts, tap scrolls the list.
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
        if (typeof deviceOrientation !== "undefined" && deviceOrientation)
            deviceOrientation.rotation = 90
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
            1: "apple",
            2: "Banana",
            3: "cat",
            4: "Dog",
            5: "ёлка",
            6: "яблоко",
            7: "zebra",
            8: "42-tool",
            9: "apple pie",
            10: "bus",
            11: "car",
            12: "desk",
            13: "eel",
            14: "fan",
            15: "goat",
            16: "hat",
            17: "ink",
            18: "jar",
            19: "kite",
            20: "lamp"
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

    function problems() {
        if (!ready)
            return ["LetterIndex checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 80
        running: true
        repeat: false
        onTriggered: {
            const out = []

            const mixed = [
                "apple", "Banana", "cat", "42-tool", "ёлка", "яблоко", "apple pie", "zebra"
            ]
            const letters = LetterIndex.letterSet(mixed)
            const expected = ["A", "B", "C", "#", "Ё", "Я", "Z"]
            if (JSON.stringify(letters) !== JSON.stringify(expected))
                out.push("letterSet mixed got " + JSON.stringify(letters)
                         + " expected " + JSON.stringify(expected))

            const fromNames = LetterIndex.letterSetFromNames({
                3: "cat", 1: "apple", 2: "Banana", 9: "apple pie", 8: "42-tool"
            })
            // Same code-unit order as ClassListModel (Banana before apple): 42-tool, Banana, apple…
            if (JSON.stringify(fromNames) !== JSON.stringify(["#", "B", "A", "C"]))
                out.push("letterSetFromNames got " + JSON.stringify(fromNames))

            if (LetterIndex.firstIndexForLetter(mixed, "A") !== 0)
                out.push("firstIndex A expected 0")
            if (LetterIndex.firstIndexForLetter(mixed, "Z") !== 7)
                out.push("firstIndex Z expected 7")
            if (LetterIndex.firstIndexForLetter(mixed, "#") !== 3)
                out.push("firstIndex # expected 3")
            if (LetterIndex.letterKey("dog") !== "D")
                out.push("letterKey dog")
            if (LetterIndex.letterKey("Яблоко") !== "Я")
                out.push("letterKey Cyrillic")

            editor.open()
            Qt.callLater(function() {
                Qt.callLater(function() {
                    if (!editor.useTurnedLayout)
                        out.push("editor should use turned layout at rot 90")
                    if (editor.showClassSearch)
                        out.push("turned layout must hide search")
                    if (!editor.showLetterIndex)
                        out.push("long list should show letter strip when turned"
                                 + " (laidPanelH=" + editor.laidPanelH
                                 + " classCount=" + editor.classCount + ")")
                    const strip = findNamed(editor, "annotationEditorLetterStrip")
                              || findNamed(frame, "annotationEditorLetterStrip")
                    if (!strip)
                        out.push("letter strip object missing")
                    else if (!strip.visible)
                        out.push("letter strip not visible (showLetterIndex="
                                 + editor.showLetterIndex + ")")
                    if (strip && strip.visible) {
                        const view = editor.classListView ? editor.classListView.listView : null
                        const zIdx = LetterIndex.firstIndexForLetter(editor.sortedClassNames, "Z")
                        if (zIdx < 0)
                            out.push("Z missing in sorted names")
                        else if (!view) {
                            out.push("class list view missing")
                        } else {
                            const yBefore = view.contentY
                            editor.jumpToLetter("Z")
                            jumpCheck.view = view
                            jumpCheck.zIdx = zIdx
                            jumpCheck.yBefore = yBefore
                            jumpCheck.out = out
                            jumpCheck.ticks = 0
                            jumpCheck.start()
                            return
                        }
                    }
                    finishFewClass(out)
                })
            })
        }
    }

    function finishFewClass(out) {
        editor.close()
        editor.names = ({ 1: "cat", 2: "dog", 3: "bird" })
        editor.open()
        Qt.callLater(function() {
            if (editor.showLetterIndex)
                out.push("few classes must not show letter strip")
            if (editor.showClassSearch)
                out.push("few classes must not show search when turned")
            editor.close()
            collectedProblems = out
            ready = true
        })
    }

    Timer {
        id: jumpCheck
        interval: 40
        repeat: true
        property var view: null
        property int zIdx: -1
        property real yBefore: 0
        property var out: []
        property int ticks: 0
        onTriggered: {
            ticks += 1
            if (!view) {
                stop()
                finishFewClass(out)
                return
            }
            if (typeof view.forceLayout === "function")
                view.forceLayout()
            const top = (typeof view.indexAt === "function")
                        ? view.indexAt(10, view.contentY + 10) : -1
            const bottom = (typeof view.indexAt === "function")
                           ? view.indexAt(10, view.contentY + Math.max(20, view.height - 10)) : -1
            const scrolled = view.contentY > yBefore + 1
            // Near the end, Beginning may stop at max contentY with Z visible but not at y=0.
            const inView = top >= 0 && bottom >= 0 && zIdx >= top && zIdx <= bottom
            const placed = inView || (scrolled && top >= 0 && zIdx >= top)
            if (placed || ticks > 15) {
                stop()
                if (editor.highlightedLetter !== "Z")
                    out.push("highlightedLetter not Z")
                if (!placed)
                    out.push("tap Z did not bring row into view (top=" + top
                             + " bottom=" + bottom + " zIdx=" + zIdx
                             + " contentY=" + view.contentY + ")")
                finishFewClass(out)
            }
        }
    }
}

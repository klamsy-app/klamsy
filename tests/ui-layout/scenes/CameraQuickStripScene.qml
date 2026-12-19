import QtQuick
import QtQuick.Controls
import "../../../qml"

// Camera quick strip: flash / timer / quality / grid cycle; ratio opens the pill; close closes.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    // Stand-in FlashControl API the strip drives.
    QtObject {
        id: flashStub
        property bool flashSupported: true
        property bool activeMode: false
        property string mode: "off"
        property url iconSource: "qrc:/icons/material/flash_off.svg"
        function next() {
            if (mode === "off") {
                mode = "auto"
                iconSource = "qrc:/icons/material/flash_auto.svg"
                activeMode = true
            } else if (mode === "auto") {
                mode = "on"
                iconSource = "qrc:/icons/material/flash_on.svg"
                activeMode = true
            } else {
                mode = "off"
                iconSource = "qrc:/icons/material/flash_off.svg"
                activeMode = false
            }
        }
    }

    property bool ratioRequested: false

    CameraQuickStrip {
        id: strip
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        anchors.margins: 12
        height: 56
        flashControl: flashStub
        onRequestRatioPill: frame.ratioRequested = true
    }

    Timer {
        interval: 50
        running: true
        repeat: false
        onTriggered: {
            const out = []

            strip.gridEnabled = false
            strip.cycleGrid()
            if (!strip.gridEnabled)
                out.push("grid did not enable")
            strip.cycleGrid()
            if (strip.gridEnabled)
                out.push("grid did not disable")

            strip.timerSeconds = 0
            if (strip.timerLabel() !== "Timer: Off")
                out.push("expected Timer: Off, got " + strip.timerLabel())
            strip.cycleTimer()
            if (strip.timerSeconds !== 3 || strip.timerLabel() !== "Timer: 3 s")
                out.push("expected Timer: 3 s / 3, got " + strip.timerLabel()
                         + " / " + strip.timerSeconds)
            strip.cycleTimer()
            if (strip.timerSeconds !== 10 || strip.timerLabel() !== "Timer: 10 s")
                out.push("expected Timer: 10 s / 10, got " + strip.timerLabel()
                         + " / " + strip.timerSeconds)
            strip.cycleTimer()
            if (strip.timerSeconds !== 0 || strip.timerLabel() !== "Timer: Off")
                out.push("expected Timer: Off after cycle, got " + strip.timerLabel()
                         + " / " + strip.timerSeconds)

            strip.quality = "High"
            strip.cycleQuality()
            if (strip.quality !== "Medium")
                out.push("expected Medium after quality cycle, got " + strip.quality)
            strip.cycleQuality()
            if (strip.quality !== "Low")
                out.push("expected Low after quality cycle, got " + strip.quality)
            strip.cycleQuality()
            if (strip.quality !== "High")
                out.push("expected High after quality cycle, got " + strip.quality)

            flashStub.mode = "off"
            flashStub.activeMode = false
            flashStub.next()
            if (flashStub.mode !== "auto")
                out.push("flash did not cycle to auto")
            flashStub.next()
            if (flashStub.mode !== "on")
                out.push("flash did not cycle to on")
            flashStub.next()
            if (flashStub.mode !== "off")
                out.push("flash did not cycle to off")

            frame.ratioRequested = false
            strip.openStrip()
            if (!strip.open)
                out.push("openStrip did not open")
            // Simulate ratio tap
            strip.requestRatioPill()
            if (!frame.ratioRequested)
                out.push("ratio did not request the pill")

            strip.closeStrip()
            if (strip.open)
                out.push("closeStrip did not close")

            // objectNames present while open — flash stays listed even without support
            strip.openStrip()
            const names = ["cameraQuickStrip", "quickFlash", "quickTimer", "quickRatio",
                           "quickQuality", "quickGrid", "quickClose"]
            for (let i = 0; i < names.length; ++i) {
                const found = findNamed(strip, names[i])
                if (!found)
                    out.push("missing objectName " + names[i])
            }
            flashStub.flashSupported = false
            const flashItem = findNamed(strip, "quickFlash")
            if (!flashItem)
                out.push("quickFlash missing when flash unsupported")
            else if (!flashItem.visible)
                out.push("quickFlash must stay visible when flash unsupported")

            collectedProblems = out
            ready = true
        }
    }

    function findNamed(node, name) {
        if (!node)
            return null
        if (node.objectName === name)
            return node
        const kids = node.children
        if (!kids)
            return null
        for (let i = 0; i < kids.length; ++i) {
            const found = findNamed(kids[i], name)
            if (found)
                return found
        }
        return null
    }

    function problems() {
        if (!ready)
            return ["CameraQuickStrip checks not finished"]
        return collectedProblems
    }
}

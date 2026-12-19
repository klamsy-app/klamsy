import QtQuick
import QtQuick.Controls
import "../../../qml"

// Tour: first show, Skip marks seen, Replay resets, missing target skips its step,
// and the previous Tour/bearTourSeen key is honoured once.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    // Targets the tour looks for
    Item {
        objectName: "cameraShutter"
        x: 100; y: 700; width: 84; height: 84
        visible: true
    }
    Item {
        objectName: "cameraMediaStage"
        x: 0; y: 96; width: 390; height: 560
    }
    Item {
        objectName: "cameraPackChip"
        x: 120; y: 40; width: 160; height: 40
        visible: true
    }
    Item {
        objectName: "cameraMoreButton"
        x: 330; y: 700; width: 40; height: 40
    }
    // photoFoundTitle intentionally missing → oops step should be skipped

    MascotTour {
        id: tour
        anchors.fill: parent
        host: frame
    }

    Timer {
        interval: 50
        running: true
        repeat: false
        onTriggered: {
            const out = []
            // Fresh settings category may still have a prior run in this process — force unseen.
            tour.legacyBearTourSeen = false
            tour.mascotTourSeen = false
            tour.startIfNeeded()
            if (!tour.running)
                out.push("tour did not start on first launch")
            if (tour.stepIndex !== 0)
                out.push("expected hello step 0, got " + tour.stepIndex)

            tour.skip()
            if (tour.running)
                out.push("Skip left the tour running")
            if (!tour.mascotTourSeen)
                out.push("Skip did not mark the tour seen")

            tour.startIfNeeded()
            if (tour.running)
                out.push("tour restarted after seen")

            tour.replay()
            if (!tour.running)
                out.push("Replay did not start the tour")

            // Advance past hello; camera shutter exists → step 1
            tour.next()
            if (tour.stepIndex !== 1)
                out.push("expected camera step 1 after Next, got " + tour.stepIndex)

            // Card must sit above the shutter (lower-half target), not cover it.
            const shutter = tour.findByObjectName(frame, "cameraShutter")
            tour.layoutCard()
            if (!shutter) {
                out.push("cameraShutter target missing in scene")
            } else {
                const cardBottom = tour.cardLaidY + tour.cardLaidH
                if (cardBottom > shutter.y - Theme.space6 + 0.5)
                    out.push("tour card overlaps shutter (card bottom "
                             + Math.round(cardBottom) + " shutter y " + Math.round(shutter.y) + ")")
            }
            if (!tour.hasHighlight)
                out.push("camera step should highlight the shutter")

            // From drawing (2) Next should skip missing photoFoundTitle (3) → backpack (4)
            tour.stepIndex = 2
            tour.next()
            // next() calls advanceToVisibleStep(3); 3 missing → 4
            if (tour.stepIndex !== 4)
                out.push("missing target did not skip to backpack (4), got " + tour.stepIndex)

            // Legacy key: mascotTourSeen false + bearTourSeen true → do not start.
            tour.skip()
            tour.mascotTourSeen = false
            tour.legacyBearTourSeen = true
            tour.startIfNeeded()
            if (tour.running)
                out.push("legacy bearTourSeen did not suppress the tour")
            if (!tour.mascotTourSeen)
                out.push("legacy bearTourSeen did not migrate to mascotTourSeen")

            // Leave keys clean for other cases in this process.
            tour.legacyBearTourSeen = false

            collectedProblems = out
            ready = true
        }
    }

    function problems() {
        if (!ready)
            return ["MascotTour checks not finished"]
        return collectedProblems
    }
}

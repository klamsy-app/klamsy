import QtQuick
import "../../../qml/camera/cameraframe.js" as CameraFrame

// cameraframe.js: viewfinder / photo placement for every ratio in portrait and landscape,
// plus frameRectForImage for all four image×screen orientation combinations.
Item {
    id: frame
    width: 412
    height: 640
    property bool ready: false
    property var collectedProblems: []

    function nearly(a, b) {
        return Math.abs(a - b) <= 0.51
    }

    function checkRect(label, got, x, y, w, h, out) {
        if (!got) {
            out.push(label + " returned null/undefined")
            return
        }
        if (!nearly(got.x, x) || !nearly(got.y, y)
                || !nearly(got.width, w) || !nearly(got.height, h)) {
            out.push(label + " got "
                     + Math.round(got.x) + "," + Math.round(got.y) + " "
                     + Math.round(got.width) + "x" + Math.round(got.height)
                     + " expected "
                     + Math.round(x) + "," + Math.round(y) + " "
                     + Math.round(w) + "x" + Math.round(h))
        }
    }

    function problems() {
        if (!ready)
            return ["CameraFrame checks not finished"]
        return collectedProblems
    }

    Component.onCompleted: {
        const out = []

        // Portrait 390×844, viewStart 88
        const pw = 390
        const ph = 844
        const pStart = 88
        checkRect("portrait 4:3", CameraFrame.frameRect("4:3", pw, ph, pStart, false),
                  0, 88, 390, 390 * 4 / 3, out)
        checkRect("portrait 16:9", CameraFrame.frameRect("16:9", pw, ph, pStart, false),
                  0, 88, 390, 390 * 16 / 9, out)
        checkRect("portrait 1:1", CameraFrame.frameRect("1:1", pw, ph, pStart, false),
                  0, 88 + 390 * (4 / 3 - 1) / 2, 390, 390, out)
        checkRect("portrait Full", CameraFrame.frameRect("full", pw, ph, pStart, false),
                  0, 0, 390, 844, out)

        // Landscape 844×390, viewStart 64
        const lw = 844
        const lh = 390
        const lStart = 64
        checkRect("landscape 4:3", CameraFrame.frameRect("4:3", lw, lh, lStart, true),
                  64, 0, 390 * 4 / 3, 390, out)
        checkRect("landscape 16:9", CameraFrame.frameRect("16:9", lw, lh, lStart, true),
                  64, 0, 390 * 16 / 9, 390, out)
        checkRect("landscape 1:1", CameraFrame.frameRect("1:1", lw, lh, lStart, true),
                  64 + 390 * (4 / 3 - 1) / 2, 0, 390, 390, out)
        checkRect("landscape Full", CameraFrame.frameRect("full", lw, lh, lStart, true),
                  0, 0, 844, 390, out)

        // Clamp: 16:9 portrait when the long side is too short for the full length.
        const shortH = 400
        const clamped = CameraFrame.frameRect("16:9", pw, shortH, pStart, false)
        const available = shortH - pStart
        checkRect("portrait 16:9 clamped", clamped, 0, pStart, pw, available, out)

        // Cycle helper used by the menu / chip
        if (CameraFrame.nextRatio("4:3") !== "16:9")
            out.push("nextRatio 4:3 → " + CameraFrame.nextRatio("4:3"))
        if (CameraFrame.nextRatio("16:9") !== "1:1")
            out.push("nextRatio 16:9 → " + CameraFrame.nextRatio("16:9"))
        if (CameraFrame.nextRatio("1:1") !== "full")
            out.push("nextRatio 1:1 → " + CameraFrame.nextRatio("1:1"))
        if (CameraFrame.nextRatio("full") !== "4:3")
            out.push("nextRatio full → " + CameraFrame.nextRatio("full"))

        // frameRectForImage — four orientation combinations (9:16 and 16:9 sources).
        const portraitImgW = 1080
        const portraitImgH = 1920 // 9:16
        const landscapeImgW = 1920
        const landscapeImgH = 1080 // 16:9

        // 1) Portrait image on portrait screen: full short side, start at viewStart (16:9 named).
        checkRect("img portrait / screen portrait",
                  CameraFrame.frameRectForImage(portraitImgW, portraitImgH, pw, ph, pStart, false),
                  0, pStart, pw, pw * 16 / 9, out)

        // 2) Landscape image on landscape screen: full short side, start at viewStart.
        checkRect("img landscape / screen landscape",
                  CameraFrame.frameRectForImage(landscapeImgW, landscapeImgH, lw, lh, lStart, true),
                  lStart, 0, lh * 16 / 9, lh, out)

        // 3) Portrait image on landscape screen: full height, width = height * aspect, left at viewStart.
        const crossPL = CameraFrame.frameRectForImage(portraitImgW, portraitImgH, lw, lh, lStart, true)
        const expectW = lh * (portraitImgW / portraitImgH)
        checkRect("img portrait / screen landscape", crossPL,
                  lStart, (lh - lh) / 2, expectW, lh, out)
        if (crossPL.width > lh) // must not blow up to a landscape frame
            out.push("portrait-on-landscape width should stay portrait-thin, got " + crossPL.width)

        // 4) Landscape image on portrait screen: full width, top at viewStart.
        checkRect("img landscape / screen portrait",
                  CameraFrame.frameRectForImage(landscapeImgW, landscapeImgH, pw, ph, pStart, false),
                  0, pStart, pw, pw / (landscapeImgW / landscapeImgH), out)

        collectedProblems = out
        ready = true
    }
}

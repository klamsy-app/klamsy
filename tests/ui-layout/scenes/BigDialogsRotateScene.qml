import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"

// Offscreen review of Settings / class editor / Photo info at 390×844. C++ saves PNGs via
// QQuickWindow::grabWindow (popups are not in the item tree for grabToImage).
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []
    property string shotDir: ""
    // Handshake with C++: set pendingShot, wait until shotCaptured flips true.
    property string pendingShot: ""
    property bool shotCaptured: false
    property bool captureReady: false

    readonly property var rotations: [0, 90, 180, 270]
    // Real phone system bars at density 2.8125 (≈31 dp status, ≈48 dp nav).
    readonly property int insetTop: 88
    readonly property int insetBottom: 135

    Component.onCompleted: {
        if (typeof systemBarsInsets !== "undefined" && systemBarsInsets) {
            systemBarsInsets.top = insetTop
            systemBarsInsets.bottom = insetBottom
            systemBarsInsets.left = 0
            systemBarsInsets.right = 0
        }
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    Button {
        id: infoButton
        objectName: "photoInfoButton"
        anchors.horizontalCenter: parent.horizontalCenter
        anchors.bottom: parent.bottom
        anchors.bottomMargin: frame.insetBottom + Theme.space2
        width: 64
        height: 48
        text: "i"
    }

    PhotoInfoSheet {
        id: photoInfoSheet
        parent: frame
        objectName: "photoInfoSheet"
        anchorMode: "corner"
    }

    SettingsPage {
        id: settingsDialog
        parent: frame
        objectName: "settingsDialog"
    }

    PackEditDialog {
        id: classEditor
        parent: frame
        objectName: "classEditorDialog"
    }

    function assertInWindow(name, rot, rect, out) {
        const tol = 3
        const pad = Theme.space2
        if (!rect || rect.width <= 0 || rect.height <= 0) {
            out.push(name + " @" + rot + ": empty visual rect")
            return
        }
        if (rect.x < -tol || rect.y < -tol
                || rect.x + rect.width > frame.width + tol
                || rect.y + rect.height > frame.height + tol)
            out.push(name + " @" + rot + ": outside window "
                     + Math.round(rect.x) + "," + Math.round(rect.y) + " "
                     + Math.round(rect.width) + "x" + Math.round(rect.height))
        if (rect.y + tol < frame.insetTop)
            out.push(name + " @" + rot + ": overlaps status bar y=" + Math.round(rect.y))
        if (rect.y + rect.height > frame.height - frame.insetBottom + tol)
            out.push(name + " @" + rot + ": overlaps navigation bar")
        // Portrait bottom sheets are full-bleed; turned sheets must clear the side pad.
        // Settings is a page over the whole window, so it has no side margin to keep
        if ((rot === 90 || rot === 270) && name.indexOf("settings") !== 0) {
            if (rect.x + tol < pad)
                out.push(name + " @" + rot + ": overlaps left edge x=" + Math.round(rect.x))
            if (rect.x + rect.width > frame.width - pad + tol)
                out.push(name + " @" + rot + ": overlaps right edge")
        }
    }

    function assertUnrotatedPanelInHost(name, rot, sheet, out) {
        if (rot !== 90 && rot !== 270)
            return
        if (!sheet || typeof sheet.laidPanelW !== "number")
            return
        const cx = sheet.laidBoxX + sheet.laidBoxW * 0.5
        const cy = sheet.laidBoxY + sheet.laidBoxH * 0.5
        const px = cx - sheet.laidPanelW * 0.5
        const py = cy - sheet.laidPanelH * 0.5
        const pad = Theme.space2
        const left = pad
        const top = frame.insetTop + pad
        const right = frame.width - pad
        const bottom = frame.height - frame.insetBottom - pad
        if (px < left - 2 || py < top - 2
                || px + sheet.laidPanelW > right + 2
                || py + sheet.laidPanelH > bottom + 2)
            out.push(name + " @" + rot + ": unrotated panel outside safe area "
                     + Math.round(px) + "," + Math.round(py) + " "
                     + Math.round(sheet.laidPanelW) + "x" + Math.round(sheet.laidPanelH))
    }

    function mappedRect(item, host) {
        if (!item || !host)
            return null
        const c1 = item.mapToItem(host, 0, 0)
        const c2 = item.mapToItem(host, item.width, 0)
        const c3 = item.mapToItem(host, 0, item.height)
        const c4 = item.mapToItem(host, item.width, item.height)
        const minX = Math.min(c1.x, c2.x, c3.x, c4.x)
        const maxX = Math.max(c1.x, c2.x, c3.x, c4.x)
        const minY = Math.min(c1.y, c2.y, c3.y, c4.y)
        const maxY = Math.max(c1.y, c2.y, c3.y, c4.y)
        return Qt.rect(minX, minY, maxX - minX, maxY - minY)
    }

    function assertPanelGeometry(name, rot, panel, visual, out, turned) {
        if (!panel) {
            out.push(name + " @" + rot + ": panel missing")
            return
        }
        // Prefer the layout box (pre-rotation AABB). Mapping a rotated Item's corners through
        // the scene graph can disagree with the laid box by a few dp around transforms.
        if (visual)
            assertInWindow(name + "-panel", rot, visual, out)
        if (turned && panel.clip !== true)
            out.push(name + " @" + rot + ": turned panel is not clipped")
        if (!visual)
            return
        const kids = panel.children
        if (!kids)
            return
        const tol = 5
        for (let i = 0; i < kids.length; ++i) {
            const item = kids[i]
            if (!item || !item.visible || item.opacity < 0.01)
                continue
            const typeName = String(item)
            if (typeName.indexOf("Flickable") >= 0 || typeName.indexOf("ScrollView") >= 0)
                continue
            if (typeName.indexOf("Rectangle") >= 0 && item.anchors && item.width >= panel.width - 1)
                continue // panel background fill
            if (!(item.width > 0 && item.height > 0))
                continue
            // Compare in panel-local coordinates so rotation does not inflate the AABB.
            if (item.x < -tol || item.y < -tol
                    || item.x + item.width > panel.width + tol
                    || item.y + item.height > panel.height + tol)
                out.push(name + " @" + rot + ": chrome child outside panel ("
                         + (item.objectName || typeName) + ")")
        }
    }

    function assertChipsClearOfScrollBar(out) {
        const flow = classEditor.contentItem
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
        }
        const chips = []
        const bars = []
        findNamed(classEditor, "packEditClassChip", chips)
        findNamed(classEditor, "packEditScrollBar", bars)
        if (bars.length === 0)
            return
        const bar = bars[0]
        if (!bar.visible)
            return
        const barR = mappedRect(bar, frame)
        for (let i = 0; i < chips.length; ++i) {
            const chip = chips[i]
            if (!chip.visible)
                continue
            const c = mappedRect(chip, frame)
            if (!c || !barR)
                continue
            const overlapX = Math.min(c.x + c.width, barR.x + barR.width) - Math.max(c.x, barR.x)
            const overlapY = Math.min(c.y + c.height, barR.y + barR.height) - Math.max(c.y, barR.y)
            if (overlapX > 1 && overlapY > 1)
                out.push("class chip overlaps scrollbar: " + (chip.children[0] ? chip.children[0].text : "?"))
        }
    }

    function requestShot(name, rot, done) {
        if (!shotDir || shotDir.length === 0) {
            if (done)
                Qt.callLater(done)
            return
        }
        // Wait for Popup enter opacity (160 ms) so grabWindow is not an empty frame.
        shotDelay.pendingName = name + "-" + rot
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
        photoInfoSheet.close()
        settingsDialog.close()
        classEditor.close()
    }

    function problems() {
        if (!ready)
            return ["BigDialogsRotate checks not finished"]
        return collectedProblems
    }

    Timer {
        id: stepTimer
        interval: 80
        running: true
        repeat: true
        property var out: []
        property int rotIndex: 0
        property int phase: 0
        // phases: 0 set rot, 1 photoInfo, 2 settings, 3 classEditor, 4 advance

        onTriggered: {
            if (ready)
                return
            const rot = frame.rotations[rotIndex]

            if (phase === 0) {
                closeAll()
                deviceOrientation.rotation = rot
                phase = 1
                return
            }
            if (phase === 1) {
                stepTimer.repeat = false
                photoInfoSheet.details = {
                    name: "IMG_20260304_134512.jpg",
                    width: 4032,
                    height: 3024,
                    bytes: 3200000,
                    lastModified: new Date(),
                    folder: "/storage/emulated/0/Pictures/Klamsy"
                }
                photoInfoSheet.objectCount = 3
                photoInfoSheet.packName = "Everyday objects (COCO)"
                photoInfoSheet.openFrom(infoButton)
                Qt.callLater(function() {
                    if (!(photoInfoSheet.opened || photoInfoSheet.visible))
                        photoInfoSheet.open()
                    if (photoInfoSheet.opened || photoInfoSheet.visible) {
                        if (rot !== 0 && typeof photoInfoSheet.layoutTurnedOverlay === "function")
                            photoInfoSheet.layoutTurnedOverlay()
                        assertInWindow("photoInfo", rot, photoInfoSheet.visualRect(), out)
                        assertUnrotatedPanelInHost("photoInfo", rot, photoInfoSheet, out)
                        function findPanel(item) {
                            if (!item)
                                return null
                            if (item.objectName === "kSheetRotatedPanel")
                                return item
                            const kids = item.children
                            if (kids) {
                                for (let i = 0; i < kids.length; ++i) {
                                    const f = findPanel(kids[i])
                                    if (f)
                                        return f
                                }
                            }
                            if (item.contentItem)
                                return findPanel(item.contentItem)
                            return null
                        }
                        const p = findPanel(photoInfoSheet)
                        if (p)
                            assertPanelGeometry("photoInfo", rot, p,
                                                photoInfoSheet.visualRect(), out, rot !== 0)
                    } else {
                        out.push("photoInfo @" + rot + ": not open")
                    }
                    requestShot("photoInfo", rot, function() {
                        photoInfoSheet.close()
                        // Settings only required at 0/90/270
                        phase = 2
                        stepTimer.repeat = true
                        stepTimer.start()
                    })
                })
                return
            }
            if (phase === 2) {
                stepTimer.repeat = false
                settingsDialog.open()
                Qt.callLater(function() {
                    if (settingsDialog.opened || settingsDialog.visible) {
                        if (rot !== 0 && typeof settingsDialog.layoutTurned === "function")
                            settingsDialog.layoutTurned()
                        if (typeof settingsDialog.visualRect === "function")
                            assertInWindow("settings", rot, settingsDialog.visualRect(), out)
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
                        const panel = findNamed(settingsDialog, "settingsRotatedPanel")
                        if (panel)
                            assertPanelGeometry("settings", rot, panel,
                                                settingsDialog.visualRect(), out, rot !== 0)
                    } else {
                        out.push("settings @" + rot + ": not open")
                    }
                    requestShot("settings", rot, function() {
                        settingsDialog.close()
                        phase = 3
                        stepTimer.repeat = true
                        stepTimer.start()
                    })
                })
                return
            }
            if (phase === 3) {
                // classEditor: portrait + one turned angle; skip 180/270 to keep the matrix small
                if (rot === 180 || rot === 270) {
                    rotIndex += 1
                    phase = 0
                    if (rotIndex >= frame.rotations.length) {
                        collectedProblems = out
                        ready = true
                    }
                    stepTimer.repeat = true
                    return
                }
                stepTimer.repeat = false
                classEditor.openFor("coco")
                Qt.callLater(function() {
                    if (classEditor.opened || classEditor.visible) {
                        if (rot !== 0 && typeof classEditor.layoutTurned === "function")
                            classEditor.layoutTurned()
                        if (typeof classEditor.visualRect === "function")
                            assertInWindow("classEditor", rot, classEditor.visualRect(), out)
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
                        const panel = findNamed(classEditor, "packEditRotatedPanel")
                        if (panel)
                            assertPanelGeometry("classEditor", rot, panel,
                                                classEditor.visualRect(), out, rot !== 0)
                        if (rot === 0)
                            assertChipsClearOfScrollBar(out)
                    } else {
                        out.push("classEditor @" + rot + ": not open")
                    }
                    requestShot("classEditor", rot, function() {
                        classEditor.close()
                        rotIndex += 1
                        phase = 0
                        if (rotIndex >= frame.rotations.length) {
                            collectedProblems = out
                            ready = true
                        } else {
                            stepTimer.repeat = true
                            stepTimer.start()
                        }
                    })
                })
                return
            }
        }
    }
}

import QtQuick
import QtQuick.Controls
import "../../../qml"

// Pack rows and radio labels must fit a 360 dp wide sheet (phone portrait width).
// Also: 3+ rows stay non-overlapping across mode toggles; only the active pack is ticked;
// indicators sit left of labels; Send is enabled from open when the active pack is ticked.
// Section labels "What to send" / "Where to send it"; each pack row is "<name> · N photos".
// "?" help buttons open a plain-text explanation dialog.
// Active pack row is first; "More below" hint when the pack list overflows.
// Configured destination rows start ticked; disabled Send shows a reason line.
Item {
    id: frame
    width: 360
    height: 640

    readonly property real sheetWidth: 360
    property bool ready: false
    property var collectedProblems: []

    function findNamed(item, name, out) {
        if (!item)
            return out
        if (item.objectName === name)
            out.push(item)
        // ListView: itemAtIndex(i); Repeater: itemAt(i). Never call ListView.itemAt with one arg.
        if (typeof item.count === "number") {
            if (typeof item.itemAtIndex === "function") {
                for (let i = 0; i < item.count; ++i)
                    findNamed(item.itemAtIndex(i), name, out)
            } else if (typeof item.itemAt === "function") {
                for (let i = 0; i < item.count; ++i)
                    findNamed(item.itemAt(i), name, out)
            }
        }
        const kids = item.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i)
                findNamed(kids[i], name, out)
        }
        if (item.contentItem)
            findNamed(item.contentItem, name, out)
        if (item.contentData) {
            for (let i = 0; i < item.contentData.length; ++i)
                findNamed(item.contentData[i], name, out)
        }
        if (item.header)
            findNamed(item.header, name, out)
        if (item.footer)
            findNamed(item.footer, name, out)
        return out
    }

    function absX(item) {
        let x = 0
        for (let p = item; p && p !== frame; p = p.parent)
            x += p.x
        return x
    }

    function rightEdge(item) {
        return absX(item) + item.width
    }

    function packListRoot() {
        const lists = []
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, "packList", lists)
        findNamed(sheet, "packList", lists)
        return lists.length > 0 ? lists[0] : null
    }

    function sendButton() {
        const found = []
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, "sendButton", found)
        findNamed(sheet, "sendButton", found)
        return found.length > 0 ? found[0] : null
    }

    function packRowsFromList() {
        const list = packListRoot()
        if (!list)
            return []
        const packs = []
        for (let i = 0; i < list.count; ++i) {
            const row = list.itemAtIndex(i)
            if (row && row.objectName === "packRow")
                packs.push(row)
        }
        return packs
    }

    function assertIndicatorLeftOfLabel(control, label, out, tag) {
        if (!control || !control.indicator || !label) {
            out.push(tag + ": missing control/indicator/label")
            return
        }
        const indRight = absX(control.indicator) + control.indicator.width
        const labX = absX(label)
        // The label starts at least 8 dp right of the indicator
        if (indRight + 8 > labX + 0.5)
            out.push(tag + ": label x " + Math.round(labX) + " is less than 8 dp right of indicator "
                     + Math.round(indRight))
    }

    function assertIndicatorsOk(out, tag) {
        const radios = []
        findNamed(sheet, "newChangedRadio", radios)
        findNamed(sheet, "openNowRadio", radios)
        if (typeof Overlay !== "undefined" && Overlay.overlay) {
            findNamed(Overlay.overlay, "newChangedRadio", radios)
            findNamed(Overlay.overlay, "openNowRadio", radios)
        }
        const seenRadios = []
        for (let i = 0; i < radios.length; ++i) {
            if (seenRadios.indexOf(radios[i]) >= 0)
                continue
            seenRadios.push(radios[i])
            const titles = []
            findNamed(radios[i], radios[i].objectName === "newChangedRadio"
                      ? "newChangedTitleLabel" : "openNowTitleLabel", titles)
            if (titles.length === 0)
                out.push(tag + ": " + radios[i].objectName + " title label missing")
            else
                assertIndicatorLeftOfLabel(radios[i], titles[0], out,
                                           tag + ":" + radios[i].objectName)
        }

        const packs = packRowsFromList()
        for (let i = 0; i < packs.length; ++i) {
            const names = []
            findNamed(packs[i], "packNameLabel", names)
            if (names.length === 0)
                out.push(tag + ": packNameLabel missing on " + packs[i].packId)
            else
                assertIndicatorLeftOfLabel(packs[i], names[0], out,
                                           tag + ":pack:" + packs[i].packId)
        }
    }

    function assertRowsOk(packs, out, tag) {
        if (packs.length < 3)
            out.push(tag + ": expected >= 3 pack rows, got " + packs.length)

        const ranges = []
        for (let i = 0; i < packs.length; ++i) {
            const row = packs[i]
            const y = row.y
            const h = Math.max(row.height, 1)
            ranges.push({ y: y, bottom: y + h, id: row.packId })
        }
        ranges.sort(function(a, b) { return a.y - b.y })
        for (let i = 1; i < ranges.length; ++i) {
            if (ranges[i].y < ranges[i - 1].bottom - 0.5)
                out.push(tag + ": pack rows overlap (" + ranges[i - 1].id
                         + " bottom " + Math.round(ranges[i - 1].bottom)
                         + " vs " + ranges[i].id + " y " + Math.round(ranges[i].y) + ")")
        }

        const list = packListRoot()
        if (list && packs.length >= 3) {
            // Every row reachable: either fits in the viewport or the list can scroll
            let maxBottom = 0
            for (let i = 0; i < ranges.length; ++i)
                maxBottom = Math.max(maxBottom, ranges[i].bottom)
            if (maxBottom > list.height + 1 && list.contentHeight < maxBottom - 1)
                out.push(tag + ": packList contentHeight too small for rows")
        }

        const active = packManager.activeId
        let activeSeen = false
        let tickedSendable = 0
        for (let i = 0; i < packs.length; ++i) {
            const row = packs[i]
            const owner = sheet.ownerForPack(row.packId)
            const sendableOwn = !!(row.setUp && owner)
            if (row.packId === active) {
                activeSeen = true
                if (i !== 0)
                    out.push(tag + ": active pack " + active + " should be first row, was index " + i)
            }
            if (sendableOwn) {
                if (!row.checked)
                    out.push(tag + ": sendable pack " + row.packId + " should be checked by default")
                else
                    tickedSendable += 1
            } else if (row.checked) {
                out.push(tag + ": non-sendable pack " + row.packId + " should be unticked")
            }
        }
        if (!activeSeen)
            out.push(tag + ": active pack row not found")
        if (tickedSendable < 1)
            out.push(tag + ": expected at least one sendable pack ticked by default")
    }

    function assertDisabledReasonVisible(out, tag, expectVisible) {
        const labels = []
        findNamed(sheet, "sendDisabledReasonLabel", labels)
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, "sendDisabledReasonLabel", labels)
        if (labels.length === 0) {
            out.push(tag + ": sendDisabledReasonLabel missing")
            return
        }
        const lab = labels[0]
        if (lab.visible !== expectVisible) {
            out.push(tag + ": sendDisabledReasonLabel.visible=" + lab.visible
                     + " expected " + expectVisible
                     + " (text=" + JSON.stringify(String(lab.text)) + ")")
            return
        }
        if (expectVisible) {
            if (lab.textFormat !== Text.PlainText)
                out.push(tag + ": sendDisabledReasonLabel not PlainText")
            if (String(lab.text).indexOf("Tick at least one model pack") < 0)
                out.push(tag + ": disabled reason missing tick prompt: "
                         + JSON.stringify(String(lab.text)))
        }
    }

    function checkMoreBelowHint(out, tag) {
        const list = packListRoot()
        if (!list) {
            out.push(tag + ": packList missing for more-below check")
            return
        }
        if (!(list.contentHeight > list.height + 1)) {
            out.push(tag + ": expected packList to overflow for more-below hint")
            return
        }
        const hints = []
        findNamed(sheet, "moreBelowHint", hints)
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, "moreBelowHint", hints)
        if (hints.length === 0 || !hints[0].visible)
            out.push(tag + ": moreBelowHint missing or not visible when list overflows")
        else if (String(hints[0].text).indexOf("More below") < 0)
            out.push(tag + ": moreBelowHint text wrong: " + JSON.stringify(hints[0].text))
    }

    function checkSectionLabels(out) {
        const what = []
        const where = []
        findNamed(sheet, "whatToSendLabel", what)
        findNamed(sheet, "whereToSendLabel", where)
        if (typeof Overlay !== "undefined" && Overlay.overlay) {
            findNamed(Overlay.overlay, "whatToSendLabel", what)
            findNamed(Overlay.overlay, "whereToSendLabel", where)
        }
        if (what.length === 0 || String(what[0].text).indexOf("What to send") < 0)
            out.push("whatToSendLabel missing or wrong text")
        if (where.length === 0 || String(where[0].text).indexOf("Where to send it") < 0)
            out.push("whereToSendLabel missing or wrong text")

        const packs = packRowsFromList()
        let sourceLabeled = 0
        for (let i = 0; i < packs.length; ++i) {
            const names = []
            findNamed(packs[i], "packNameLabel", names)
            if (names.length === 0)
                continue
            const t = String(names[0].text)
            if (t.indexOf("→ destination") >= 0 || t.indexOf("-> destination") >= 0)
                out.push("packNameLabel still uses '→ destination' on " + packs[i].packId)
            else if (t.indexOf(" · ") < 0 || t.indexOf("photos") < 0)
                out.push("packNameLabel missing '<name> · N photos' on " + packs[i].packId
                         + " (text=" + JSON.stringify(t) + ")")
            else
                sourceLabeled += 1
        }
        if (sourceLabeled < 3)
            out.push("expected ≥3 pack rows labeled as source packs, got " + sourceLabeled)
    }

    function findHelpDialog() {
        const found = []
        findNamed(sheet, "sendHelpDialog", found)
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, "sendHelpDialog", found)
        return found.length > 0 ? found[0] : null
    }

    function assertHelpOpens(out, buttonName, expectedSnippet) {
        const buttons = []
        findNamed(sheet, buttonName, buttons)
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, buttonName, buttons)
        if (buttons.length === 0) {
            out.push(buttonName + " missing")
            return
        }
        const btn = buttons[0]
        if (typeof btn.clicked === "function")
            btn.clicked()
        else if (btn.onClicked)
            btn.clicked()
        const dlg = findHelpDialog()
        if (!dlg || !dlg.visible) {
            out.push(buttonName + " did not open sendHelpDialog")
            return
        }
        const bodies = []
        findNamed(dlg, "sendHelpBody", bodies)
        if (bodies.length === 0) {
            out.push(buttonName + ": sendHelpBody missing")
            return
        }
        const body = bodies[0]
        if (body.textFormat !== Text.PlainText)
            out.push(buttonName + ": help body textFormat is not PlainText")
        if (String(body.text).indexOf(expectedSnippet) < 0)
            out.push(buttonName + ": help text missing " + JSON.stringify(expectedSnippet)
                     + " (got " + JSON.stringify(String(body.text).slice(0, 80)) + ")")
        if (typeof dlg.close === "function")
            dlg.close()
    }

    function checkHelpButtons(out) {
        assertHelpOpens(out, "whatToSendHelpButton", "New and changed")
        assertHelpOpens(out, "whereToSendHelpButton", "None")
        const packs = packRowsFromList()
        if (packs.length === 0) {
            out.push("no pack rows for packRowHelpButton")
            return
        }
        const rowHelps = []
        findNamed(packs[0], "packRowHelpButton", rowHelps)
        if (rowHelps.length === 0) {
            out.push("packRowHelpButton missing on first pack row")
            return
        }
        if (typeof rowHelps[0].clicked === "function")
            rowHelps[0].clicked()
        const dlg = findHelpDialog()
        if (!dlg || !dlg.visible) {
            out.push("packRowHelpButton did not open sendHelpDialog")
            return
        }
        const bodies = []
        findNamed(dlg, "sendHelpBody", bodies)
        if (bodies.length === 0 || bodies[0].textFormat !== Text.PlainText)
            out.push("pack row help body missing or not PlainText")
        else if (String(bodies[0].text).indexOf("this send only") < 0)
            out.push("pack row help missing 'this send only'")
        if (dlg && typeof dlg.close === "function")
            dlg.close()
    }

    function checkFitAndBreakdown(out) {
        checkSectionLabels(out)

        const labels = []
        findNamed(sheet, "packNameLabel", labels)
        findNamed(sheet, "packDetailLabel", labels)
        findNamed(sheet, "breakdownLabel", labels)
        if (typeof Overlay !== "undefined" && Overlay.overlay) {
            findNamed(Overlay.overlay, "packNameLabel", labels)
            findNamed(Overlay.overlay, "packDetailLabel", labels)
            findNamed(Overlay.overlay, "breakdownLabel", labels)
            findNamed(Overlay.overlay, "newChangedRadio", labels)
            findNamed(Overlay.overlay, "openNowRadio", labels)
        }
        findNamed(sheet, "newChangedRadio", labels)
        findNamed(sheet, "openNowRadio", labels)

        const seen = []
        for (let i = 0; i < labels.length; ++i) {
            if (seen.indexOf(labels[i]) >= 0)
                continue
            seen.push(labels[i])
        }
        if (seen.length === 0)
            out.push("no pack/radio labels found in SendSheet")

        const maxRight = sheetWidth + 1
        for (let i = 0; i < seen.length; ++i) {
            const lab = seen[i]
            if (!lab.visible)
                continue
            const edge = rightEdge(lab)
            if (edge > maxRight)
                out.push(lab.objectName + " right edge " + Math.round(edge)
                         + " exceeds " + sheetWidth + " dp")
            if (lab.contentWidth !== undefined && lab.width + 0.5 < lab.contentWidth
                    && lab.wrapMode === Text.NoWrap)
                out.push(lab.objectName + " overflows without wrap (contentWidth "
                         + Math.round(lab.contentWidth) + " > width " + Math.round(lab.width) + ")")
        }

        // Per-pack destination dropdown (Roboflow / None); default = own destination.
        const combos = []
        findNamed(sheet, "packDestinationCombo", combos)
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, "packDestinationCombo", combos)
        const seenCombos = []
        for (let i = 0; i < combos.length; ++i) {
            if (seenCombos.indexOf(combos[i]) >= 0)
                continue
            seenCombos.push(combos[i])
        }
        if (seenCombos.length < 3)
            out.push("expected packDestinationCombo on each pack row, got " + seenCombos.length)
        let sawRoboflow = false
        let sawNotSetUp = false
        for (let i = 0; i < seenCombos.length; ++i) {
            const combo = seenCombos[i]
            const edge = rightEdge(combo)
            if (edge > maxRight)
                out.push("packDestinationCombo right edge " + Math.round(edge)
                         + " exceeds " + sheetWidth + " dp")
            const t = String(combo.displayText || (combo.model && combo.model[combo.currentIndex]
                              && combo.model[combo.currentIndex].text) || "")
            if (t.indexOf("Roboflow:") >= 0)
                sawRoboflow = true
            if (t.indexOf("None") >= 0 || t.indexOf("not set up") >= 0)
                sawNotSetUp = true
        }
        if (!sawRoboflow)
            out.push("destination combo missing per-pack Roboflow destination")
        if (!sawNotSetUp)
            out.push("destination combo missing None destination")

        // Photo size control on each pack row.
        const sizes = []
        findNamed(sheet, "packPhotoSizeCombo", sizes)
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, "packPhotoSizeCombo", sizes)
        const seenSizes = []
        for (let i = 0; i < sizes.length; ++i) {
            if (seenSizes.indexOf(sizes[i]) >= 0)
                continue
            seenSizes.push(sizes[i])
        }
        if (seenSizes.length < 3)
            out.push("expected packPhotoSizeCombo on each pack row, got " + seenSizes.length)

        const breakdown = []
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            findNamed(Overlay.overlay, "breakdownLabel", breakdown)
        findNamed(sheet, "breakdownLabel", breakdown)
        let breakdownOk = false
        for (let i = 0; i < breakdown.length; ++i) {
            if (breakdown[i].visible && String(breakdown[i].text).indexOf("failed earlier") >= 0)
                breakdownOk = true
        }
        if (!breakdownOk)
            out.push("breakdown label missing or empty (expected 'failed earlier')")
    }

    function assertSendEnabled(out, tag, expectEnabled) {
        const btn = sendButton()
        if (!btn) {
            out.push(tag + ": sendButton missing")
            return
        }
        if (btn.enabled !== expectEnabled)
            out.push(tag + ": Send.enabled=" + btn.enabled + " expected " + expectEnabled
                     + " (selectedPhotoCount=" + sheet.selectedPhotoCount + ")")
    }

    function problems() {
        if (!ready)
            return ["SendSheet toggle checks not finished"]
        return collectedProblems
    }

    // Mode toggles need a trip through the event loop so ListView/Column can polish.
    property int phase: 0
    // Ticks spent waiting for the list to make its rows, which takes longer on a busy machine
    property int waited: 0
    readonly property int longestWait: 50
    Timer {
        id: phaseTimer
        interval: 80
        repeat: true
        onTriggered: {
            if (packRowsFromList().length < 3 && waited < longestWait) {
                waited += 1
                return
            }
            waited = 0
            const out = collectedProblems
            if (phase === 0) {
                if (!sheet.visible && !sheet.opened)
                    out.push("SendSheet is not open")
                checkFitAndBreakdown(out)
                checkHelpButtons(out)
                assertRowsOk(packRowsFromList(), out, "initial")
                checkMoreBelowHint(out, "initial")
                assertIndicatorsOk(out, "initial")
                assertSendEnabled(out, "open-active-ticked", true)
                // Empty defaultOwner (GCP-refused pack): ticked row must not count toward Send.
                const countBeforeGcpDrop = sheet.selectedPhotoCount
                if (sheet.ownerForPack("gcpdrop") !== "")
                    out.push("gcpdrop default owner should be empty after refresh")
                sheet.setPackChecked("gcpdrop", true)
                if (sheet.selectedPhotoCount !== countBeforeGcpDrop)
                    out.push("empty-owner gcpdrop photos counted in selectedPhotoCount"
                             + " (before=" + countBeforeGcpDrop
                             + " after=" + sheet.selectedPhotoCount + ")")
                sheet.setPackChecked("gcpdrop", false)
                // Unregistered GCP own-destination row shows Register to send.
                const regLabels = []
                findNamed(sheet, "registerToSendLabel", regLabels)
                if (typeof Overlay !== "undefined" && Overlay.overlay)
                    findNamed(Overlay.overlay, "registerToSendLabel", regLabels)
                if (regLabels.length === 0)
                    out.push("gcpreg row missing registerToSendLabel when userName is empty")
                const regButtons = []
                findNamed(sheet, "registerToSendButton", regButtons)
                if (typeof Overlay !== "undefined" && Overlay.overlay)
                    findNamed(Overlay.overlay, "registerToSendButton", regButtons)
                if (regButtons.length === 0)
                    out.push("gcpreg row missing registerToSendButton when userName is empty")
                // GCP needing registration must not inflate selectedPhotoCount, but Send stays
                // enabled for other ticked packs (active robo).
                const countBeforeGcpReg = sheet.selectedPhotoCount
                sheet.setPackChecked("gcpreg", true)
                if (sheet.selectedPhotoCount !== countBeforeGcpReg)
                    out.push("gcpreg needing registration counted in selectedPhotoCount"
                             + " (before=" + countBeforeGcpReg
                             + " after=" + sheet.selectedPhotoCount + ")")
                sheet.setPackChecked("gcpreg", false)
                // Default selection is the pack's own destination (index 0).
                const combos = []
                findNamed(sheet, "packDestinationCombo", combos)
                if (typeof Overlay !== "undefined" && Overlay.overlay)
                    findNamed(Overlay.overlay, "packDestinationCombo", combos)
                const seen = []
                for (let i = 0; i < combos.length; ++i) {
                    if (seen.indexOf(combos[i]) >= 0)
                        continue
                    seen.push(combos[i])
                    if (combos[i].currentIndex !== 0)
                        out.push("destination combo default index is " + combos[i].currentIndex
                                 + " (expected 0 = own destination)")
                }
                // Untick every pack → Send must disable and show the reason line.
                const packs = packRowsFromList()
                for (let i = 0; i < packs.length; ++i) {
                    packs[i].checked = false
                    sheet.setPackChecked(packs[i].packId, false)
                }
            } else if (phase === 1) {
                assertSendEnabled(out, "after-untick", false)
                assertDisabledReasonVisible(out, "after-untick", true)
                // Re-tick so mode switch still has a correct default seed.
                sheet.refresh()
            } else if (phase === 2) {
                assertSendEnabled(out, "after-refresh", true)
                assertDisabledReasonVisible(out, "after-refresh", false)
                assertIndicatorsOk(out, "after-refresh")
                sheet.mode = "openNow"
                sheet.refresh()
            } else if (phase === 3) {
                assertRowsOk(packRowsFromList(), out, "after-openNow")
                assertSendEnabled(out, "after-openNow", true)
                assertIndicatorsOk(out, "after-openNow")
                sheet.mode = "newChanged"
                sheet.refresh()
            } else if (phase === 4) {
                assertRowsOk(packRowsFromList(), out, "after-newChanged")
                assertSendEnabled(out, "after-newChanged", true)
                sheet.mode = "openNow"
                sheet.refresh()
            } else if (phase === 5) {
                assertRowsOk(packRowsFromList(), out, "after-openNow-2")
                assertSendEnabled(out, "after-openNow-2", true)
                sheet.mode = "newChanged"
                sheet.refresh()
            } else if (phase === 6) {
                // Change a destination override; sheet owner updates without rewriting pack size.
                const packs = packRowsFromList()
                let changed = false
                for (let i = 0; i < packs.length; ++i) {
                    const combos = []
                    findNamed(packs[i], "packDestinationCombo", combos)
                    if (combos.length === 0 || !combos[0].model || combos[0].count < 2)
                        continue
                    const packId = packs[i].packId
                    const sizeBefore = sheet.photoSizeForPack(packId)
                    const ownerBefore = sheet.ownerForPack(packId)
                    combos[0].currentIndex = 1
                    if (typeof combos[0].activated === "function")
                        combos[0].activated(1)
                    const choice = combos[0].model[1]
                    const ownerAfter = sheet.ownerForPack(packId)
                    if (!choice || ownerAfter === ownerBefore)
                        out.push("destination owner did not change when combo index changed"
                                 + " (before=" + JSON.stringify(ownerBefore)
                                 + " after=" + JSON.stringify(ownerAfter) + ")")
                    if (sheet.photoSizeForPack(packId) !== sizeBefore)
                        out.push("destination change altered row photoSize")
                    changed = true
                    break
                }
                if (!changed)
                    out.push("no packDestinationCombo with 2+ choices to change")
            } else {
                assertRowsOk(packRowsFromList(), out, "after-destination-choice")
                checkFitAndBreakdown(out)
                assertRowsOk(packRowsFromList(), out, "final")
                assertIndicatorsOk(out, "final")
                assertSendEnabled(out, "final", true)
                collectedProblems = out
                ready = true
                stop()
                return
            }
            collectedProblems = out
            phase += 1
        }
    }

    SendSheet {
        id: sheet
        parent: frame
        width: Math.min(420, frame.width * 0.94)
        anchors.centerIn: parent
        aiController: controller
        packs: packManager
        uploads: uploadManager
    }

    Component.onCompleted: {
        sheet.openSheet()
        phaseTimer.start()
    }
}

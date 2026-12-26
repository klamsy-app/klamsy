import "../.."
import ".."
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components/RotatedAnchor.js" as RotatedAnchor

// One Send action: choose new/changed vs open-now, tick packs, pick a destination for this
// send only, then send. Destination choice resets every time the sheet opens.
Dialog {
    id: sheet
    // Keep clear of the status and navigation bars (edge-to-edge)
    topMargin: systemBarsInsets.top
    bottomMargin: systemBarsInsets.bottom
    leftMargin: systemBarsInsets.left
    rightMargin: systemBarsInsets.right
    objectName: "sendSheet"
    title: qsTr("Send")
    modal: true
    dim: true
    anchors.centerIn: parent
    // A screen of its own on a phone; the desktop keeps the window over the photo
    property bool phoneLook: Qt.platform.os === "android" || Qt.platform.os === "ios"
    readonly property bool asPage: phoneLook && openRotation === 0
    width: !parent ? 420 : asPage ? parent.width : Math.min(420, parent.width * 0.94)
    // Dialog.implicitHeight is 0 with a custom contentItem; size from the form body.
    readonly property real portraitHeight: {
        if (!parent)
            return Theme.tapTarget * 10
        const bodyH = Math.max(contentItem ? contentItem.implicitHeight : 0,
                               Theme.tapTarget * 8)
        const headH = header ? header.implicitHeight : 0
        const footH = footer ? footer.implicitHeight : 0
        return Math.min(bodyH + headH + footH + Theme.space4, parent.height * 0.9)
    }
    height: asPage && parent ? parent.height - topMargin - bottomMargin : portraitHeight

    readonly property int liveDeviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return RotatedAnchor.liveRotation(deviceOrientation)
    }
    property int openRotation: 0

    Overlay.modal: Rectangle {
        color: Theme.photoScrim
    }

    function visualRect() {
        return Qt.rect(x, y, width, height)
    }

    // Dialog cannot host Item.rotation; when the phone turns, close and let the
    // caller reopen upright. Selection state is rebuilt on the next openSheet().
    onLiveDeviceRotationChanged: {
        if (!opened && !visible)
            return
        if (liveDeviceRotation !== openRotation)
            close()
    }

    onAboutToShow: openRotation = liveDeviceRotation

    // Send.dc.html sheet surface with drag-handle radius
    background: Rectangle {
        objectName: "sendSheetSurface"
        color: Theme.background
        radius: Theme.radiusSheet
        border.color: Theme.edge
    }
    header: ColumnLayout {
        width: sheet.width
        spacing: Theme.space2
        Rectangle {
            Layout.alignment: Qt.AlignHCenter
            Layout.topMargin: Theme.space2
            width: 40
            height: 5
            radius: 3
            color: Theme.outline
        }
        Label {
            Layout.leftMargin: Theme.space4
            Layout.rightMargin: Theme.space4
            text: sheet.title
            font.pixelSize: Theme.fontTitle
            font.weight: Font.ExtraBold
            color: Theme.ink
        }
    }

    property string mode: "newChanged" // newChanged | project | filtered | allAnnotated | selected
    // "selected" for photos the person ticked, which then is the only choice
    property string startMode: "newChanged"
    property int selectedModeCount: 0
    // The photos the filter of the strip lists, 0 without a filter
    property int filterCount: 0
    property var packRows: []
    // Photos waiting that have no box stay on the phone unless asked for
    property bool includeUnboxed: false
    property int unboxedCount: 0
    readonly property string sendMode: mode === "newChanged" && !includeUnboxed ? "newChangedBoxed" : mode
    // Photos of this send the cloud refuses for their classes: {photos, classes}
    property var heldBack: ({ photos: 0, classes: [] })
    readonly property bool sendsToCloud: (packRows || []).some(row => row.destinationId === "gcp")
    property var breakdown: ({ neverSent: 0, failedEarlier: 0, boxesNotSent: 0, boxesChanged: 0 })
    // Mode radio counts — filled in refresh(); avoid re-calling sendSheetPackRows from bindings.
    property int newChangedCount: 0
    property int projectCount: 0
    property int annotatedCount: 0
    // Ticked pack ids — a real property so Send.enabled re-evaluates (itemAtIndex does not notify).
    property var checkedIds: []
    // Annotation pack id → { ownerPackId, photoSize, imageQuality } frozen from the combo
    // (legacy bare owner string still accepted by ownerForPack / C++).
    property var destinationOwnerByPack: ({})
    // Optional overrides for tests / createObject; otherwise the context properties.
    property var aiController
    property var packs
    property var uploads
    // Held while RegistrationDialog is open after Send (or a row Register click).
    property var pendingRegistration: null // { resumeSend: bool, mode, ids, owners }
    // Gap between a radio/check indicator and its label
    readonly property int labelGap: 12
    // On a page the whole body scrolls, so the list of packs does not scroll within it
    readonly property int packListMaxHeight: asPage ? 100000
            : Math.max(120, Math.floor((parent ? parent.height : 640) * 0.35))

    // Photos that can send now (excludes ticked GCP rows that still need registration).
    readonly property int selectedPhotoCount: {
        const ids = checkedIds
        const rows = packRows
        let n = 0
        for (let i = 0; i < rows.length; ++i) {
            const row = rows[i]
            if (ids.indexOf(row.packId) < 0)
                continue
            if (sheet.hasSendableDestination(row.packId, row)
                    && !sheet.ownerNeedsRegistration(row.packId))
                n += row.photoCount
        }
        return n
    }

    readonly property bool hasRegistrationPending: {
        const ids = checkedIds
        for (let i = 0; i < ids.length; ++i) {
            if (sheet.ownerNeedsRegistration(ids[i]))
                return true
        }
        return false
    }

    readonly property bool sendEnabled: (selectedPhotoCount > 0 || hasRegistrationPending)
            && !(resolvedController() && resolvedController().sendRunActive)

    // One line under the list when Send is disabled: nothing ticked, or cannot-send text.
    readonly property string sendDisabledReason: {
        if (resolvedController() && resolvedController().sendRunActive)
            return qsTr("A send is already in progress.")
        if (!checkedIds || checkedIds.length === 0)
            return qsTr("Tick at least one model to send.")
        if (selectedPhotoCount > 0 || hasRegistrationPending)
            return ""
        if (mode === "newChanged" && unboxedCount > 0 && newChangedCount === 0)
            return qsTr("No photo with boxes is waiting to be sent.")
        // Ticked rows have nowhere to send — surface the first cannot-send reason when available.
        const uploads = resolvedUploadManager()
        if (uploads && typeof uploads.cannotSendPackStatus === "function") {
            for (let i = 0; i < checkedIds.length; ++i) {
                const owner = ownerForPack(checkedIds[i]) || checkedIds[i]
                const status = uploads.cannotSendPackStatus(owner, sheet.userName())
                if (status && status.text)
                    return status.text
            }
        }
        return qsTr("Choose a destination for a ticked model.")
    }

    signal sendRequested(string mode, var checkedPackIds, var destinationOwnerByPackId)
    // ActionsMenu opens RegistrationDialog; sheet reacts via onRegistrationFinished.
    signal registrationNeeded(string reason)

    function resolvedController() {
        return aiController || controller
    }
    function resolvedPackManager() {
        return packs || packManager
    }
    function resolvedUploadManager() {
        return uploads || uploadManager
    }

    function isPackChecked(packId) {
        return checkedIds.indexOf(packId) >= 0
    }

    function setPackChecked(packId, on) {
        const ids = checkedIds.slice()
        const i = ids.indexOf(packId)
        if (on && i < 0)
            ids.push(packId)
        else if (!on && i >= 0)
            ids.splice(i, 1)
        checkedIds = ids
    }

    function ownerPackIdFromValue(value) {
        if (value === undefined || value === null || value === "")
            return ""
        if (typeof value === "string")
            return value
        return value.ownerPackId || ""
    }

    function choiceValueFromParts(ownerPackId, photoSize, imageQuality) {
        return {
            ownerPackId: ownerPackId || "",
            photoSize: photoSize || "original",
            imageQuality: (imageQuality === undefined || imageQuality === null) ? 100 : imageQuality
        }
    }

    function ownerForPack(packId) {
        if (destinationOwnerByPack && destinationOwnerByPack.hasOwnProperty(packId))
            return sheet.ownerPackIdFromValue(destinationOwnerByPack[packId])
        return ""
    }

    function setDestinationOwner(packId, choiceOrOwner) {
        const next = Object.assign({}, destinationOwnerByPack)
        const current = next[packId] || {}
        if (choiceOrOwner && typeof choiceOrOwner === "object") {
            // Destination change keeps the row's size/quality; only ownerPackId comes from the combo.
            const keepSize = current.photoSize
                    || choiceOrOwner.photoSize
                    || "original"
            const keepQuality = (current.imageQuality !== undefined && current.imageQuality !== null)
                    ? current.imageQuality
                    : ((choiceOrOwner.imageQuality !== undefined && choiceOrOwner.imageQuality !== null)
                       ? choiceOrOwner.imageQuality : 100)
            next[packId] = sheet.choiceValueFromParts(
                        choiceOrOwner.ownerPackId || "",
                        keepSize,
                        keepQuality)
        } else {
            next[packId] = sheet.choiceValueFromParts(
                        choiceOrOwner || "",
                        current.photoSize || "original",
                        (current.imageQuality !== undefined && current.imageQuality !== null)
                            ? current.imageQuality : 100)
        }
        destinationOwnerByPack = next
    }

    function photoSizeForPack(packId) {
        if (destinationOwnerByPack && destinationOwnerByPack.hasOwnProperty(packId)) {
            const v = destinationOwnerByPack[packId]
            if (v && typeof v === "object" && v.photoSize)
                return v.photoSize
        }
        return "original"
    }

    function imageQualityForPack(packId) {
        if (destinationOwnerByPack && destinationOwnerByPack.hasOwnProperty(packId)) {
            const v = destinationOwnerByPack[packId]
            if (v && typeof v === "object" && v.imageQuality !== undefined && v.imageQuality !== null)
                return v.imageQuality
        }
        return 100
    }

    function setPackPhotoSize(packId, photoSize) {
        const next = Object.assign({}, destinationOwnerByPack)
        const current = next[packId] || {}
        next[packId] = sheet.choiceValueFromParts(
                    sheet.ownerPackIdFromValue(current) || sheet.ownerForPack(packId),
                    photoSize || "original",
                    (current.imageQuality !== undefined && current.imageQuality !== null)
                        ? current.imageQuality : 100)
        destinationOwnerByPack = next
    }

    function setPackImageQuality(packId, imageQuality) {
        const next = Object.assign({}, destinationOwnerByPack)
        const current = next[packId] || {}
        next[packId] = sheet.choiceValueFromParts(
                    sheet.ownerPackIdFromValue(current) || sheet.ownerForPack(packId),
                    current.photoSize || "original",
                    imageQuality)
        destinationOwnerByPack = next
    }

    function hasSendableDestination(packId, row) {
        // Empty owner means skip (not set up / GCP refused this pack). Do not fall back to the
        // annotation pack when it is set up — that re-sends refused photos every run.
        const owner = ownerForPack(packId)
        return !!(owner && owner.length > 0)
    }

    function userName() {
        return (typeof SettingsManager !== "undefined" && SettingsManager)
                ? (SettingsManager.userName || "") : ""
    }

    function ownerNeedsRegistration(packId) {
        const owner = ownerForPack(packId)
        if (!owner)
            return false
        const uploads = resolvedUploadManager()
        if (!uploads || typeof uploads.gcpSendNeedsRegistrationForPack !== "function")
            return false
        return uploads.gcpSendNeedsRegistrationForPack(owner, sheet.userName())
    }

    function ownersSkippingRegistration(owners) {
        const next = Object.assign({}, owners || {})
        const keys = Object.keys(next)
        for (let i = 0; i < keys.length; ++i) {
            const packId = keys[i]
            const owner = sheet.ownerPackIdFromValue(next[packId])
            if (!owner)
                continue
            const uploads = resolvedUploadManager()
            if (uploads && uploads.gcpSendNeedsRegistrationForPack(owner, sheet.userName()))
                next[packId] = ""
        }
        return next
    }

    function anySendable(ids, owners) {
        for (let i = 0; i < ids.length; ++i) {
            const owner = sheet.ownerPackIdFromValue(owners && owners[ids[i]])
            if (owner && owner.length > 0)
                return true
        }
        return false
    }

    function requestRegistration(resumeSend, mode, ids, owners) {
        pendingRegistration = {
            resumeSend: !!resumeSend,
            mode: mode || sheet.sendMode,
            ids: ids || sheet.checkedPackIds(),
            owners: owners || sheet.destinationOwners()
        }
        registrationNeeded(qsTr("Register to send to %1 cloud").arg(brandAppName))
    }

    // Called by ActionsMenu after RegistrationDialog.registered / cancelled.
    function onRegistrationFinished(success) {
        const pending = pendingRegistration
        pendingRegistration = null
        if (!pending)
            return
        if (!pending.resumeSend) {
            // Row Register button: keep the sheet open and refresh GCP rows.
            const keptIds = checkedIds.slice()
            const keptOwners = Object.assign({}, destinationOwnerByPack)
            refresh()
            checkedIds = keptIds
            destinationOwnerByPack = keptOwners
            packList.model = null
            packList.model = packRows
            return
        }
        if (success) {
            // ActionsMenu closes the sheet before starting the run.
            sheet.sendRequested(pending.mode, pending.ids, pending.owners)
            return
        }
        // Cancel: send non-GCP packs; skip GCP owners that still need registration.
        const owners = sheet.ownersSkippingRegistration(pending.owners)
        if (!sheet.anySendable(pending.ids, owners)) {
            sheet.close()
            return
        }
        sheet.sendRequested(pending.mode, pending.ids, owners)
    }

    function packRowEnabled(row) {
        if (!row)
            return false
        if (row.setUp)
            return true
        const choices = row.destinationChoices || []
        for (let i = 0; i < choices.length; ++i) {
            if (choices[i].ownerPackId && choices[i].ownerPackId.length > 0)
                return true
        }
        return false
    }

    function choiceIndexForPack(row) {
        const choices = row.destinationChoices || []
        const owner = ownerForPack(row.packId)
        for (let i = 0; i < choices.length; ++i) {
            const choiceOwner = choices[i].ownerPackId || ""
            if (choiceOwner === owner)
                return i
        }
        return 0
    }

    function photoCountFromRows(rows) {
        let n = 0
        for (let i = 0; i < rows.length; ++i)
            n += rows[i].photoCount
        return n
    }

    function refresh() {
        const ctrl = resolvedController()
        const rows = ctrl.sendSheetPackRows(sendMode)
        // Prefer the pack's display name from PackManager when available
        const pm = resolvedPackManager()
        for (let i = 0; i < rows.length; ++i) {
            const info = pm.packInfo(rows[i].packId)
            if (info && info.name)
                rows[i].packName = info.name
        }
        packRows = rows
        heldBack = sendsToCloud && ctrl.sendSheetHeldBack
                ? ctrl.sendSheetHeldBack(sendMode) : ({ photos: 0, classes: [] })
        const modeCount = photoCountFromRows(rows)
        annotatedCount = ctrl.annotatedPhotoCount ? ctrl.annotatedPhotoCount() : 0
        selectedModeCount = mode === "selected" ? modeCount : 0
        // Count-only for the other mode's radio — does not build destination choices.
        if (mode === "newChanged") {
            newChangedCount = modeCount
            unboxedCount = ctrl.sendSheetUnboxedCount ? ctrl.sendSheetUnboxedCount() : 0
            projectCount = ctrl.sendSheetPhotoCount
                    ? ctrl.sendSheetPhotoCount("project")
                    : countForMode("project")
        } else {
            projectCount = mode === "project" ? modeCount
                    : ctrl.sendSheetPhotoCount ? ctrl.sendSheetPhotoCount("project")
                                               : countForMode("project")
            const queue = includeUnboxed ? "newChanged" : "newChangedBoxed"
            newChangedCount = ctrl.sendSheetPhotoCount
                    ? ctrl.sendSheetPhotoCount(queue)
                    : countForMode(queue)
            unboxedCount = 0
        }
        // Seed ticked state from the rows (active pack only); notifies selectedPhotoCount.
        const ids = []
        for (let i = 0; i < rows.length; ++i) {
            if (rows[i].checked)
                ids.push(rows[i].packId)
        }
        checkedIds = ids
        // Destination choice resets every open/refresh — never writes pack settings.
        const owners = {}
        for (let i = 0; i < rows.length; ++i) {
            const row = rows[i]
            // Empty defaultOwnerPackId means skip (GCP refused / not set up). Do not fall back to
            // the annotation pack id when setUp — that still posts to GCP and fails every run.
            const defaultOwner = row.defaultOwnerPackId || ""
            const choices = row.destinationChoices || []
            let seeded = null
            for (let c = 0; c < choices.length; ++c) {
                if ((choices[c].ownerPackId || "") === defaultOwner) {
                    seeded = choices[c]
                    break
                }
            }
            // Size/quality default from the source pack; destination owner from the combo default.
            const defaultSize = row.defaultPhotoSize || "original"
            const defaultQuality = (row.defaultImageQuality !== undefined
                                    && row.defaultImageQuality !== null)
                    ? row.defaultImageQuality : 100
            if (seeded) {
                owners[row.packId] = sheet.choiceValueFromParts(
                            seeded.ownerPackId || "",
                            defaultSize,
                            defaultQuality)
            } else {
                owners[row.packId] = sheet.choiceValueFromParts(
                            defaultOwner, defaultSize, defaultQuality)
            }
        }
        destinationOwnerByPack = owners
        // Replace model so delegates rebuild cleanly on mode switch / reopen.
        packList.model = null
        packList.model = packRows
        packList.remeasureHeight()
        if (mode === "newChanged" && ctrl.sendSheetBreakdown)
            breakdown = ctrl.sendSheetBreakdown()
        else
            breakdown = ({ neverSent: 0, failedEarlier: 0, boxesNotSent: 0, boxesChanged: 0 })
    }

    function openSheet() {
        mode = startMode
        includeUnboxed = false
        refresh()
        open()
    }

    function checkedPackIds() {
        return checkedIds.slice()
    }

    function destinationOwners() {
        return Object.assign({}, destinationOwnerByPack)
    }

    function totalSelectedCount() {
        return selectedPhotoCount
    }

    function countForMode(m) {
        const ctrl = resolvedController()
        if (!ctrl)
            return 0
        const rows = ctrl.sendSheetPackRows(m)
        let n = 0
        for (let i = 0; i < rows.length; ++i)
            n += rows[i].photoCount
        return n
    }

    contentItem: Flickable {
        id: body
        objectName: "sendBodyFlick"
        implicitHeight: bodyColumn.implicitHeight
        clip: true
        boundsBehavior: Flickable.StopAtBounds
        contentWidth: width
        contentHeight: bodyColumn.implicitHeight
        interactive: contentHeight > height + 1
        ScrollBar.vertical: KScrollBar {
            id: sendBar
            policy: body.interactive ? ScrollBar.AsNeeded : ScrollBar.AlwaysOff
        }

    ColumnLayout {
        id: bodyColumn
        width: body.width - sendBar.strip
        spacing: 8

        Label {
            objectName: "sendProjectName"
            Layout.fillWidth: true
            visible: text !== ""
            text: typeof dataController !== "undefined" && dataController
                  && dataController.currentProject > 0
                  ? qsTr("Project: %1").arg(dataController.currentProjectName) : ""
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            font.bold: true
        }

        Label {
            id: whatToSendLabel
            objectName: "whatToSendLabel"
            text: qsTr("What to send")
            font.bold: true
        }

        Label {
            objectName: "whatToSendHint"
            Layout.fillWidth: true
            text: qsTr("New and changed: never sent, failed earlier, or with boxes not sent yet.")
            wrapMode: Text.WordWrap
            opacity: 0.7
        }

        ButtonGroup { id: modeGroup }

        Label {
            objectName: "selectedPhotosLabel"
            visible: sheet.startMode === "selected"
            Layout.fillWidth: true
            text: qsTr("Selected photos (%1)").arg(sheet.selectedModeCount)
            color: Theme.ink
            wrapMode: Text.WordWrap
        }

        RadioButton {
            id: newChangedRadio
            objectName: "newChangedRadio"
            visible: sheet.startMode !== "selected"
            Layout.fillWidth: true
            // Material centres the indicator when text is empty; keep text for layout + a11y.
            text: qsTr("New and changed (%1)").arg(newChangedCount)
            checked: mode === "newChanged"
            ButtonGroup.group: modeGroup
            onClicked: { mode = "newChanged"; refresh() }
            contentItem: Column {
                id: newChangedLabels
                objectName: "newChangedLabels"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: newChangedRadio.indicator.x + newChangedRadio.indicator.width + sheet.labelGap
                anchors.verticalCenter: parent.verticalCenter
                spacing: 2
                Label {
                    objectName: "newChangedTitleLabel"
                    width: parent.width
                    text: newChangedRadio.text
                    wrapMode: Text.WordWrap
                    elide: Text.ElideRight
                    maximumLineCount: 2
                }
                Label {
                    objectName: "breakdownLabel"
                    width: parent.width
                    visible: mode === "newChanged" && !!(breakdown && breakdown.text)
                    text: (breakdown && breakdown.text) ? breakdown.text : ""
                    wrapMode: Text.WordWrap
                    elide: Text.ElideRight
                    maximumLineCount: 3
                    opacity: 0.7
                    font.pixelSize: newChangedRadio.font.pixelSize - 1
                }
            }
        }
        Label {
            objectName: "sendUnboxedNote"
            Layout.fillWidth: true
            visible: sheet.mode === "newChanged" && sheet.unboxedCount > 0 && !sheet.includeUnboxed
            text: qsTr("%n photo(s) without boxes stay on the phone.", "", sheet.unboxedCount)
            wrapMode: Text.WordWrap
        }
        Switch {
            objectName: "sendUnboxedSwitch"
            Layout.fillWidth: true
            visible: sheet.mode === "newChanged" && sheet.unboxedCount > 0
            text: qsTr("Send photos without boxes too")
            checked: sheet.includeUnboxed
            onToggled: {
                sheet.includeUnboxed = checked
                sheet.refresh()
            }
        }
        RadioButton {
            id: filteredRadio
            objectName: "filteredRadio"
            visible: sheet.filterCount > 0 && sheet.startMode !== "selected"
            Layout.fillWidth: true
            text: qsTr("Photos in the filter (%1)").arg(filterCount)
            checked: mode === "filtered"
            ButtonGroup.group: modeGroup
            onClicked: { mode = "filtered"; refresh() }
            contentItem: Label {
                id: filteredLabel
                objectName: "filteredTitleLabel"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: filteredRadio.indicator.x + filteredRadio.indicator.width + sheet.labelGap
                anchors.verticalCenter: parent.verticalCenter
                text: filteredRadio.text
                wrapMode: Text.WordWrap
                elide: Text.ElideRight
                maximumLineCount: 2
            }
        }
        RadioButton {
            id: projectRadio
            objectName: "projectRadio"
            visible: sheet.startMode !== "selected"
            Layout.fillWidth: true
            text: qsTr("All photos of this project (%1)").arg(projectCount)
            checked: mode === "project"
            ButtonGroup.group: modeGroup
            onClicked: { mode = "project"; refresh() }
            contentItem: Label {
                id: projectLabel
                objectName: "projectTitleLabel"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: projectRadio.indicator.x + projectRadio.indicator.width + sheet.labelGap
                anchors.verticalCenter: parent.verticalCenter
                text: projectRadio.text
                wrapMode: Text.WordWrap
                elide: Text.ElideRight
                maximumLineCount: 2
            }
        }
        RadioButton {
            id: allAnnotatedRadio
            objectName: "allAnnotatedRadio"
            Layout.fillWidth: true
            visible: annotatedCount > 0 && sheet.startMode !== "selected"
            text: qsTr("All photos with boxes, sent before too (%1)").arg(annotatedCount)
            checked: mode === "allAnnotated"
            ButtonGroup.group: modeGroup
            onClicked: { mode = "allAnnotated"; refresh() }
            contentItem: Label {
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: allAnnotatedRadio.indicator.x + allAnnotatedRadio.indicator.width + sheet.labelGap
                anchors.verticalCenter: parent.verticalCenter
                text: allAnnotatedRadio.text
                wrapMode: Text.WordWrap
                elide: Text.ElideRight
                maximumLineCount: 2
            }
        }

        Label {
            id: whereToSendLabel
            objectName: "whereToSendLabel"
            Layout.topMargin: 4
            text: qsTr("Where to send it")
            font.bold: true
        }

        Label {
            objectName: "whereToSendHint"
            Layout.fillWidth: true
            text: qsTr("What you choose here is for this send only.")
            wrapMode: Text.WordWrap
            opacity: 0.7
        }

        Label {
            objectName: "sendCloudLeftOut"
            Layout.fillWidth: true
            visible: sheet.sendsToCloud && sheet.heldBack.photos > 0
            text: qsTr("%n photo(s) will not be sent: the cloud does not know %1.", "", sheet.heldBack.photos)
                    .arg(sheet.heldBack.classes.join(", "))
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
        }

        // Height follows real delegate heights; capped so the sheet stays usable; scroll when needed.
        // Fade + "More below" when content overflows so destination rows are not missed.
        // Measure at packListMaxHeight first so variable-height delegates are not laid out inside a
        // 1 px viewport (contentHeight ↔ preferredHeight would otherwise collapse on model reset).
        ColumnLayout {
            Layout.fillWidth: true
            spacing: 2

            Item {
                id: packListFrame
                objectName: "packListFrame"
                Layout.fillWidth: true
                property real measuredHeight: sheet.packListMaxHeight
                Layout.preferredHeight: Math.min(sheet.packListMaxHeight,
                                                 Math.max(measuredHeight, 1))
                ListView {
                    id: packList
                    objectName: "packList"
                    anchors.fill: parent
                    clip: true
                    spacing: 6
                    boundsBehavior: Flickable.StopAtBounds
                    reuseItems: false
                    model: []
                    function remeasureHeight() {
                        packListFrame.measuredHeight = sheet.packListMaxHeight
                        forceLayout()
                        Qt.callLater(function() {
                            forceLayout()
                            const next = contentHeight > 0 ? contentHeight : 1
                            packListFrame.measuredHeight =
                                    Math.min(sheet.packListMaxHeight, next)
                        })
                    }
                    // Hysteresis: AsNeeded at height+1 flips the bar on/off and shifts rows by 1 px.
                    ScrollBar.vertical: KScrollBar {
                        id: packBar
                        policy: packList.contentHeight > packList.height + Theme.space2
                                ? ScrollBar.AlwaysOn : ScrollBar.AlwaysOff
                    }
                    readonly property bool overflows: contentHeight > height + Theme.space2
                    readonly property bool moreBelow: overflows && !atYEnd
                    delegate: CheckBox {
                        id: packCheck
                        objectName: "packRow"
                        property string packId: modelData.packId
                        property int photoCount: modelData.photoCount
                        property bool setUp: modelData.setUp
                        property var destinationChoices: modelData.destinationChoices || []
                        property string defaultPhotoSize: modelData.defaultPhotoSize || "original"
                        property int defaultImageQuality: (modelData.defaultImageQuality !== undefined
                                                           && modelData.defaultImageQuality !== null)
                                ? modelData.defaultImageQuality : 100
                        width: packList.width - packBar.strip
                        // Material + custom contentItem needs an explicit height or rows stack at y=0.
                        height: Math.max(indicator ? indicator.height : 0,
                                         packLabels.implicitHeight) + topPadding + bottomPadding
                        text: qsTr("%1 · %2 photos").arg(modelData.packName).arg(modelData.photoCount)
                        checked: sheet.isPackChecked(modelData.packId)
                        enabled: sheet.packRowEnabled(modelData)
                        onToggled: sheet.setPackChecked(modelData.packId, checked)
                        contentItem: Column {
                            id: packLabels
                            anchors.left: parent.left
                            anchors.right: parent.right
                            anchors.leftMargin: packCheck.indicator.x + packCheck.indicator.width + sheet.labelGap
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 2
                            Label {
                                objectName: "packNameLabel"
                                width: parent.width
                                text: packCheck.text
                                wrapMode: Text.WordWrap
                                elide: Text.ElideRight
                                maximumLineCount: 2
                            }
                            ComboBox {
                                id: destCombo
                                objectName: "packDestinationCombo"
                                width: parent.width
                                model: packCheck.destinationChoices
                                textRole: "shortText"
                                // Bind currentIndex from the sheet's choice; avoid writing during model reset.
                                currentIndex: sheet.choiceIndexForPack(modelData)
                                onActivated: function(index) {
                                    const choice = packCheck.destinationChoices[index] || {}
                                    sheet.setDestinationOwner(packCheck.packId, {
                                        ownerPackId: choice.ownerPackId || ""
                                    })
                                }
                                delegate: ItemDelegate {
                                    width: destCombo.width
                                    highlighted: destCombo.highlightedIndex === index
                                    text: modelData.shortText || modelData.text || ""
                                }
                            }
                            Label {
                                objectName: "packPhotoSizeLabel"
                                width: parent.width
                                text: qsTr("Photo size")
                                opacity: 0.85
                                font.pixelSize: packCheck.font.pixelSize - 1
                            }
                            ComboBox {
                                id: sizeCombo
                                objectName: "packPhotoSizeCombo"
                                width: parent.width
                                readonly property var sizeIds: ["original", "2048", "1024"]
                                model: [qsTr("Original"), qsTr("2048 px"), qsTr("1024 px")]
                                currentIndex: {
                                    const i = sizeIds.indexOf(sheet.photoSizeForPack(packCheck.packId))
                                    return i >= 0 ? i : 0
                                }
                                onActivated: function(index) {
                                    sheet.setPackPhotoSize(packCheck.packId, sizeIds[index])
                                }
                            }
                            Label {
                                objectName: "packImageQualityLabel"
                                width: parent.width
                                visible: sheet.photoSizeForPack(packCheck.packId) !== "original"
                                text: qsTr("JPEG quality: %1%").arg(
                                          sheet.imageQualityForPack(packCheck.packId))
                                opacity: 0.85
                                font.pixelSize: packCheck.font.pixelSize - 1
                            }
                            Slider {
                                id: qualitySlider
                                objectName: "packImageQualitySlider"
                                width: parent.width
                                visible: sheet.photoSizeForPack(packCheck.packId) !== "original"
                                from: 10
                                to: 100
                                stepSize: 1
                                value: sheet.imageQualityForPack(packCheck.packId)
                                onMoved: sheet.setPackImageQuality(packCheck.packId,
                                                                   Math.round(value))
                            }
                            RowLayout {
                                width: parent.width
                                visible: sheet.ownerNeedsRegistration(packCheck.packId)
                                spacing: 8
                                Label {
                                    objectName: "registerToSendLabel"
                                    Layout.fillWidth: true
                                    wrapMode: Text.WordWrap
                                    text: qsTr("Register to send")
                                }
                                Button {
                                    objectName: "registerToSendButton"
                                    text: qsTr("Register")
                                    onClicked: sheet.requestRegistration(false)
                                }
                            }
                        }
                    }
                }
                // Soft fade over the last rows when more content is below.
                Rectangle {
                    objectName: "packListFade"
                    anchors.left: parent.left
                    anchors.right: parent.right
                    anchors.bottom: parent.bottom
                    height: 28
                    visible: packList.moreBelow
                    gradient: Gradient {
                        GradientStop { position: 0.0; color: "transparent" }
                        GradientStop { position: 1.0; color: sheet.palette.window }
                    }
                }
            }

            Label {
                id: moreBelowHint
                objectName: "moreBelowHint"
                Layout.fillWidth: true
                visible: packList.moreBelow
                horizontalAlignment: Text.AlignHCenter
                opacity: 0.7
                font.pixelSize: (whatToSendLabel.font ? whatToSendLabel.font.pixelSize : 14) - 1
                text: qsTr("More below")
            }
        }

        Label {
            id: sendDisabledReasonLabel
            objectName: "sendDisabledReasonLabel"
            Layout.fillWidth: true
            visible: !sheet.sendEnabled && sheet.sendDisabledReason.length > 0
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            opacity: 0.8
            text: sheet.sendDisabledReason
        }
    }
    }

    footer: RowLayout {
        Layout.fillWidth: true
        Button {
            objectName: "sendCancelButton"
            Layout.margins: Theme.space3
            text: qsTr("Cancel")
            onClicked: sheet.close()
        }
        Item { Layout.fillWidth: true }
        Button {
            objectName: "sendButton"
            Layout.margins: Theme.space3
            text: qsTr("Send")
            enabled: sheet.sendEnabled
            onClicked: {
                const ids = sheet.checkedPackIds()
                const owners = sheet.destinationOwners()
                if (sheet.hasRegistrationPending) {
                    // Keep the sheet open; dialog resume/cancel finishes the send.
                    sheet.requestRegistration(true, sheet.sendMode, ids, owners)
                    return
                }
                // ActionsMenu closes the sheet, then starts the run via Qt.callLater.
                sheet.sendRequested(sheet.sendMode, ids, owners)
            }
        }
    }
}

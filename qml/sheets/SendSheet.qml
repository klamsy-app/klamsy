import "../.."
import ".."
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15
import "../components/RotatedAnchor.js" as RotatedAnchor

// One Send action: where the photos go, which of them, then send. Outside a project the models
// are ticked and a destination picked for this send only.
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
    // Photos without boxes go only when asked for; a filter or a selection starts with them, as
    // the person pointed at those photos. -1 until the box is touched
    property int unboxedAsked: -1
    readonly property bool includeUnboxed: includesUnboxed(mode)
    property int filteredSendCount: 0
    readonly property bool inProject: typeof dataController !== "undefined" && !!dataController
                                      && dataController.currentProject > 0
    property string destinationName: ""
    signal destinationRequested()
    property int unboxedCount: 0
    // Photos of a project that its destination does not take
    property int refusedCount: 0
    readonly property string sendMode: modeFor(mode, includeUnboxed)

    function includesUnboxed(choice) {
        return unboxedAsked < 0 ? choice === "filtered" || choice === "selected" : unboxedAsked === 1
    }
    // The controller's mode for what is chosen, with photos without boxes or not
    function modeFor(choice, unboxed) {
        if (choice === "newChanged")
            return unboxed ? "newChanged" : "newChangedBoxed"
        if (choice === "project")
            return unboxed ? "project" : "allAnnotated"
        return unboxed ? choice : choice + "Boxed"
    }
    function photosIn(mode) {
        const ctrl = resolvedController()
        return ctrl.sendSheetPhotoCount ? ctrl.sendSheetPhotoCount(mode) : countForMode(mode)
    }
    // What the button will send, photos waiting for a registration counted too
    readonly property int sendCount: {
        const ids = checkedIds
        const rows = packRows
        let n = 0
        for (let i = 0; i < rows.length; ++i) {
            if (ids.indexOf(rows[i].packId) >= 0 && sheet.hasSendableDestination(rows[i].packId, rows[i]))
                n += rows[i].photoCount
        }
        return n
    }
    // Photos of this send the cloud refuses for their classes: {photos, classes}
    property var heldBack: ({ photos: 0, classes: [] })
    readonly property bool sendsToCloud: (packRows || []).some(row => row.destinationId === "gcp")
    // Mode radio counts — filled in refresh(); avoid re-calling sendSheetPackRows from bindings.
    property int newChangedCount: 0
    property int projectCount: 0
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
        if (mode === "newChanged" && unboxedCount > 0 && sendCount === 0 && !includeUnboxed)
            return qsTr("No photo with boxes is waiting to be sent.")
        if (packRows.length === 0)
            return qsTr("No photos to send.")
        if (inProject && refusedCount > 0 && checkedIds.length === 0)
            return qsTr("This destination takes only photos of the built-in model. Choose another one.")
        if (!checkedIds || checkedIds.length === 0)
            return inProject ? qsTr("Choose a destination for this project.")
                             : qsTr("Tick at least one model to send.")
        if (selectedPhotoCount > 0 || hasRegistrationPending)
            return ""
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
        const counted = choice => photosIn(modeFor(choice, includesUnboxed(choice)))
        newChangedCount = counted("newChanged")
        projectCount = counted("project")
        filteredSendCount = filterCount > 0 ? counted("filtered") : 0
        selectedModeCount = startMode === "selected" ? counted("selected") : 0
        unboxedCount = photosIn(modeFor(mode, true)) - photosIn(modeFor(mode, false))
        // Seed ticked state from the rows (active pack only); notifies selectedPhotoCount.
        const ids = []
        for (let i = 0; i < rows.length; ++i) {
            // A project sends all it has to its one destination
            if (inProject ? !!rows[i].defaultOwnerPackId : rows[i].checked)
                ids.push(rows[i].packId)
        }
        checkedIds = ids
        refusedCount = inProject ? photoCountFromRows(rows.filter(
                                       row => row.setUp && !row.defaultOwnerPackId)) : 0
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
        const uploads = resolvedUploadManager()
        // Asked with no model installed too: in a project the destination is the project's
        destinationName = inProject && uploads && typeof uploads.packDestinationLabel === "function"
                ? uploads.packDestinationLabel(pm.activeId || "") : ""
    }

    function openSheet() {
        mode = startMode
        unboxedAsked = -1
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

        // Where a project's photos go, and the way to change it
        RowLayout {
            objectName: "sendDestinationRow"
            Layout.fillWidth: true
            visible: sheet.inProject
            Label {
                objectName: "sendDestinationName"
                Layout.fillWidth: true
                text: qsTr("To: %1").arg(sheet.destinationName)
                textFormat: Text.PlainText
                wrapMode: Text.WordWrap
                color: Theme.ink
            }
            Button {
                objectName: "sendChangeDestination"
                flat: true
                text: qsTr("Change")
                onClicked: sheet.destinationRequested()
            }
        }

        Label {
            objectName: "sendRefusedNote"
            Layout.fillWidth: true
            // With nothing left to send, the line under the list says it
            visible: sheet.inProject && sheet.refusedCount > 0 && sheet.checkedIds.length > 0
            text: qsTr("Not sent: %1. This destination takes only photos of the built-in model.")
                  .arg(sheet.refusedCount)
            textFormat: Text.PlainText
            wrapMode: Text.WordWrap
            color: Theme.ink2
        }

        Label {
            id: whatToSendLabel
            objectName: "whatToSendLabel"
            text: qsTr("Which photos?")
            font.bold: true
        }

        ButtonGroup { id: modeGroup }

        RadioButton {
            id: newChangedRadio
            objectName: "newChangedRadio"
            visible: sheet.startMode !== "selected"
            Layout.fillWidth: true
            // Material centres the indicator when text is empty; keep text for layout + a11y.
            text: qsTr("New or changed (%1)").arg(sheet.newChangedCount)
            checked: sheet.mode === "newChanged"
            ButtonGroup.group: modeGroup
            onClicked: { sheet.mode = "newChanged"; sheet.refresh() }
            contentItem: Label {
                objectName: "newChangedTitleLabel"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: newChangedRadio.indicator.x + newChangedRadio.indicator.width + sheet.labelGap
                anchors.verticalCenter: parent.verticalCenter
                text: newChangedRadio.text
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
            // Material centres the indicator when text is empty; keep text for layout + a11y.
            text: qsTr("All, even if already sent (%1)").arg(sheet.projectCount)
            checked: sheet.mode === "project"
            ButtonGroup.group: modeGroup
            onClicked: { sheet.mode = "project"; sheet.refresh() }
            contentItem: Label {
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
            id: filteredRadio
            objectName: "filteredRadio"
            visible: sheet.filterCount > 0 && sheet.startMode !== "selected"
            Layout.fillWidth: true
            // Material centres the indicator when text is empty; keep text for layout + a11y.
            text: qsTr("In the filter (%1)").arg(sheet.filteredSendCount)
            checked: sheet.mode === "filtered"
            ButtonGroup.group: modeGroup
            onClicked: { sheet.mode = "filtered"; sheet.refresh() }
            contentItem: Label {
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
            id: selectedRadio
            objectName: "selectedRadio"
            visible: sheet.startMode === "selected"
            Layout.fillWidth: true
            // Material centres the indicator when text is empty; keep text for layout + a11y.
            text: qsTr("Selected photos (%1)").arg(sheet.selectedModeCount)
            checked: sheet.mode === "selected"
            ButtonGroup.group: modeGroup
            onClicked: { sheet.mode = "selected"; sheet.refresh() }
            contentItem: Label {
                objectName: "selectedTitleLabel"
                anchors.left: parent.left
                anchors.right: parent.right
                anchors.leftMargin: selectedRadio.indicator.x + selectedRadio.indicator.width + sheet.labelGap
                anchors.verticalCenter: parent.verticalCenter
                text: selectedRadio.text
                wrapMode: Text.WordWrap
                elide: Text.ElideRight
                maximumLineCount: 2
            }
        }
        CheckBox {
            objectName: "sendUnboxedBox"
            Layout.fillWidth: true
            visible: sheet.unboxedCount > 0
            text: qsTr("Include photos without boxes (%1)").arg(sheet.unboxedCount)
            checked: sheet.includeUnboxed
            onToggled: {
                sheet.unboxedAsked = checked ? 1 : 0
                sheet.refresh()
            }
        }

        Label {
            id: whereToSendLabel
            objectName: "whereToSendLabel"
            visible: !sheet.inProject
            Layout.topMargin: 4
            text: qsTr("Where to send it")
            font.bold: true
        }

        Label {
            objectName: "whereToSendHint"
            visible: !sheet.inProject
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
            visible: !sheet.inProject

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
            text: qsTr("Send photos: %1").arg(sheet.sendCount)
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

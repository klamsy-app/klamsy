import QtQuick
import QtQuick.Controls
import "../../../qml"

// SendSheet must be closed before the send run starts (nested QEventLoop), and must not be
// destroyed while its own handlers are still on the stack (Cancel / closed → callLater destroy).
Item {
    id: frame
    width: 412
    height: 915

    property bool ready: false
    property var collectedProblems: []
    property bool sheetVisibleDuringRun: false
    property bool destroyedDuringSendHandler: false
    property int startCalls: 0
    property var liveSheet: null

    function startProcessing() {}
    QtObject {
        id: sendingFilesPopup
        function openWithState(state) {}
    }

    ActionsMenu {
        id: actionsMenu
    }

    function problems() {
        return collectedProblems
    }

    function findByName(item, name) {
        if (!item)
            return null
        if (item.objectName === name)
            return item
        const kids = item.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i) {
                const f = findByName(kids[i], name)
                if (f)
                    return f
            }
        }
        if (item.contentItem) {
            const f = findByName(item.contentItem, name)
            if (f)
                return f
        }
        if (item.footer) {
            const f = findByName(item.footer, name)
            if (f)
                return f
        }
        return null
    }

    function findCancelButton(sheet) {
        function walk(item, out) {
            if (!item)
                return
            if (item.text === qsTr("Cancel"))
                out.push(item)
            const kids = item.children
            if (kids) {
                for (let i = 0; i < kids.length; ++i)
                    walk(kids[i], out)
            }
            if (item.contentItem)
                walk(item.contentItem, out)
            if (item.footer)
                walk(item.footer, out)
        }
        const out = []
        walk(sheet, out)
        return out.length > 0 ? out[0] : null
    }

    function beginChecks() {
        controller.startSendFromSheetHook = function(mode, ids, owners) {
            startCalls += 1
            if (liveSheet && liveSheet.visible)
                sheetVisibleDuringRun = true
            if (liveSheet === null)
                destroyedDuringSendHandler = true
        }

        actionsMenu.openSendSheet()
        liveSheet = actionsMenu.activeSendSheet
        if (!liveSheet) {
            collectedProblems.push("SendSheet did not open")
            ready = true
            return
        }
        liveSheet.Component.destruction.connect(function() {
            if (controller.sendRunActive && liveSheet !== null)
                destroyedDuringSendHandler = true
            liveSheet = null
        })

        const sendButton = findByName(liveSheet, "sendButton")
        if (!sendButton) {
            collectedProblems.push("sendButton not found")
            ready = true
            return
        }

        sendButton.clicked()
        Qt.callLater(function() {
            Qt.callLater(function() {
                if (startCalls < 1)
                    collectedProblems.push("startSendFromSheet was not called after Send")
                if (sheetVisibleDuringRun)
                    collectedProblems.push(
                        "SendSheet was visible while the mocked send run was active")
                if (destroyedDuringSendHandler)
                    collectedProblems.push(
                        "SendSheet was destroyed while send handler code was on the stack")

                controller.sendRunActive = false
                actionsMenu.openSendSheet()
                liveSheet = actionsMenu.activeSendSheet
                if (!liveSheet) {
                    collectedProblems.push("SendSheet did not reopen for Cancel check")
                    ready = true
                    return
                }
                let cancelHandlerDone = false
                let destroyedBeforeCancelReturned = false
                liveSheet.Component.destruction.connect(function() {
                    if (!cancelHandlerDone)
                        destroyedBeforeCancelReturned = true
                    liveSheet = null
                })
                const cancelBtn = findCancelButton(liveSheet)
                if (!cancelBtn) {
                    collectedProblems.push("Cancel button not found")
                    ready = true
                    return
                }
                controller.sendRunActive = true
                cancelBtn.clicked()
                cancelHandlerDone = true
                Qt.callLater(function() {
                    if (destroyedBeforeCancelReturned)
                        collectedProblems.push(
                            "Cancel destroyed SendSheet while its click handler was on the stack")
                    controller.sendRunActive = false
                    ready = true
                })
            })
        })
    }

    Timer {
        interval: 50
        running: true
        onTriggered: beginChecks()
    }
}

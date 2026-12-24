import QtQuick
import "../../../qml"
import "../../../qml/photo"

// The one-time offer of tighter boxes: fits a narrow photo, and each button answers once.
Item {
    id: frame
    width: 360
    height: 640
    property bool ready: false
    property var collectedProblems: []
    property int accepted: 0
    property int declined: 0

    SnapOffer {
        id: offer
        anchors.centerIn: parent
        maximumWidth: frame.width - 32
        onAccepted: frame.accepted += 1
        onDeclined: frame.declined += 1
    }

    function findNamed(item, name) {
        if (item.objectName === name)
            return item
        for (let i = 0; i < item.children.length; ++i) {
            const found = findNamed(item.children[i], name)
            if (found)
                return found
        }
        return null
    }

    function problems() {
        if (!ready)
            return ["snap-offer checks not finished"]
        return collectedProblems
    }

    Timer {
        interval: 80
        running: true
        onTriggered: {
            const out = []
            const yes = frame.findNamed(offer, "snapOfferAccept")
            const no = frame.findNamed(offer, "snapOfferDecline")
            if (!yes || !no) {
                out.push("snap-offer: a button is missing")
            } else {
                for (const button of [yes, no]) {
                    const at = button.mapToItem(frame, 0, 0)
                    if (at.x < 0 || at.x + button.width > frame.width || button.height < 48)
                        out.push("snap-offer: " + button.objectName + " is outside or too small")
                }
                yes.choose()
                no.choose()
                if (frame.accepted !== 1 || frame.declined !== 1)
                    out.push("snap-offer: answers " + frame.accepted + "/" + frame.declined)
            }
            frame.collectedProblems = out
            frame.ready = true
        }
    }
}

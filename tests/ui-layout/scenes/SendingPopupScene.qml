import QtQuick
import QtQuick.Controls
import "../../../qml"

// Fatal stop from the controller must appear in SendingPopup and stay until OK.
Item {
    id: frame
    width: 412
    height: 915

    readonly property string fatalText: "Roboflow rejected the API key — check it in Settings."

    function findNamed(item, name, out) {
        if (!item)
            return out
        if (item.objectName === name)
            out.push(item)
        if (typeof item.count === "number" && item.itemAt) {
            for (let i = 0; i < item.count; ++i)
                findNamed(item.itemAt(i), name, out)
        }
        const kids = item.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i)
                findNamed(kids[i], name, out)
        }
        if (item.contentItem)
            findNamed(item.contentItem, name, out)
        return out
    }

    function problems() {
        const out = []
        popup.openWithState("sendSheet")
        if (!popup.visible)
            out.push("SendingPopup did not open")

        controller.sendRunFatalStopped(fatalText)

        const banners = []
        findNamed(popup, "fatalStopBanner", banners)
        if (banners.length === 0) {
            out.push("fatalStopBanner not found")
            return out
        }
        const banner = banners[0]
        if (!banner.visible)
            out.push("fatalStopBanner not visible after sendRunFatalStopped")
        if (String(banner.text) !== fatalText)
            out.push("fatalStopBanner text mismatch: " + banner.text)
        if (String(popup.fatalStopMessage) !== fatalText)
            out.push("popup.fatalStopMessage not set from signal")

        return out
    }

    SendingPopup {
        id: popup
        anchors.fill: parent
    }
}

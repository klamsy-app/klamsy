import QtQuick
import QtQuick.Controls
import "../../../qml"
import "Checks.js" as Checks

// The Hugging Face fields under a pack's upload destination, scrolled into view.
Item {
    id: frame
    property bool ready: false

    function find(item, name) {
        if (!item)
            return null
        if (item.objectName === name)
            return item
        const lists = [item.children, item.contentData, item.contentItem ? [item.contentItem] : []]
        for (const list of lists) {
            for (let i = 0; list && i < list.length; ++i) {
                const found = find(list[i], name)
                if (found)
                    return found
            }
        }
        return null
    }

    function scrollTo(item) {
        for (let p = item.parent; p; p = p.parent) {
            if (p.contentY !== undefined && p.contentHeight !== undefined) {
                const y = item.mapToItem(p.contentItem, 0, 0).y
                p.contentY = Math.max(0, Math.min(y, p.contentHeight - p.height))
                return
            }
        }
    }

    function problems() {
        const out = Checks.problems(frame, [dlg])
        const block = find(dlg.contentItem, "huggingFaceSettings")
        if (!block) {
            out.push("huggingFaceSettings missing")
            return out
        }
        if (!block.visible)
            out.push("huggingFaceSettings hidden for the Hugging Face destination")
        const fields = []
        for (let i = 0; i < block.children.length; ++i) {
            const child = block.children[i]
            if (child.width > block.width + 1)
                out.push("Hugging Face field wider than its block")
            if (child.echoMode !== undefined)
                fields.push(child)
        }
        if (fields.length !== 2)
            out.push("expected the dataset and token fields, found " + fields.length)
        else if (fields[1].echoMode !== TextInput.Password)
            out.push("token field shows the token")
        return out
    }

    SettingsPage {
        id: dlg
        currentSection: "send"
    }

    Timer {
        interval: 200
        running: true
        onTriggered: {
            const block = frame.find(dlg.contentItem, "huggingFaceSettings")
            if (block)
                frame.scrollTo(block)
            frame.ready = true
        }
    }

    Component.onCompleted: {
        uploadManager.packDestinationById = Object.assign({}, uploadManager.packDestinationById,
                                                          { robo: "huggingface-dataset" })
        uploadManager.huggingFaceRepo = "field-team/ground-photos"
        uploadManager.huggingFaceToken = "hf_example"
        dlg.open()
        packManager.activate("robo")
    }
}

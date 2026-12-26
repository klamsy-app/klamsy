import "../.."
import ".."
import QtQuick
import QtQuick.Layouts

// Photo info from the photo screen's bottom row: the file, its size and what was found.
KSheet {
    id: sheet
    objectName: "photoInfoSheet"
    title: qsTr("Photo info")

    property string photoUrl
    property string packName
    property int objectCount: 0
    property var details: ({})

    function openFor(url, pack, count, anchor) {
        photoUrl = url
        packName = pack
        objectCount = count
        details = dataController.photoDetails(url)
        if (anchor)
            openFrom(anchor)
        else
            open()
    }

    function sizeText(bytes) {
        if (bytes >= 1024 * 1024)
            return qsTr("%1 MB").arg((bytes / (1024 * 1024)).toFixed(1))
        return qsTr("%1 KB").arg(Math.max(1, Math.round(bytes / 1024)))
    }

    readonly property var rows: {
        const d = sheet.details || {}
        if (!d.name)
            return [{ label: qsTr("File"), value: qsTr("The file is no longer on this device") }]
        const out = [{ label: qsTr("File"), value: d.name }]
        if (d.width > 0 && d.height > 0)
            out.push({ label: qsTr("Size"),
                       value: qsTr("%1 × %2 px · %3").arg(d.width).arg(d.height).arg(sheet.sizeText(d.bytes)) })
        else
            out.push({ label: qsTr("Size"), value: sheet.sizeText(d.bytes) })
        out.push({ label: qsTr("Date"), value: d.lastModified.toLocaleString(Qt.locale(), Locale.ShortFormat) })
        // Without a model nothing was searched for, so nothing was "found"
        if (sheet.packName) {
            out.push({ label: qsTr("Found"),
                       value: sheet.objectCount === 1 ? qsTr("1 thing") : qsTr("%1 things").arg(sheet.objectCount) })
            out.push({ label: qsTr("Model"), value: sheet.packName })
        } else {
            out.push({ label: qsTr("Boxes"), value: String(sheet.objectCount) })
        }
        out.push({ label: qsTr("Folder"), value: d.folder })
        return out
    }

    Repeater {
        model: sheet.rows
        ColumnLayout {
            required property var modelData
            Layout.fillWidth: true
            spacing: 2
            Text {
                text: modelData.label
                color: Theme.ink2
                font.pixelSize: Theme.fontCaption
                font.weight: Font.Bold
            }
            Text {
                Layout.fillWidth: true
                Layout.maximumWidth: {
                    if (!sheet.useTurnedLayout)
                        return 100000
                    return Math.max(Theme.tapTarget, sheet.laidPanelW - Theme.space4 * 2)
                }
                text: modelData.value
                textFormat: Text.PlainText // file names come from the device
                color: Theme.ink
                font.pixelSize: Theme.fontBody
                wrapMode: Text.WrapAnywhere
            }
        }
    }
}

import "../.."
import ".."
import QtQuick
import QtQuick.Layouts

// Open-source licences from About: the Qt version and a link to its source, then the
// third-party notices and the full GNU LGPL 3.0 and GPL 3.0 texts bundled with the app.
KSheet {
    id: sheet
    objectName: "licensesSheet"
    title: qsTr("Open-source licences")

    // Share of the window height given to the licence text, which scrolls.
    readonly property real textAreaShare: 0.4
    readonly property string qtVersionText: (typeof appQtVersion !== "undefined") ? appQtVersion : ""
    readonly property string qtSourceUrl: {
        const parts = sheet.qtVersionText.split(".")
        if (parts.length < 2)
            return "https://download.qt.io/archive/qt/"
        return "https://download.qt.io/archive/qt/" + parts[0] + "." + parts[1] + "/"
               + sheet.qtVersionText + "/single/"
    }
    readonly property var documents: [
        { label: qsTr("Notices"), file: "THIRD_PARTY_NOTICES.md", markdown: true },
        { label: "LGPL-3.0", file: "LGPL-3.0.txt", markdown: false },
        { label: "GPL-3.0", file: "GPL-3.0.txt", markdown: false }
    ]
    property int shownDocument: 0
    readonly property string shownText: (typeof licenseTexts !== "undefined")
                                        ? licenseTexts.text(sheet.documents[sheet.shownDocument].file)
                                        : ""
    readonly property real textMaxWidth: sheet.useTurnedLayout
                                         ? Math.max(Theme.tapTarget, sheet.laidPanelW - Theme.space4 * 2)
                                         : 100000

    onAboutToShow: {
        shownDocument = 0
        licenseFlick.contentY = 0
    }

    Text {
        Layout.fillWidth: true
        Layout.maximumWidth: sheet.textMaxWidth
        text: qsTr("This app uses Qt %1 under the GNU LGPL 3.0. Qt is linked dynamically, so you can replace it with your own build of the same Qt version. The Qt source code for this version is at %2.")
              .arg(sheet.qtVersionText)
              .arg("<a href=\"" + sheet.qtSourceUrl + "\">" + sheet.qtSourceUrl + "</a>")
        textFormat: Text.StyledText
        color: Theme.ink
        linkColor: Theme.primary
        font.pixelSize: Theme.fontBody
        wrapMode: Text.WordWrap
        onLinkActivated: function(link) { Qt.openUrlExternally(link) }
    }

    RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space2
        Repeater {
            model: sheet.documents
            KButton {
                required property var modelData
                required property int index
                objectName: "licensesShow" + index
                Layout.fillWidth: true
                variant: sheet.shownDocument === index ? "primary" : "outline"
                text: modelData.label
                onClicked: {
                    sheet.shownDocument = index
                    licenseFlick.contentY = 0
                }
            }
        }
    }

    Flickable {
        id: licenseFlick
        objectName: "licensesText"
        Layout.fillWidth: true
        Layout.maximumWidth: sheet.textMaxWidth
        Layout.preferredHeight: Math.round((sheet.parent ? sheet.parent.height : Theme.tapTarget)
                                           * sheet.textAreaShare)
        clip: true
        contentWidth: width
        contentHeight: licenseText.implicitHeight
        boundsBehavior: Flickable.StopAtBounds

        Text {
            id: licenseText
            width: licenseFlick.width
            text: sheet.shownText
            // The notices are Markdown (headings, tables, links); the licence texts are plain.
            textFormat: sheet.documents[sheet.shownDocument].markdown ? Text.MarkdownText
                                                                      : Text.PlainText
            color: Theme.ink
            linkColor: Theme.primary
            font.pixelSize: Theme.fontCaption
            // Long web addresses in the notices' tables break anywhere so the table fits the width.
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            // Web links open in the browser; links to files in the source tree do nothing here.
            onLinkActivated: function(link) {
                if (/^https?:\/\//.test(link))
                    Qt.openUrlExternally(link)
            }
        }
    }

    footer: RowLayout {
        Layout.fillWidth: true
        KButton {
            objectName: "licensesSheetOk"
            Layout.fillWidth: true
            variant: "primary"
            text: qsTr("OK")
            onClicked: sheet.close()
        }
    }
}

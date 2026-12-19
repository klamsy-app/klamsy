import "../.."
import ".."
import QtQuick
import QtQuick.Layouts

// About card from the ⋮ menu: name, version, build id, date and time, licence, project link,
// and a button that opens the open-source licences.
KSheet {
    id: sheet

    signal licensesRequested()
    objectName: "aboutSheet"
    title: qsTr("About %1").arg((typeof brandAppName !== "undefined" && brandAppName)
                                ? brandAppName : "Klamsy")

    readonly property string versionText: Qt.application.version || ""
    readonly property string buildIdText: (typeof appBuildId !== "undefined") ? appBuildId : ""
    readonly property string buildDateText: (typeof appBuildDate !== "undefined") ? appBuildDate : ""
    readonly property string buildTimeText: (typeof appBuildTime !== "undefined") ? appBuildTime : ""
    readonly property string licenseText: (typeof appLicense !== "undefined" && appLicense)
                                          ? appLicense : "Apache-2.0"
    readonly property string projectUrlText: (typeof appProjectUrl !== "undefined")
                                             ? appProjectUrl : ""

    readonly property var rows: {
        const name = (typeof brandAppName !== "undefined" && brandAppName)
                     ? brandAppName : "Klamsy"
        const out = [{ label: qsTr("App"), value: name }]
        if (sheet.versionText)
            out.push({ label: qsTr("Version"), value: sheet.versionText })
        if (sheet.buildIdText)
            out.push({ label: qsTr("Build"), value: sheet.buildIdText })
        if (sheet.buildDateText)
            out.push({ label: qsTr("Build date"),
                       value: sheet.buildTimeText
                              ? qsTr("%1, %2 UTC").arg(sheet.buildDateText).arg(sheet.buildTimeText)
                              : sheet.buildDateText })
        out.push({ label: qsTr("Licence"), value: sheet.licenseText })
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
                textFormat: Text.PlainText
                color: Theme.ink
                font.pixelSize: Theme.fontBody
                wrapMode: Text.WordWrap
            }
        }
    }

    ColumnLayout {
        Layout.fillWidth: true
        spacing: 2
        visible: sheet.projectUrlText.length > 0
        Text {
            text: qsTr("Project")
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
            text: "<a href=\"" + sheet.projectUrlText + "\">" + sheet.projectUrlText + "</a>"
            textFormat: Text.RichText
            color: Theme.ink
            linkColor: Theme.primary
            font.pixelSize: Theme.fontBody
            wrapMode: Text.WrapAnywhere
            onLinkActivated: function(link) { Qt.openUrlExternally(link) }
        }
    }

    footer: RowLayout {
        Layout.fillWidth: true
        spacing: Theme.space3
        KButton {
            objectName: "aboutSheetLicenses"
            Layout.fillWidth: true
            variant: "outline"
            text: qsTr("Licences")
            onClicked: sheet.licensesRequested()
        }
        KButton {
            objectName: "aboutSheetOk"
            Layout.fillWidth: true
            variant: "primary"
            text: qsTr("OK")
            onClicked: sheet.close()
        }
    }
}

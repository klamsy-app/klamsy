import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"

// Measures the design-system controls: 48 dp min height for buttons / field / switch row.
Item {
    id: frame

    function problems() {
        const out = []
        const minTap = 48
        function checkMin(name, item, minH) {
            if (!item)
                out.push(name + " missing")
            else if (item.height < minH)
                out.push(name + " height " + Math.round(item.height) + " < " + minH)
        }
        checkMin("KButton primary", primaryBtn, minTap)
        checkMin("KButton outline", outlineBtn, minTap)
        checkMin("KButton tonal", tonalBtn, minTap)
        checkMin("KButton icon", iconBtn, minTap)
        checkMin("KTextField field", fieldBox.field, minTap)
        checkMin("KSwitch", switchRow, minTap)
        if (chip.implicitHeight < 36)
            out.push("KChip height " + Math.round(chip.implicitHeight) + " < 36")
        if (listRow.implicitHeight < 52)
            out.push("KListRow height " + Math.round(listRow.implicitHeight) + " < 52")
        if (progress.height < 8)
            out.push("KProgress track too short")
        if (sheet.background && sheet.background.radius !== undefined
                && Math.round(sheet.background.radius) !== Theme.radiusSheet)
            out.push("KSheet radius " + sheet.background.radius + " != Theme.radiusSheet "
                     + Theme.radiusSheet)
        return out
    }

    ColumnLayout {
        anchors.fill: parent
        anchors.margins: 12
        spacing: 10

        KButton { id: primaryBtn; text: "Send"; variant: "primary"; Layout.fillWidth: true }
        KButton { id: outlineBtn; text: "Add a pack"; variant: "outline"; Layout.fillWidth: true }
        KButton { id: tonalBtn; text: "Skip tour"; variant: "tonal"; Layout.fillWidth: true }
        KButton { id: iconBtn; variant: "icon"; text: "+"; Layout.preferredWidth: 48 }
        KChip { id: chip; text: "Offline" }
        KSegmented {
            id: segments
            Layout.fillWidth: true
            model: ["Simple", "Full"]
        }
        KSwitch { id: switchRow; text: "Show confidence"; Layout.fillWidth: true }
        KTextField { id: fieldBox; label: "Server address"; text: "https://example"; Layout.fillWidth: true }
        KProgress { id: progress; label: "Uploading"; valueLabel: "8 of 12"; value: 0.66; Layout.fillWidth: true }
        KToast { id: toast; text: "Pack added"; actionText: "Use it"; Layout.fillWidth: true; opacity: 1 }
        KListRow { id: listRow; text: "cat"; note: "92%"; showSwatch: true; swatchColor: Theme.detectionColor(2); Layout.fillWidth: true }
        Item { Layout.fillHeight: true }
    }

    KSheet {
        id: sheet
        parent: frame
        title: "What is it?"
        visible: false
    }
}

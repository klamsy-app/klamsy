import "../.."
import ".."
import QtQuick
import QtQuick.Layouts

// Open photos from the device. On photo chrome (camera) it is the gallery tile from
// Camera.dc.html: a rounded square with the photo-ink outline.
KButton {
    id: openButton
    property bool tile: overPhoto

    variant: "icon"
    iconSource: "qrc:/icons/material/photo.svg"
    Accessible.name: qsTr("Open from gallery")
    implicitWidth: tile ? 52 : Theme.tapTarget
    implicitHeight: tile ? 52 : Theme.tapTarget
    Layout.preferredWidth: implicitWidth
    Layout.preferredHeight: implicitHeight
    Layout.alignment: Qt.AlignLeft

    Rectangle {
        anchors.fill: parent
        visible: openButton.tile
        radius: Theme.radiusControl
        color: "transparent"
        border.width: 2
        border.color: Theme.photoInk
    }

    // Main turns this off while an open or recognition runs; a capture locks the button too.
    property bool idle: true
    enabled: idle && !(typeof mainWindow !== "undefined" && mainWindow
                       && (mainWindow.captureDetectPending || mainWindow.captureHandoff))

    onClicked: {
        if (!enabled)
            return
        cleanModel = true;
        fileDialog.openFromPhotoCapture();
        mainImage.removeRectangles();
        showMessage(qsTr("Processing image(s)"))
        startProcessing();
    }
}

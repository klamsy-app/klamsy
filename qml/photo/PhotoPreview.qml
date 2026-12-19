import QtQuick
import QtMultimedia
import QtQuick.Layouts
import QtQuick.Dialogs

import Qt.labs.platform 1.1

Item {
    id: photoPreviewItem
    property alias source : photoPreview.source
    property alias preview : photoPreview
    //property bool previewAvailable : false

    signal closed

    Image {
        id: photoPreview
        anchors.fill: parent
        fillMode: Image.PreserveAspectFit // always shows the last captured image scaled to fit
        autoTransform: true
        onVisibleChanged: console.log("photoPreview (Image) visible:", visible)
        //visible: photoPreviewItem.previewAvailable
    }

    /*Canvas {
        id: canvas
        anchors.fill: parent
        //Layout.alignment: Qt.AlignHCenter | Qt.AlignVCenter
        visible: false
        onVisibleChanged: console.log("canvas (Canvas) visible:", visible)
        onPaint: {
            var ctx = getContext("2d");
            ctx.clearRect(0, 0, width, height);
            ctx.fillStyle = "white"; // set background color to white
            ctx.drawImage(photoPreview, 0, 0, width, height);
            var dataUrl = canvas.toDataURL("image/jpeg");
            //console.log(dataUrl);
        }
    }*/

    /*MouseArea {
        anchors.fill: parent
        onClicked: {
            parent.closed();
        }
    }*/
}

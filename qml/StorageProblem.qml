import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts 1.15

// Shown in place of the app when its database could not be brought up to date: the app does
// not work on the old one, so nothing is written to it
ApplicationWindow {
    visible: true
    width: 390
    height: 844

    ColumnLayout {
        anchors.centerIn: parent
        width: Math.min(parent.width - 48, 480)
        spacing: 16

        Label {
            objectName: "storageProblemText"
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("%1 could not update its data. Your photos and boxes are untouched.").arg(brandAppName)
                  + "\n\n"
                  + (storageDiskFull ? qsTr("Free some space on this device and open %1 again.").arg(brandAppName)
                                     : qsTr("Open %1 again. If this repeats, please report it.").arg(brandAppName))
        }
        Label {
            objectName: "storageCopyText"
            Layout.fillWidth: true
            visible: storageCopy !== ""
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            horizontalAlignment: Text.AlignHCenter
            text: qsTr("A copy of the data is kept here: %1").arg(storageCopy)
        }
        Button {
            Layout.alignment: Qt.AlignHCenter
            text: qsTr("Close")
            onClicked: Qt.quit()
        }
    }
}

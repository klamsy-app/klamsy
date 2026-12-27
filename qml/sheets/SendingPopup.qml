import "../.."
import ".."
import QtQuick 2.15
import QtQuick.Controls 2.15
import QtQuick.Layouts

Rectangle {
    property alias listViewModel: fileList.model
    id: sendingPopup
    anchors.fill: parent
    anchors.centerIn: parent
    visible: false
    clip: true

    color: Theme.surface

    property string fatalStopMessage: ""
    // Why the latest photo that did not go was refused: a red row alone says nothing
    property string failReason: ""

    function noteAnswer(answer, success) {
        if (!success && answer && answer.message)
            failReason = answer.message
    }

    // Where the system bars stand over the window
    property real topInset: 0
    property real bottomInset: 0
    property real leftInset: 0
    property real rightInset: 0

    function dismiss() {
        if (typeof controller !== "undefined" && controller && controller.sendRunActive)
            return
        controller.setCallbackCounterToZero() // Stop batch processing
        sendingPopup.fatalStopMessage = ""
        sendingPopup.failReason = ""
        sendingPopup.state = "initial"
        sendingPopup.close()
    }

    // What is under the list takes no touches through it
    MouseArea {
        anchors.fill: parent
        onWheel: (wheel) => wheel.accepted = true
    }

    signal repeatSend(var notFinishedFilesList);

    Connections {
        target: typeof controller !== "undefined" ? controller : null
        function onSendRunFatalStopped(message) {
            sendingPopup.fatalStopMessage = message
        }
        function onSendImageToSaveAnswerReady(answer, hash, success) {
            sendingPopup.noteAnswer(answer, success)
        }
        function onSendAnnotationToSaveAnswerReady(answer, hash, success) {
            sendingPopup.noteAnswer(answer, success)
        }
    }

    states: [
        State {
            name: "initial"
            StateChangeScript {
                script: {
                    fileList.model.clear();
                }
            }
        },
        State {
            name: "sendResized"
            StateChangeScript {
                script: {
                    console.log("Send resized images clicked")
                    fileList.model.clear();
                    qmlSendImagesMenuItemSignal(true);
                }
            }
        },
        State {
            name: "sendFull"
            StateChangeScript {
                script: {
                    console.log("Send full images clicked")
                    fileList.model.clear();
                    qmlSendImagesMenuItemSignal(false/*resized*/);
                }
            }
        },
        State {
            name: "sendAllFull"
            StateChangeScript {
                script: {
                    console.log("Send all full images clicked")
                    fileList.model.clear();
                    qmlSendAllImagesMenuItemSignal(false/*resized*/);
                }
            }
        },
        State {
            name: "sendSheet"
            StateChangeScript {
                script: {
                    console.log("Send sheet started")
                    fileList.model.clear();
                }
            }
        },
        State {
            name: "openFiles"
            StateChangeScript {
                script: {
                    console.log("Open Files clicked")
                    fileList.model.clear();
                }
            }
        }
    ]

    function close() {
        sendingPopup.visible = false;
    }

    function open() {
        sendingPopup.visible = true;
    }

    ColumnLayout{
        anchors.fill: parent
        anchors.topMargin: sendingPopup.topInset
        anchors.bottomMargin: sendingPopup.bottomInset
        anchors.leftMargin: sendingPopup.leftInset
        anchors.rightMargin: sendingPopup.rightInset
        spacing: 10 // Add some spacing between elements

        Text {
            id: header
            text: qsTr("Sending Files")
            font.pointSize: 20
            color: Theme.ink
            Layout.alignment: Qt.AlignHCenter
        }

        // Android stops an app that is left, and the send waits until it is back
        Label {
            objectName: "keepOpenLine"
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.rightMargin: 10
            visible: okButton.sending
            text: qsTr("Keep Klamsy open until all photos are sent.")
            horizontalAlignment: Text.AlignHCenter
            wrapMode: Text.WordWrap
            color: Theme.ink
        }

        Label {
            id: fatalBanner
            objectName: "fatalStopBanner"
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.rightMargin: 10
            visible: sendingPopup.fatalStopMessage.length > 0
            text: sendingPopup.fatalStopMessage
            textFormat: Text.PlainText // may quote a server or network error
            wrapMode: Text.WordWrap
            color: Theme.dark ? Theme.inkOnDanger : Theme.surface2
            padding: 8
            background: Rectangle {
                color: Theme.danger
                radius: 4
            }
        }

        Label {
            objectName: "failReasonLine"
            Layout.fillWidth: true
            Layout.leftMargin: 10
            Layout.rightMargin: 10
            // The stop banner already says why nothing more goes
            visible: sendingPopup.failReason.length > 0 && sendingPopup.fatalStopMessage.length === 0
            text: sendingPopup.failReason
            textFormat: Text.PlainText // may quote a server or network error
            wrapMode: Text.WrapAtWordBoundaryOrAnywhere
            color: Theme.ink
        }

        ScrollView {
            id: scrollView
            Layout.fillWidth: true
            Layout.fillHeight: true

            ListModel {
                id: sentFilesModel
            }

            Component {
                id: fileListDelegete
                Item{
                    width: fileList.width
                    height: 40
                    Layout.alignment: Qt.AlignRight | Qt.AlignHCenter
                    Rectangle {
                        anchors.fill: parent
                        border.color: "lightgray" // set the color of the border
                        border.width: 2 // set the width of the border

                        color: {
                            if (model.status === "start") {
                                return "white"; // Start of the process
                            } else if (model.status === "success") {
                                return "yellow"; // Uploaded a file
                            } else if (model.status === "successAnnotation") {
                                return "lightgreen"; // Success upon annotation
                            } else {
                                return "red"; // fail
                            }
                        }

                        Text {
                            text: model.fileName.length > 30 ? "..." + model.fileName.substring(model.fileName.length - 30) : model.fileName
                            elide: Text.ElideMiddle
                            anchors.verticalCenter: parent.verticalCenter
                            anchors.left: parent.left
                            anchors.leftMargin: 10
                            anchors.right: parent.right
                            anchors.rightMargin: 10
                        }

                        MouseArea {
                            anchors.fill: parent
                            onClicked: {
                                console.log("Full path of the file:", model.filePath)
                            }
                        }
                    }
                }
            }

            ListView {
                id: fileList
                anchors.fill: parent
                model: sentFilesModel
                spacing: 2

                delegate: fileListDelegete
            }
        }
        RowLayout{
            Layout.alignment: Qt.AlignBottom

            KButton {
                id: okButton
                // While the photos go, the one button stops them; then it closes the list
                readonly property bool sending: typeof controller !== "undefined" && controller !== null
                                                && controller.sendRunActive === true
                property bool asked: false
                objectName: "sendingOkButton"
                text: sending ? qsTr("Stop") : qsTr("OK")
                variant: "primary"
                enabled: !(sending && asked)
                Layout.alignment: Qt.AlignLeft
                onSendingChanged: asked = false
                onClicked: {
                    if (sending) {
                        asked = true
                        controller.stopSendRun()
                        return
                    }
                    sendingPopup.dismiss()
                }
                Layout.leftMargin: 10
            }
            Item {
                Layout.fillWidth: true
                //Layout.preferredWidth: parent.width / 2 - capture.width/2 // Adjust this value as needed
            }
            KButton {
                text: qsTr("Repeat")
                variant: "outline"
                enabled: false // Multiple repeat for all files cause crash, to be investigated
                Layout.rightMargin: 10
                onClicked: {
                    console.error("State is ", sendingPopup.state);
                    if (sendingPopup.state == "sendResized") {
                        fileList.model.clear(); // Clear current files and resend all from scratch TODO implement sending only yellow/white files
                        qmlSendImagesMenuItemSignal(true);
                    } else if (sendingPopup.state == "sendFull") {
                        fileList.model.clear();
                        qmlSendImagesMenuItemSignal(false);
                    } else if (sendingPopup.state == "sendAllFull") {
                        fileList.model.clear();
                        qmlSendAllImagesMenuItemSignal(false);
                    } else {
                        console.error("Unknown sendingPopup.state:", sendingPopup.state);
                    }
                }
            }
        }
    }
    // Function to open the popup with a specific state
    function openWithState(state) {
        sendingPopup.fatalStopMessage = ""
        sendingPopup.failReason = ""
        sendingPopup.open();
        sendingPopup.state = state;
    }
}

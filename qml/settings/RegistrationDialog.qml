import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts

// Modal registration (email + invite). Opens over any screen; late createUser /
// fetchUserSettings replies after dismiss are ignored via requestToken.
Popup {
    id: dialog
    // Keep clear of the status and navigation bars (edge-to-edge)
    topMargin: systemBarsInsets.top
    bottomMargin: systemBarsInsets.bottom
    leftMargin: systemBarsInsets.left
    rightMargin: systemBarsInsets.right
    objectName: "registrationDialog"
    modal: true
    dim: true
    focus: true
    closePolicy: Popup.CloseOnEscape
    anchors.centerIn: parent
    width: parent ? Math.min(400, parent.width * 0.9) : 400
    padding: 16

    Overlay.modal: Rectangle {
        color: Theme.photoScrim
    }

    // Shown above the fields when opened from Send (or other cloud actions).
    property string reasonText: ""
    // Bumped on each open; async replies ignore stale tokens after dismiss.
    property int requestToken: 0
    property int activeToken: 0
    property int _pendingToken: 0

    property bool isEmailValid: false
    property bool isInviteValid: false
    property bool processing: false

    readonly property string normalizedEmail: emailField.text.trim().toLowerCase()

    signal registered()
    signal cancelled()

    function openWithReason(reason) {
        reasonText = reason || ""
        requestToken += 1
        activeToken = requestToken
        _pendingToken = 0
        processing = false
        inviteField.text = ""
        emailField.text = SettingsManager.email ? SettingsManager.email : ""
        isEmailValid = validateEmail(emailField.text)
        isInviteValid = false
        open()
    }

    // Close without success; onClosed emits cancelled() while activeToken is still set.
    function abandon() {
        processing = false
        close()
    }

    function validateEmail(email) {
        var emailPattern = /^[a-zA-Z0-9._%+-]+@[a-zA-Z0-9.-]+\.[a-zA-Z]{2,}$/
        return emailPattern.test(email)
    }

    function validateInvite(invite) {
        return invite.length > 0
    }

    onClosed: {
        // Invalidate in-flight replies; emit cancelled unless registered() cleared the token.
        if (activeToken !== 0) {
            requestToken += 1
            activeToken = 0
            cancelled()
        }
    }

    background: Rectangle {
        color: Theme.surface
        radius: 4
        border.color: Theme.edge
    }

    contentItem: ColumnLayout {
        spacing: 10

        Label {
            Layout.fillWidth: true
            wrapMode: Text.WordWrap
            textFormat: Text.PlainText
            visible: dialog.reasonText.length > 0
            text: dialog.reasonText
            font.bold: true
        }

        Label {
            Layout.fillWidth: true
            text: qsTr("Processing …")
            visible: dialog.processing
        }

        KLineField {
            id: emailField
            placeholderTextColor: Theme.ink2
            Layout.fillWidth: true
            inputMethodHints: Qt.ImhEmailCharactersOnly | Qt.ImhNoAutoUppercase | Qt.ImhNoPredictiveText
            placeholderText: qsTr("Enter your email")
            enabled: !dialog.processing
            color: dialog.isEmailValid ? "green" : "red"
            onTextChanged: dialog.isEmailValid = dialog.validateEmail(text)
            onPreeditTextChanged: Qt.inputMethod.commit()
        }

        KLineField {
            id: inviteField
            placeholderTextColor: Theme.ink2
            Layout.fillWidth: true
            placeholderText: qsTr("Enter your invite")
            enabled: !dialog.processing
            color: dialog.isInviteValid ? "green" : "red"
            onTextChanged: dialog.isInviteValid = dialog.validateInvite(text)
        }

        RowLayout {
            Layout.alignment: Qt.AlignHCenter
            spacing: 10

            KButton {
                text: qsTr("Register")
                variant: "primary"
                enabled: dialog.isEmailValid && dialog.isInviteValid && !dialog.processing
                onClicked: {
                    dialog.processing = true
                    const token = dialog.activeToken
                    // Set before registerUser: createUser may invoke the callback before return
                    // when the cloud endpoint is empty.
                    dialog._pendingToken = token
                    dataController.registerUser(dialog.normalizedEmail, inviteField.text,
                                                dialog.normalizedEmail, token)
                }
            }

            KButton {
                text: qsTr("Cancel")
                variant: "outline"
                enabled: !dialog.processing
                onClicked: dialog.abandon()
            }
        }
    }

    PopupMessage {
        id: errorPopup
    }

    Connections {
        target: dataController
        function onUserCreationFinished(success, message, referralCode, requestId) {
            if (requestId !== dialog._pendingToken || dialog._pendingToken !== dialog.activeToken
                    || dialog.activeToken === 0)
                return
            if (!success) {
                dialog.processing = false
                errorPopup.popupDialogText = message
                errorPopup.popupDialogTitle = qsTr("Error")
                errorPopup.open()
                return
            }
            SettingsManager.setEmail(dialog.normalizedEmail)
            SettingsManager.setUserReferralCodeHash(referralCode)
            SettingsManager.setUserName(dialog.normalizedEmail)
            SettingsManager.saveSettings()
            if (!AppFeatures.settingsSync) {
                dialog.finishSettingsFetch(true, "", requestId)
                return
            }
            // fromMain=true → overrideAll=false: keep local settings; apply only server override flags.
            dataController.fetchUserSettings(dialog.normalizedEmail, true /*fromMain*/,
                                             dialog._pendingToken)
        }
        function onSettingsSynced(success, message, requestId) {
            finishSettingsFetch(success, message, requestId)
        }
        function onFetchSettingsFromMainFinished(success, message, requestId) {
            finishSettingsFetch(success, message, requestId)
        }
    }

    function finishSettingsFetch(success, message, requestId) {
        if (requestId !== dialog._pendingToken || dialog._pendingToken !== dialog.activeToken
                || dialog.activeToken === 0)
            return
        dialog.processing = false
        if (!success) {
            errorPopup.popupDialogText = message
            errorPopup.popupDialogTitle = qsTr("Error")
            errorPopup.open()
            return
        }
        const token = dialog.activeToken
        dialog.activeToken = 0
        dialog.close()
        if (token === dialog._pendingToken) {
            dialog.registered()
            if (AppFeatures.classListSync)
                dataController.fetchObjectsInfo()
        }
    }
}

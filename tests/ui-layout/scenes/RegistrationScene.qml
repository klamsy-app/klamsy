import QtQuick
import "../../../qml/settings"

// Sign-in finishes after the account is created; settings and the class list are asked for only
// from a brand cloud that has them.
Item {
    id: frame
    width: 412
    height: 915

    property bool done: false

    function problems() {
        const out = []
        dialog.registered.connect(function() { frame.done = true })
        dialog.openWithReason("")
        dataController.requests = []
        dialog._pendingToken = dialog.activeToken
        dialog.processing = true
        dataController.userCreationFinished(true, "", "code", dialog.activeToken)
        const expected = []
        if (AppFeatures.settingsSync)
            expected.push("userSettings")
        if (AppFeatures.classListSync)
            expected.push("classList")
        const got = dataController.requests.join(",")
        if (got !== expected.join(","))
            out.push("requests after sign-in: got '" + got + "', expected '" + expected.join(",") + "'")
        if (!done || dialog.processing || dialog.activeToken !== 0)
            out.push("sign-in did not finish")
        return out
    }

    RegistrationDialog {
        id: dialog
    }
}

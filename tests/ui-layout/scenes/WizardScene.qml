import QtQuick
import QtQuick.Controls
import "../../../qml"
import "Checks.js" as Checks

Item {
    id: frame
    property int step: 0
    function problems() { return Checks.problems(frame, [dlg]) }

    CloudPackWizard { id: dlg }
    Component.onCompleted: {
        dlg.open() // opening goes back to the first step
        dlg.step = frame.step
    }
}

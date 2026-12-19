import QtQuick
import QtQuick.Controls
import "../../../qml"
import "Checks.js" as Checks

Item {
    id: frame
    function problems() { return Checks.problems(frame, [dlg]) }

    ClassPropertiesDialog { id: dlg }
    Component.onCompleted: dlg.openFor("robo", { classId: 17, original: "vest", alias: "жилет",
                                                 description: "", infoUrl: "" })
}

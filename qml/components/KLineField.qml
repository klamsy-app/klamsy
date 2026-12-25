import "../.."
import ".."
import QtQuick
import QtQuick.Controls

// A one-line field whose outline can be seen: the Material one is under 3:1 against the surfaces
TextField {
    id: field

    placeholderTextColor: Theme.ink2

    Binding {
        target: field.background
        property: "outlineColor"
        value: Theme.edge
        when: !!field.background && field.background.outlineColor !== undefined && !field.hovered
    }
}

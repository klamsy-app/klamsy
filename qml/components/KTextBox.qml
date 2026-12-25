import "../.."
import ".."
import QtQuick
import QtQuick.Controls

// A field of several lines whose outline can be seen: the Material one is under 3:1 against the surfaces
TextArea {
    id: field

    placeholderTextColor: Theme.ink2

    Binding {
        target: field.background
        property: "outlineColor"
        value: Theme.edge
        when: !!field.background && field.background.outlineColor !== undefined && !field.hovered
    }
}

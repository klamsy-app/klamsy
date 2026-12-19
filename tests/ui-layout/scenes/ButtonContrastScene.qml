import QtQuick
import QtQuick.Layouts
import "../../../qml"

// Every KButton style used in the app keeps its label readable on its fill, in the light and the
// dark theme. A style with no fill is measured on what sits behind it: the photo chrome for
// overPhoto, otherwise the sheet surface and the page background.
Item {
    id: frame

    // WCAG AA for body text
    readonly property real minContrast: 4.5

    function channel(value) {
        return value <= 0.03928 ? value / 12.92 : Math.pow((value + 0.055) / 1.055, 2.4)
    }

    function luminance(c) {
        return 0.2126 * channel(c.r) + 0.7152 * channel(c.g) + 0.0722 * channel(c.b)
    }

    function contrast(a, b) {
        const la = luminance(a)
        const lb = luminance(b)
        return (Math.max(la, lb) + 0.05) / (Math.min(la, lb) + 0.05)
    }

    function backdrops(button) {
        const fill = button.background.color
        if (fill.a > 0)
            return [fill]
        return button.overPhoto ? [Theme.photoChrome] : [Theme.surface, Theme.background]
    }

    function problems() {
        const out = []
        const saved = Theme.colorScheme
        for (const scheme of ["Light", "Dark"]) {
            Theme.setColorScheme(scheme)
            for (let i = 0; i < buttons.children.length; i++) {
                const button = buttons.children[i]
                for (const backdrop of backdrops(button)) {
                    const ratio = contrast(button.contentColor, backdrop)
                    if (ratio < minContrast)
                        out.push(scheme + " " + button.objectName + ": label " + button.contentColor
                                 + " on " + backdrop + " contrast " + ratio.toFixed(2)
                                 + " < " + minContrast)
                }
            }
        }
        Theme.setColorScheme(saved)
        return out
    }

    ColumnLayout {
        id: buttons
        anchors.fill: parent
        anchors.margins: 12

        KButton { objectName: "primary"; text: "Send"; variant: "primary" }
        KButton { objectName: "primary danger"; text: "Remove"; variant: "primary"; danger: true }
        KButton { objectName: "outline"; text: "Cancel"; variant: "outline" }
        KButton { objectName: "tonal"; text: "Skip tour"; variant: "tonal" }
        KButton { objectName: "tonal overPhoto"; text: "Select all"; variant: "tonal"; overPhoto: true }
        KButton { objectName: "icon overPhoto"; text: "+"; variant: "icon"; overPhoto: true }
    }
}

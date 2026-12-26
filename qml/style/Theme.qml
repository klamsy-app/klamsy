pragma Singleton
import QtQuick
import QtCore
import BrandLayer 1.0

// Design tokens. Colours, radii, mascot flag and detection palette come from BrandTheme
// (brand/<name>/theme.json, or Klamsy defaults). dark follows System/Light/Dark.
QtObject {
    id: theme

    // System | Light | Dark — stored in QSettings (Appearance/colorScheme)
    property string colorScheme: "System"

    // Settings as a property (QtObject has no default property for child items)
    property Settings appearanceSettings: Settings {
        category: "Appearance"
        property alias colorScheme: theme.colorScheme
    }

    function setColorScheme(value) {
        theme.colorScheme = value
    }

    readonly property bool dark: {
        if (colorScheme === "Light")
            return false
        if (colorScheme === "Dark")
            return true
        return Qt.styleHints.colorScheme === Qt.ColorScheme.Dark
    }

    readonly property bool mascot: BrandTheme.mascot
    readonly property string fontFamily: BrandTheme.fontFamily

    // --- Colours (light / dark) ---
    readonly property color background: dark ? BrandTheme.darkColor("background") : BrandTheme.lightColor("background")
    readonly property color surface: dark ? BrandTheme.darkColor("surface") : BrandTheme.lightColor("surface")
    readonly property color surface2: dark ? BrandTheme.darkColor("surface2") : BrandTheme.lightColor("surface2")
    readonly property color outline: dark ? BrandTheme.darkColor("outline") : BrandTheme.lightColor("outline")
    readonly property color ink: dark ? BrandTheme.darkColor("ink") : BrandTheme.lightColor("ink")
    readonly property color ink2: dark ? BrandTheme.darkColor("ink2") : BrandTheme.lightColor("ink2")
    // The edge of a dialog or a field: 3:1 and more against the surfaces, which outline, the
    // colour of dividers, does not reach
    readonly property color edge: Qt.tint(surface, Qt.alpha(ink2, 0.7))
    readonly property color primary: dark ? BrandTheme.darkColor("primary") : BrandTheme.lightColor("primary")
    onPrimaryChanged: BrandTheme.setLinkColor(primary)
    onColorSchemeChanged: BrandTheme.askSystemForColorScheme(colorScheme)
    Component.onCompleted: {
        BrandTheme.setLinkColor(primary)
        BrandTheme.askSystemForColorScheme(colorScheme)
    }
    readonly property color inkOnPrimary: dark ? BrandTheme.darkColor("onPrimary") : BrandTheme.lightColor("onPrimary")
    readonly property color bracket: dark ? BrandTheme.darkColor("bracket") : BrandTheme.lightColor("bracket")
    readonly property color danger: dark ? BrandTheme.darkColor("danger") : BrandTheme.lightColor("danger")
    // Red text and lines on the app's own surfaces; danger itself is for fills
    readonly property color dangerText: dark ? BrandTheme.darkColor("dangerText") : BrandTheme.lightColor("dangerText")
    // Text and icons on a danger fill: the light theme's onPrimary, whatever the app theme is
    readonly property color inkOnDanger: BrandTheme.lightColor("onPrimary")
    // Camera and photo screens always sit on photo chrome, in both themes
    readonly property color photoChrome: BrandTheme.lightColor("photoChrome")
    // Text and icons on photo chrome: the dark theme's inks, whatever the app theme is
    readonly property color photoInk: BrandTheme.darkColor("ink")
    readonly property color photoInk2: BrandTheme.darkColor("ink2")
    // Chips and tiles on photo chrome: the dark theme's surface2, whatever the app theme is
    readonly property color photoSurface: BrandTheme.darkColor("surface2")
    // Ink on detection label pills (passes 4.5:1 on every detection swatch)
    readonly property color detectionLabelInk: "#1A120C"
    // 1 dp halo around detection strokes
    readonly property color detectionHalo: "#80000000"
    // Dim overlay on photo chrome controls
    readonly property color photoScrim: "#99000000"
    // Band behind thumbnail strip / annotate toolbar when the photo runs under it
    // (photo chrome colour at this opacity, down to the window edge).
    readonly property real photoUnderChromeScrimOpacity: 0.85
    // Brief viewfinder flash when the shutter fires
    readonly property color captureFlash: "#E6FFFFFF"
    // Shutter inner disc while pressed / while the still is being taken
    readonly property color shutterPressed: "#B3FFFFFF"
    // Opaque cover while a dialog releases the portrait lock (hides landscape re-layout)
    readonly property color dialogBackdrop: background

    // --- Radii (dp) ---
    readonly property int radiusSmall: BrandTheme.radiusSmall
    readonly property int radiusControl: BrandTheme.radiusControl
    readonly property int radiusCard: BrandTheme.radiusCard
    readonly property int radiusSheet: BrandTheme.radiusSheet

    // --- Spacing (dp) ---
    readonly property int space1: 4
    readonly property int space2: 8
    readonly property int space3: 12
    readonly property int space4: 16
    readonly property int space5: 24
    readonly property int space6: 32
    // Minimum control / tap height (buttons, fields, switch row)
    readonly property int tapTarget: 48

    // --- Type sizes (dp) ---
    readonly property int fontDisplay: 28
    readonly property int fontTitle: 20
    readonly property int fontBody: 16
    readonly property int fontLabel: 14
    readonly property int fontCaption: 12

    // --- Detection colours (12 classes; index wraps; class 12+ uses a dashed stroke) ---
    readonly property var detectionColors: BrandTheme.detectionColors

    function detectionColor(classId) {
        const n = BrandTheme.detectionColorCount()
        if (n === 0)
            return bracket
        const id = Number(classId)
        const index = (isFinite(id) ? Math.trunc(id) : 0) % n
        return BrandTheme.detectionColorAt(index < 0 ? index + n : index)
    }

    function detectionDashed(classId) {
        const id = Number(classId)
        if (!isFinite(id))
            return false
        return Math.trunc(id) >= BrandTheme.detectionColorCount()
    }
}

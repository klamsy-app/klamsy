pragma Singleton
import QtQuick

// Fade/slide/scale durations for UI motion. Zero when the system asks to remove animations.
QtObject {
    readonly property int durationMs: Qt.styleHints.reduceAnimations ? 0 : 200
    readonly property int fastMs: Qt.styleHints.reduceAnimations ? 0 : 150
    readonly property int slowMs: Qt.styleHints.reduceAnimations ? 0 : 250
}

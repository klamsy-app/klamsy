pragma Singleton
import QtQuick

// Visual suite: motion durations are zero so grabs settle immediately and stay deterministic.
QtObject {
    readonly property int durationMs: 0
    readonly property int fastMs: 0
    readonly property int slowMs: 0
}

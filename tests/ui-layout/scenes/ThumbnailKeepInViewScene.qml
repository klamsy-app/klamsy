import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../../../qml"

// Thumbnail strip keeps the current photo in view across a 390→844→390 width change.
Item {
    id: frame
    width: 390
    height: 844
    property bool ready: false
    property var collectedProblems: []

    readonly property int thumbSize: 50
    readonly property int targetIndex: 12

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome
    }

    ListView {
        id: imageListView
        objectName: "photoThumbnailList"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.bottom: parent.bottom
        height: frame.thumbSize
        orientation: ListView.Horizontal
        clip: true
        model: ListModel {}
        delegate: Rectangle {
            width: frame.thumbSize
            height: frame.thumbSize
            color: index === imageListView.currentIndex ? Theme.bracket : Theme.surface2
            border.color: Theme.outline
            Text {
                anchors.centerIn: parent
                text: index + 1
                color: Theme.ink
                font.pixelSize: Theme.fontCaption
            }
        }

        function ensureInView() {
            if (currentIndex < 0)
                return
            positionViewAtIndex(currentIndex, ListView.Contain)
        }

        onWidthChanged: Qt.callLater(ensureInView)
        onCurrentIndexChanged: Qt.callLater(ensureInView)
    }

    function currentVisible() {
        if (imageListView.currentIndex < 0 || !imageListView.itemAtIndex)
            return false
        const item = imageListView.itemAtIndex(imageListView.currentIndex)
        if (!item)
            return false
        const p = item.mapToItem(imageListView, 0, 0)
        return p.x >= -1 && p.x + item.width <= imageListView.width + 1
    }

    function problems() {
        if (!ready)
            return ["ThumbnailKeepInView checks not finished"]
        return collectedProblems
    }

    Timer {
        id: stepTimer
        interval: 60
        running: true
        repeat: false
        property var out: []
        property int phase: 0

        onTriggered: {
            if (phase === 0) {
                for (let i = 0; i < 15; ++i)
                    imageListView.model.append({ "n": i })
                imageListView.currentIndex = frame.targetIndex
                imageListView.ensureInView()
                phase = 1
                stepTimer.interval = 80
                stepTimer.start()
                return
            }
            if (phase === 1) {
                if (!currentVisible())
                    out.push("current thumb not visible at 390 before resize")
                frame.width = 844
                frame.height = 390
                phase = 2
                stepTimer.start()
                return
            }
            if (phase === 2) {
                imageListView.ensureInView()
                phase = 3
                stepTimer.start()
                return
            }
            if (phase === 3) {
                if (!currentVisible())
                    out.push("current thumb not visible at 844 after widen")
                frame.width = 390
                frame.height = 844
                phase = 4
                stepTimer.start()
                return
            }
            if (phase === 4) {
                imageListView.ensureInView()
                phase = 5
                stepTimer.start()
                return
            }
            if (!currentVisible())
                out.push("current thumb not visible after 390→844→390")
            if (imageListView.currentIndex !== frame.targetIndex)
                out.push("currentIndex drifted to " + imageListView.currentIndex)
            collectedProblems = out
            ready = true
        }
    }
}

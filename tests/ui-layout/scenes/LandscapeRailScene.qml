import QtQuick
import QtQuick.Controls
import "../../../qml"

// Landscape camera + annotate: controls sit on side rails, not only a bottom band.
Item {
    id: frame
    width: 915
    height: 412

    function findNamed(root, name, out) {
        if (!root)
            return out
        if (root.objectName === name)
            out.push(root)
        const kids = root.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i)
                findNamed(kids[i], name, out)
        }
        return out
    }

    Rectangle {
        anchors.fill: parent
        color: Theme.photoChrome

        // Stand-in media stage: starts at the left chrome column (viewStart).
        Rectangle {
            objectName: "cameraMediaStage"
            anchors.left: leftRail.right
            anchors.right: rightRail.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            color: Theme.surface2
        }

        Item {
            id: leftRail
            objectName: "cameraLeftRail"
            anchors.left: parent.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 64
            Rectangle {
                anchors.fill: parent
                color: Theme.photoChrome
            }
        }

        Item {
            id: rightRail
            objectName: "cameraRightRail"
            anchors.right: parent.right
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 72
            Rectangle {
                anchors.fill: parent
                color: Theme.photoChrome
                opacity: 0.55
            }
        }

        // Thumbnails sit in a strip next to the right annotate column (not mid-left).
        Item {
            objectName: "photoThumbnailRail"
            anchors.right: rightRail.left
            anchors.top: parent.top
            anchors.bottom: parent.bottom
            width: 50
        }

        AnnotateToolbar {
            id: toolbar
            anchors.fill: rightRail
            landscape: true
        }
    }

    function problems() {
        const out = []
        for (const name of ["cameraLeftRail", "cameraRightRail", "photoThumbnailRail",
                            "photoActionsButton"]) {
            const found = []
            findNamed(frame, name, found)
            if (found.length === 0)
                out.push(name + " missing in landscape")
        }
        // Toolbar should sit in the right rail, not a full-width bottom strip.
        if (toolbar.width > 200)
            out.push("landscape annotate toolbar wider than side rail: " + Math.round(toolbar.width))
        if (toolbar.height < frame.height * 0.5)
            out.push("landscape annotate toolbar should fill the side rail height")
        return out
    }
}

import QtQuick
import QtQuick.Controls
import QtQuick.Controls.Material
import "../../qml"

// ApplicationWindow so Qt Quick Controls Overlay is real and grabWindow includes
// upright Menu / Popup / Dialog content (QQuickView alone does not).
ApplicationWindow {
    id: host
    property string variant: "default"
    property string colorScheme: "Light"
    property url sceneUrl
    property var sceneProps: ({})

    readonly property bool ready: sceneRoot && sceneRoot.ready === true
    readonly property alias sceneRoot: loader.item
    // Expose the real ApplicationWindow Overlay so scenes / popupHost can use it
    // (Overlay.overlay is sometimes null on Loader children in offscreen tests).
    readonly property Item windowOverlay: Overlay.overlay

    width: 390
    height: 844
    visible: false
    title: "visual-host"
    color: "#000000"

    // The same Material attached values as Main.qml, so plain controls take the
    // brand colours and the scheme under test, as they do in the app
    Material.theme: Theme.dark ? Material.Dark : Material.Light
    Material.accent: Theme.primary
    Material.primary: Theme.primary
    Material.background: Theme.surface
    Material.foreground: Theme.ink

    Loader {
        id: loader
        anchors.fill: parent
        onLoaded: applySceneProps()
        onStatusChanged: {
            if (status === Loader.Error)
                console.warn("VisualHost Loader error:", sourceComponent
                             ? sourceComponent.errorString() : "(no component)")
        }
    }

    onSceneUrlChanged: {
        if (sceneUrl && sceneUrl !== loader.source)
            loader.source = sceneUrl
    }

    onVariantChanged: {
        if (loader.item && loader.item.variant !== undefined)
            loader.item.variant = variant
    }

    onColorSchemeChanged: {
        if (loader.item && loader.item.colorScheme !== undefined)
            loader.item.colorScheme = colorScheme
    }

    function applySceneProps() {
        const item = loader.item
        if (!item)
            return
        if (item.variant !== undefined)
            item.variant = host.variant
        if (item.colorScheme !== undefined)
            item.colorScheme = host.colorScheme
        const props = host.sceneProps
        if (props) {
            for (const key in props) {
                if (item.hasOwnProperty(key) || item[key] !== undefined)
                    item[key] = props[key]
            }
        }
        item.width = host.width
        item.height = host.height
    }

    function itemLooksOpen(item) {
        if (!item)
            return false
        if (item.visible === false || item.opacity === 0)
            return false
        if (item.width < 1 || item.height < 1)
            return false
        if (item.opened === false && item.opened !== undefined)
            return false
        return true
    }

    function findNamed(item, name, requireOpen) {
        if (!item || !name)
            return null
        if (item.objectName === name) {
            if (!requireOpen || itemLooksOpen(item))
                return item
        }
        if (item.contentItem) {
            const inContent = findNamed(item.contentItem, name, requireOpen)
            if (inContent)
                return inContent
        }
        // Dialog / Page chrome lives outside contentItem.
        if (item.footer) {
            const inFooter = findNamed(item.footer, name, requireOpen)
            if (inFooter)
                return inFooter
        }
        if (item.header) {
            const inHeader = findNamed(item.header, name, requireOpen)
            if (inHeader)
                return inHeader
        }
        if (item.background) {
            const inBg = findNamed(item.background, name, requireOpen)
            if (inBg)
                return inBg
        }
        if (item.contentData) {
            for (let d = 0; d < item.contentData.length; ++d) {
                const found = findNamed(item.contentData[d], name, requireOpen)
                if (found)
                    return found
            }
        }
        const kids = item.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i) {
                const found = findNamed(kids[i], name, requireOpen)
                if (found)
                    return found
            }
        }
        // ListView/Repeater expose itemAt(index); skip types that need more args.
        if (item.count !== undefined && typeof item.itemAt === "function"
                && item.itemAt.length <= 1) {
            for (let i = 0; i < item.count; ++i) {
                let row = null
                try {
                    row = item.itemAt(i)
                } catch (e) {
                    break
                }
                const found = findNamed(row, name, requireOpen)
                if (found)
                    return found
            }
        }
        return null
    }

    // Search Overlay first (Popup / Dialog / Menu), then the scene tree.
    // Prefer items that look open so closed sheets with the same objectName are skipped.
    function findTarget(name) {
        let found = null
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            found = findNamed(Overlay.overlay, name, true)
        if (found)
            return found
        found = findNamed(loader.item, name, true)
        if (found)
            return found
        if (typeof Overlay !== "undefined" && Overlay.overlay)
            found = findNamed(Overlay.overlay, name, false)
        if (found)
            return found
        return findNamed(loader.item, name, false)
    }
}

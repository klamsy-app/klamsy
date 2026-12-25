import "../.."
import ".."
import QtQuick
import QtQuick.Controls
import QtQuick.Layouts
import "../components/RotatedAnchor.js" as RotatedAnchor
import "../components/LetterIndex.js" as LetterIndex

// Label editor for an annotation box. Portrait: bottom sheet (≤70% of the screen).
// Turned: upright centred overlay. Tapping a class saves and closes; Delete is quiet
// text on the right; Cancel is tap outside / Back. Portrait uses a search field when
// the list is long; turned uses a first-letter strip when the list does not fit.
Popup {
    id: root
    objectName: "annotationEditorDialog"
    // Full-window overlay; safe-area insets are applied when placing the panel.
    topMargin: 0
    bottomMargin: 0
    leftMargin: 0
    rightMargin: 0
    property var names: ({})
    // A name that no class has can become one
    property bool allowNewClass: false
    signal createRequested(string name)
    // What the model takes the new box for; offered first, never chosen by itself
    property int guessedClassId: -1
    property string guessText: ""
    signal guessChosen(int classId)
    signal deleteRequested()
    signal saveRequested()
    signal saveAndPreviousRequested()
    signal saveAndNextRequested()

    property int openRotation: 0
    property real laidBoxX: 0
    property real laidBoxY: 0
    property real laidBoxW: 300
    property real laidBoxH: 400
    property real laidPanelW: 300
    property real laidPanelH: 400
    property real laidPanelRotation: 0
    property string highlightedLetter: ""
    // Held sideways there is no room to type beside the keyboard, which stays portrait, so
    // naming a new class turns the sheet upright until it closes
    property bool typingNewClass: false
    readonly property bool useTurnedLayout: openRotation !== 0
    readonly property int liveDeviceRotation: {
        if (typeof deviceOrientation === "undefined" || !deviceOrientation)
            return 0
        return RotatedAnchor.liveRotation(deviceOrientation)
    }

    readonly property int classCount: {
        const n = names || {}
        return Object.keys(n).length
    }
    readonly property bool showClassSearch: !useTurnedLayout && (allowNewClass || classCount > 12)
    // What the typed text would be as a new class; empty while it cannot be one
    readonly property string newClassName: {
        const typed = classSearch.displayText.replace(/\s+/g, " ").trim()
        if (!allowNewClass || !showClassSearch || typed.length === 0
                || classList.model.nameIn(names || {}, typed))
            return ""
        return typed
    }
    readonly property var sortedClassNames: LetterIndex.sortedDisplayTexts(names)
    readonly property var letterIndexLetters: LetterIndex.letterSet(sortedClassNames)
    // Letter touch targets stay at least 40 dp (Theme has no smaller tap size).
    readonly property int letterIndexTarget: 40
    readonly property int searchFieldHeight: showClassSearch ? (Theme.tapTarget + Theme.space2) : 0
    readonly property bool offerNewClass: useTurnedLayout && allowNewClass
    readonly property int createRowHeight: (offerNewClass || newClassName !== "")
                                           ? (Theme.tapTarget + Theme.space2) : 0
    readonly property int headerChromeHeight: Theme.space5 + Theme.tapTarget + searchFieldHeight
                                              + createRowHeight + guessRowHeight + Theme.space2
    readonly property int guessRowHeight: guessText !== "" ? (Theme.tapTarget + Theme.space2) : 0
    readonly property int maxSheetFraction: 70
    readonly property bool showLetterIndex: {
        if (!useTurnedLayout || classCount <= 0)
            return false
        const listArea = Math.max(0, laidPanelH - headerChromeHeight - Theme.space2 * 2)
        return classCount * Theme.tapTarget > listArea
    }

    visible: false
    property alias classListCurrentIndex: classList.currentIndex
    property alias classListModel: classList.model
    property alias classListView: classList
    parent: Overlay.overlay
    modal: true
    dim: true
    focus: true
    // Outside taps use the scrim; Back/Escape close here (and Main.onClosing).
    closePolicy: Popup.NoAutoClose
    padding: 0

    Overlay.modal: Rectangle {
        color: Theme.photoScrim
    }

    width: parent ? parent.width : 390
    height: parent ? parent.height : 844
    x: 0
    y: 0

    background: Rectangle {
        color: "transparent"
        radius: useTurnedLayout ? 0 : Theme.radiusSheet
    }

    function contentHeightFor(panelW, maxH) {
        const listRows = Math.max(1, classCount)
        const rowH = Theme.tapTarget
        const listWanted = Math.min(listRows * rowH + Theme.space2 * 2, maxH - headerChromeHeight)
        return Math.min(maxH, headerChromeHeight + Math.max(rowH * 3, listWanted) + Theme.space4)
    }

    // Where the on-screen keyboard is, in the window's coordinates; empty while it is hidden
    property rect keyboardArea: Qt.inputMethod.visible ? Qt.inputMethod.keyboardRectangle
                                                       : Qt.rect(0, 0, 0, 0)
    // How much of the window the keyboard covers; none where the window itself shrinks for it
    readonly property real keyboardCover: {
        if (!parent || keyboardArea.height <= 0 || keyboardArea.y <= 0)
            return 0
        return Math.max(0, parent.height - keyboardArea.y)
    }

    readonly property int portraitBottomGap: {
        const bars = typeof systemBarsInsets !== "undefined" && systemBarsInsets
                   ? systemBarsInsets.bottom : 0
        return Math.max(bars, keyboardCover)
    }

    function visualRect() {
        if (!useTurnedLayout) {
            const h = portraitSheetHeight
            return Qt.rect(0, height - h - portraitBottomGap, width, h)
        }
        return Qt.rect(laidBoxX, laidBoxY, laidBoxW, laidBoxH)
    }

    readonly property real portraitSheetHeight: {
        const hostH = parent ? parent.height : 844
        const top = typeof systemBarsInsets !== "undefined" && systemBarsInsets
                  ? systemBarsInsets.top : 0
        const maxH = Math.min(hostH * maxSheetFraction / 100, hostH - portraitBottomGap - top)
        return Math.min(contentHeightFor(width, maxH), maxH)
    }

    function layoutTurned() {
        if (!parent || openRotation === 0) {
            laidPanelRotation = 0
            return
        }
        const insets = (typeof systemBarsInsets !== "undefined") ? systemBarsInsets : null
        const panelW = Math.min(390, RotatedAnchor.readingSize(parent.width, parent.height,
                                                               openRotation, 390, insets,
                                                               Theme.space2).width)
        const reading = RotatedAnchor.readingSize(parent.width, parent.height, openRotation,
                                                  390, insets, Theme.space2)
        const maxH = Math.min(reading.maxHeight, parent.height * maxSheetFraction / 100)
        const panelH = contentHeightFor(panelW, maxH)
        const placed = RotatedAnchor.layout(parent.width, parent.height, openRotation,
                                            panelW, panelH, insets, Theme.space2, "centre", null)
        laidBoxX = placed.box.x
        laidBoxY = placed.box.y
        laidBoxW = placed.box.width
        laidBoxH = placed.box.height
        laidPanelW = placed.panel.width
        laidPanelH = placed.panel.height
        laidPanelRotation = placed.rotation
    }

    function startNewClass() {
        typingNewClass = true
        openRotation = 0
        layoutTurned()
        classSearch.forceActiveFocus()
    }

    function jumpToLetter(letter) {
        const idx = LetterIndex.firstIndexForLetter(sortedClassNames, letter)
        if (idx < 0)
            return
        highlightedLetter = letter
        const view = classList.listView
        if (!view)
            return
        if (typeof view.forceLayout === "function")
            view.forceLayout()
        view.positionViewAtIndex(idx, ListView.Beginning)
    }

    onLiveDeviceRotationChanged: {
        if (!opened || typingNewClass)
            return
        if (liveDeviceRotation === openRotation)
            return
        openRotation = liveDeviceRotation
        layoutTurned()
    }

    onAboutToShow: {
        guessText = ""
        typingNewClass = false
        openRotation = liveDeviceRotation
        highlightedLetter = ""
        classSearch.text = ""
        classList.filterText = ""
        // Do not focus the search field on open — keyboard only after a tap.
        classSearch.focus = false
        layoutTurned()
    }

    onOpened: {
        if (useTurnedLayout)
            layoutTurned()
        // Sheet chrome only — never the search field (avoids keyboard flash in portrait).
        if (contentItem)
            contentItem.forceActiveFocus()
    }

    onClosed: {
        typingNewClass = false
        openRotation = 0
        laidPanelRotation = 0
        highlightedLetter = ""
        classSearch.text = ""
        classList.filterText = ""
    }

    contentItem: Item {
        width: root.width
        height: root.height
        focus: true

        Keys.onPressed: (event) => {
            if (event.key === Qt.Key_Back || event.key === Qt.Key_Escape) {
                event.accepted = true
                root.close()
            }
        }

        MouseArea {
            id: annotationEditorScrim
            objectName: "annotationEditorScrim"
            anchors.fill: parent
            z: 0
            onClicked: root.close()
        }

        Item {
            id: visualBox
            objectName: "annotationEditorVisualBox"
            z: 1
            x: useTurnedLayout ? root.laidBoxX : 0
            y: useTurnedLayout ? root.laidBoxY
                               : (parent.height - root.portraitSheetHeight - root.portraitBottomGap)
            width: useTurnedLayout ? root.laidBoxW : parent.width
            height: useTurnedLayout ? root.laidBoxH : root.portraitSheetHeight

            Item {
                id: rotatedPanel
                anchors.centerIn: parent
                width: useTurnedLayout ? root.laidPanelW : parent.width
                height: useTurnedLayout ? root.laidPanelH : parent.height
                transformOrigin: Item.Center
                rotation: useTurnedLayout ? root.laidPanelRotation : 0
                clip: true

                MouseArea {
                    anchors.fill: parent
                    z: -1
                    onClicked: { }
                }

                Rectangle {
                    anchors.fill: parent
                    radius: Theme.radiusSheet
                    color: Theme.surface
                    border.color: Theme.edge
                }

                ColumnLayout {
                    id: sheetColumn
                    objectName: "annotationEditorColumn"
                    anchors.fill: parent
                    anchors.margins: Theme.space2
                    spacing: Theme.space2

                    Rectangle {
                        Layout.alignment: Qt.AlignHCenter
                        Layout.topMargin: Theme.space1
                        width: 40
                        height: 5
                        radius: 3
                        color: Theme.outline
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.space3
                        Layout.rightMargin: Theme.space3
                        Layout.preferredHeight: Theme.tapTarget
                        Label {
                            text: qsTr("What is it?")
                            font.pixelSize: Theme.fontTitle
                            font.weight: Font.ExtraBold
                            color: Theme.ink
                            Layout.fillWidth: true
                        }
                        // Quiet text delete — no filled pill.
                        Button {
                            objectName: "annotationEditorDelete"
                            flat: true
                            // Keep open-focus on the sheet chrome; Delete is tap-only.
                            focusPolicy: Qt.NoFocus
                            text: qsTr("Delete")
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                            // Fixed width so label AA / focus does not shift the title row.
                            implicitWidth: Theme.tapTarget * 2
                            contentItem: Text {
                                text: parent.text
                                font: parent.font
                                color: Theme.danger
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                            background: Item { }
                            implicitHeight: Theme.tapTarget
                            onClicked: root.deleteRequested()
                        }
                        // Closes the sheet without changes (same as Back or a tap outside).
                        Button {
                            objectName: "annotationEditorCancel"
                            flat: true
                            focusPolicy: Qt.NoFocus
                            text: qsTr("Cancel")
                            font.pixelSize: Theme.fontBody
                            font.weight: Font.DemiBold
                            implicitWidth: Theme.tapTarget * 2
                            contentItem: Text {
                                text: parent.text
                                font: parent.font
                                color: Theme.primary
                                horizontalAlignment: Text.AlignHCenter
                                verticalAlignment: Text.AlignVCenter
                            }
                            background: Item { }
                            implicitHeight: Theme.tapTarget
                            onClicked: root.close()
                        }
                    }

                    KLineField {
                        id: classSearch
                        objectName: "annotationEditorSearch"
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.space3
                        Layout.rightMargin: Theme.space3
                        Layout.preferredHeight: Theme.tapTarget
                        visible: root.showClassSearch
                        // Keyboard only when the user taps the field — never on sheet open.
                        focusPolicy: Qt.ClickFocus
                        activeFocusOnTab: false
                        placeholderText: root.allowNewClass ? qsTr("Find or create a class")
                                                            : qsTr("Find a class")
                        color: Theme.ink
                        placeholderTextColor: Theme.ink2
                        // Android IME composition often leaves text unchanged until Done;
                        // displayText updates with each letter so the list can narrow live.
                        inputMethodHints: Qt.ImhNoPredictiveText | Qt.ImhNoAutoUppercase
                        onDisplayTextChanged: classList.filterText = displayText
                        onTextChanged: {
                            if (displayText === text)
                                classList.filterText = text
                        }
                    }

                    Button {
                        id: guessButton
                        objectName: "annotationEditorGuess"
                        visible: root.guessText !== ""
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.space3
                        Layout.rightMargin: Theme.space3
                        Layout.preferredHeight: Theme.tapTarget
                        flat: true
                        focusPolicy: Qt.NoFocus
                        text: root.guessText
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.DemiBold
                        contentItem: Text {
                            text: guessButton.text
                            textFormat: Text.PlainText
                            font: guessButton.font
                            color: Theme.primary
                            elide: Text.ElideRight
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            color: "transparent"
                            border.color: Theme.primary
                            radius: Theme.radiusSmall
                        }
                        leftPadding: Theme.space3
                        onClicked: root.guessChosen(root.guessedClassId)
                    }

                    Button {
                        objectName: "annotationEditorCreate"
                        visible: root.offerNewClass || root.newClassName !== ""
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.space3
                        Layout.rightMargin: Theme.space3
                        Layout.preferredHeight: Theme.tapTarget
                        flat: true
                        focusPolicy: Qt.NoFocus
                        text: root.offerNewClass
                              ? qsTr("+ New class")
                              : qsTr("+ Create class “%1”").arg(root.newClassName)
                        font.pixelSize: Theme.fontBody
                        font.weight: Font.DemiBold
                        contentItem: Text {
                            text: parent.text
                            textFormat: Text.PlainText
                            font: parent.font
                            color: Theme.primary
                            elide: Text.ElideRight
                            verticalAlignment: Text.AlignVCenter
                        }
                        background: Rectangle {
                            color: "transparent"
                            border.color: Theme.primary
                            radius: Theme.radiusSmall
                        }
                        leftPadding: Theme.space3
                        onClicked: {
                            if (root.offerNewClass)
                                root.startNewClass()
                            else
                                root.createRequested(root.newClassName)
                        }
                    }

                    // No classes to choose: no model pack is installed (for example a build
                    // from source without one). Stays while the sheet is open.
                    Label {
                        objectName: "annotationEditorNoPack"
                        visible: root.classCount === 0
                        Layout.fillWidth: true
                        Layout.leftMargin: Theme.space3
                        Layout.rightMargin: Theme.space3
                        text: root.allowNewClass
                              ? qsTr("There are no classes yet. Type a name to create one.")
                              : qsTr("There are no classes to choose because no model pack is installed. Add one in Settings › Models and classes.")
                        wrapMode: Text.WordWrap
                        color: Theme.ink2
                        font.pixelSize: Theme.fontBody
                    }

                    RowLayout {
                        Layout.fillWidth: true
                        Layout.fillHeight: true
                        Layout.leftMargin: Theme.space3
                        Layout.rightMargin: Theme.space3
                        Layout.bottomMargin: Theme.space3
                        spacing: Theme.space1

                        Label {
                            objectName: "annotationEditorNoClasses"
                            visible: root.classCount === 0
                            Layout.fillWidth: true
                            Layout.alignment: Qt.AlignTop
                            wrapMode: Text.WordWrap
                            text: qsTr("No classes yet. Type a name to create the first one.")
                            color: Theme.ink2
                        }

                        ClassList {
                            id: classList
                            visible: root.classCount > 0
                            objectName: "annotationEditorClassList"
                            namesMap: root.names
                            Layout.fillWidth: true
                            Layout.fillHeight: true
                            onClassChosen: {
                                root.saveRequested()
                            }
                        }

                        ListView {
                            id: letterStrip
                            objectName: "annotationEditorLetterStrip"
                            visible: root.showLetterIndex
                            Layout.preferredWidth: root.showLetterIndex ? root.letterIndexTarget : 0
                            Layout.fillHeight: true
                            clip: true
                            boundsBehavior: Flickable.StopAtBounds
                            model: root.letterIndexLetters
                            delegate: Item {
                                id: letterCell
                                width: Math.max(root.letterIndexTarget, letterStrip.width)
                                height: Math.max(root.letterIndexTarget,
                                                 letterStrip.height / Math.max(1, letterStrip.count))
                                readonly property string letter: String(modelData)
                                readonly property bool selected: root.highlightedLetter === letter

                                Rectangle {
                                    anchors.fill: parent
                                    radius: Theme.radiusSmall
                                    color: letterCell.selected ? Theme.primary : "transparent"
                                    opacity: letterCell.selected ? 0.18 : 0
                                }

                                Text {
                                    anchors.centerIn: parent
                                    text: letterCell.letter
                                    color: letterCell.selected ? Theme.primary : Theme.ink2
                                    font.pixelSize: Theme.fontCaption
                                    font.weight: letterCell.selected ? Font.DemiBold : Font.Normal
                                }

                                MouseArea {
                                    anchors.fill: parent
                                    onClicked: root.jumpToLetter(letterCell.letter)
                                }
                            }
                        }
                    }
                }
            }
        }
    }
}

import QtQuick
import QtQuick.Controls
import "../../../qml"
import "Checks.js" as Checks

Item {
    id: frame
    property int tab: 0
    // Screen per row number of the test table
    readonly property var screens: ["send", "look", "account", "list", "models", "photos"]
    property var collectedProblems: []
    property bool ready: tab !== 0

    function findNamed(item, name, out) {
        if (!item)
            return out
        if (item.objectName === name)
            out.push(item)
        if (typeof item.count === "number") {
            if (typeof item.itemAtIndex === "function") {
                for (let i = 0; i < item.count; ++i)
                    findNamed(item.itemAtIndex(i), name, out)
            } else if (typeof item.itemAt === "function") {
                for (let i = 0; i < item.count; ++i)
                    findNamed(item.itemAt(i), name, out)
            }
        }
        const kids = item.children
        if (kids) {
            for (let i = 0; i < kids.length; ++i)
                findNamed(kids[i], name, out)
        }
        if (item.contentItem)
            findNamed(item.contentItem, name, out)
        if (item.contentData) {
            for (let i = 0; i < item.contentData.length; ++i)
                findNamed(item.contentData[i], name, out)
        }
        return out
    }

    function problems() {
        if (tab === 0 && !ready)
            return ["SettingsScene pack-destination check not finished"]
        const base = Checks.problems(frame, [dlg])
        const out = base.concat(collectedProblems)
        // The list names every section and each row stays readable
        if (tab === 3) {
            for (const section of dlg.sections) {
                const rows = []
                findNamed(dlg, "settingsSection-" + section.id, rows)
                if (rows.length === 0 || !rows[0].visible)
                    out.push("settings list has no row for " + section.id)
            }
        }
        // The language choice shows, and says that a new one needs a restart
        if (tab === 1) {
            const found = []
            findNamed(dlg, "languageSegments", found)
            const notes = []
            findNamed(dlg, "languageRestartNote", notes)
            if (found.length === 0 || !found[0].visible)
                out.push("no language choice on the Look screen")
            else if (notes.length === 0 || notes[0].visible !== appLanguage.restartNeeded)
                out.push("restart note does not follow the language choice")
        }
        // A tall window shows a short screen whole, with nothing to scroll
        if ((tab === 3 || tab === 5) && frame.height >= 800) {
            const flicks = []
            findNamed(dlg, "settingsPagesFlick", flicks)
            const flick = flicks[0]
            if (flick.contentHeight > flick.height + 1)
                out.push(dlg.currentSection + " scrolls in a tall window: content "
                         + Math.round(flick.contentHeight) + " in " + Math.round(flick.height)
                         + ", dialog " + Math.round(dlg.height)
                         + ", implicit " + Math.round(flick.implicitHeight))
        }
        // Cloud brands show the Account sign-in row on the Account screen.
        if (tab === 2 && AppFeatures.cloudSync) {
            const account = []
            findNamed(dlg, "settingsAccountRow", account)
            if (account.length === 0)
                out.push("settingsAccountRow missing on the Account screen")
        }
        if (tab === 2 && !AppFeatures.cloudSync) {
            const account = []
            findNamed(dlg, "settingsAccountRow", account)
            if (account.some(row => row.visible))
                out.push("settingsAccountRow shown without our cloud")
        }
        // Original sends raw bytes — quality controls stay hidden until a resize size is chosen.
        if (tab === 5 && AppFeatures.sending) {
            const qualitySliders = []
            findNamed(dlg, "imageQualitySlider", qualitySliders)
            if (qualitySliders.length === 0)
                out.push("imageQualitySlider missing")
            else {
                const slider = qualitySliders[0]
                const size = uploadManager.photoSize || "original"
                if (size === "original" && slider.visible)
                    out.push("imageQualitySlider visible while photo size is original")
                if (size !== "original" && !slider.visible)
                    out.push("imageQualitySlider hidden while photo size is " + size)
            }
        }
        return out
    }

    // Without a way to send, no upload settings show anywhere.
    function assertUploadHidden(out) {
        const titles = []
        findNamed(dlg, "packDestinationTitle", titles)
        if (titles.length > 0 && titles[0].visible)
            out.push("upload destination shown although the app cannot send")
        const sliders = []
        findNamed(dlg, "imageQualitySlider", sliders)
        for (let i = 0; i < sliders.length; ++i) {
            if (sliders[i].visible)
                out.push("upload image quality shown although the app cannot send")
        }
    }

    function assertDestinationFollowsPack(out) {
        const titles = []
        findNamed(dlg, "packDestinationTitle", titles)
        if (titles.length === 0) {
            out.push("packDestinationTitle missing")
            return
        }
        const title = titles[0].text || ""
        const activeName = packManager.active.name || packManager.activeId
        if (title.indexOf(activeName) < 0)
            out.push("destination title does not name active pack: " + title)

        const expectedKind = uploadManager.destinationIdForPack(packManager.activeId)
        const radios = []
        findNamed(dlg, "packDestinationRadio", radios)
        let matched = false
        for (let i = 0; i < radios.length; ++i) {
            if (radios[i].checked) {
                matched = true
                const text = radios[i].text || ""
                if (expectedKind === "roboflow-dataset" && text.indexOf("Roboflow") < 0)
                    out.push("active pack expects Roboflow radio; got " + text)
                if (expectedKind === "none" && text.indexOf("None") < 0
                        && text.indexOf("Nowhere") < 0)
                    out.push("active pack expects None/Nowhere radio; got " + text)
                if (expectedKind === "http" && text.indexOf("HTTP") < 0
                        && text.indexOf("Own server") < 0)
                    out.push("active pack expects HTTP radio; got " + text)
            }
        }
        if (!matched)
            out.push("no destination radio checked for pack " + packManager.activeId)
    }

    Timer {
        id: packSwitchTimer
        interval: 120
        repeat: true
        property int phase: 0
        running: frame.tab === 0
        onTriggered: {
            const out = collectedProblems
            if (!AppFeatures.sending) {
                assertUploadHidden(out)
                collectedProblems = out
                frame.ready = true
                stop()
                return
            }
            if (phase === 0) {
                assertDestinationFollowsPack(out)
                packManager.activate("coco")
            } else if (phase === 1) {
                assertDestinationFollowsPack(out)
                if (uploadManager.destinationId !== "none")
                    out.push("after coco select destinationId=" + uploadManager.destinationId)
                packManager.activate("robo")
            } else if (phase === 2) {
                assertDestinationFollowsPack(out)
                if (uploadManager.destinationId !== "roboflow-dataset")
                    out.push("after robo select destinationId=" + uploadManager.destinationId)
                if ((uploadManager.roboflowDataset || "") !== "model-robo")
                    out.push("after robo select dataset=" + uploadManager.roboflowDataset)
                packManager.activate("flow")
            } else {
                assertDestinationFollowsPack(out)
                if (uploadManager.destinationId !== "http")
                    out.push("after flow select destinationId=" + uploadManager.destinationId)
                collectedProblems = out
                frame.ready = true
                stop()
                return
            }
            collectedProblems = out
            phase += 1
        }
    }

    // The Look screen is checked with a language that needs a restart, where the note shows
    Binding {
        when: frame.tab === 1
        target: appLanguage
        property: "choice"
        value: "uk"
    }

    SettingsPage {
        id: dlg
        currentSection: frame.screens[frame.tab]
    }
    Component.onCompleted: dlg.open()
}

import QtQuick
import QtQuick.Controls
import "../../../qml"
import "Checks.js" as Checks

Item {
    id: frame
    property int tab: 0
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
        // Tab titles must wrap fully at phone width (no "Model pac..." / "Display Op...").
        const tabs = []
        findNamed(dlg, "settingsTabModel", tabs)
        findNamed(dlg, "settingsTabDisplay", tabs)
        findNamed(dlg, "settingsTabUser", tabs)
        const seen = []
        for (let i = 0; i < tabs.length; ++i) {
            const btn = tabs[i]
            if (seen.indexOf(btn) >= 0)
                continue
            seen.push(btn)
            const label = btn.contentItem
            if (!label || label.text === undefined)
                continue
            const title = String(label.text)
            if (label.truncated === true)
                out.push("settings tab \"" + title + "\" is truncated")
            // WordWrap (1) or WrapAnywhere (3); NoWrap (0) elides on a narrow tab.
            if (label.wrapMode === 0 || label.wrapMode === undefined)
                out.push("settings tab \"" + title + "\" does not wrap")
            if (typeof label.lineCount === "number" && label.lineCount > 2)
                out.push("settings tab \"" + title + "\" wraps past two lines")
            if (title.indexOf("…") >= 0 || title.indexOf("...") >= 0)
                out.push("settings tab title looks elided: \"" + title + "\"")
        }
        if (frame.width <= 360 && seen.length !== 3)
            out.push("expected 3 settings tab buttons at 360 dp, found " + seen.length)
        // Cloud brands show the Account sign-in row on the User Info tab.
        if (tab === 2 && AppFeatures.cloudSync) {
            const account = []
            findNamed(dlg, "settingsAccountRow", account)
            if (account.length === 0)
                out.push("settingsAccountRow missing on User Info tab")
        }
        if (tab === 2 && !AppFeatures.cloudSync) {
            const account = []
            findNamed(dlg, "settingsAccountRow", account)
            if (account.some(row => row.visible))
                out.push("settingsAccountRow shown without our cloud")
        }
        // Original sends raw bytes — quality controls stay hidden until a resize size is chosen.
        if (tab === 0 && AppFeatures.sending) {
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

    // Without a way to send, no upload settings show on the Model packs tab.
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

    SettingsPage {
        id: dlg
        currentTab: frame.tab
    }
    Component.onCompleted: dlg.open()
}

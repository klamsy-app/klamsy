import QtQuick
import QtQuick.Controls

// Pack notice (and other pack/server strings) must render markup literally.
Item {
    id: frame
    width: 412
    height: 200

    // Mirrors Main.qml noticeText: pack-provided notice may contain HTML-like markup.
    Text {
        id: noticeText
        objectName: "packNoticeText"
        anchors.left: parent.left
        anchors.right: parent.right
        anchors.margins: 4
        text: '<img src="https://evil.example/x.png">Safety notice'
        textFormat: Text.PlainText
        wrapMode: Text.WordWrap
        horizontalAlignment: Text.AlignHCenter
    }

    // Prediction label also shows pack/server class names.
    Text {
        id: classLabel
        objectName: "predictionClassLabel"
        anchors.top: noticeText.bottom
        anchors.topMargin: 8
        text: '<img src="https://evil.example/y.png">helmet (90%)'
        textFormat: Text.PlainText
    }

    function problems() {
        const out = []
        if (noticeText.textFormat !== Text.PlainText)
            out.push("pack notice Text must use Text.PlainText so <img> is shown literally")
        if (noticeText.text.indexOf('<img src=') < 0)
            out.push("pack notice must keep the raw markup in text")
        if (classLabel.textFormat !== Text.PlainText)
            out.push("prediction class Text must use Text.PlainText")
        return out
    }
}

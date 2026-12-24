import QtQuick

/** Says that something went wrong, for a while. */
Raised {
    id: notice

    function show(message: string) {
        label.text = message;
        opacity = 1;
        timer.restart();
    }

    width: Math.min(parent.width - 48, 560, label.implicitWidth + 92)
    height: label.height + 26
    visible: opacity > 0
    opacity: 0

    Behavior on opacity {
        NumberAnimation { duration: 150 }
    }
    Timer {
        id: timer
        interval: 7000
        onTriggered: notice.opacity = 0
    }
    Glyph {
        x: 14
        anchors.verticalCenter: parent.verticalCenter
        name: "warning"
        color: Look.caution
    }
    Label {
        id: label
        x: 44
        y: 13
        width: parent.width - 86
        wrapMode: Text.Wrap
        elide: Text.ElideNone
    }
    IconButton {
        anchors { right: parent.right; rightMargin: 8; verticalCenter: parent.verticalCenter }
        implicitWidth: 28
        implicitHeight: 26
        glyphSize: 12
        glyph: "dismiss"
        text: i18nc("@action:button", "Close")
        onClicked: notice.opacity = 0
    }
}

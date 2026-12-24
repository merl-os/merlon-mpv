import QtQuick

/** What has just been changed with a key, for a moment. */
Rectangle {
    id: osd

    property string kind
    property var value
    property string glyph
    property string message
    readonly property bool shown: opacity > 0

    function show(id: string, value: var) {
        const [glyph, message] = Format.osd(id, value);
        osd.kind = id;
        osd.value = value;
        osd.glyph = glyph;
        osd.message = message;
        opacity = 1;
        timer.interval = id === "resumed" || id === "picture" ? 5000 : 1300;
        timer.restart();
    }

    width: Math.min(parent.width - 40, row.width + 32)
    height: 40
    radius: 8
    visible: shown
    opacity: 0
    color: Qt.alpha("#202020", 0.88)
    border.width: 1
    border.color: Qt.alpha("white", 0.08)

    Behavior on opacity {
        NumberAnimation { duration: 120 }
    }
    Timer {
        id: timer
        onTriggered: osd.opacity = 0
    }
    Row {
        id: row
        x: 16
        anchors.verticalCenter: parent.verticalCenter
        spacing: 10
        Glyph {
            anchors.verticalCenter: parent.verticalCenter
            visible: osd.glyph.length > 0
            name: osd.glyph
            color: "white"
        }
        Label {
            anchors.verticalCenter: parent.verticalCenter
            width: Math.min(implicitWidth, osd.parent.width - 110)
            color: "white"
            font.features: { "tnum": 1 }
            // These two go on changing while they are seen.
            text: osd.message === "time" ? `${Format.time(film.timePos ?? 0)} / ${Format.time(film.duration ?? 0)}`
                : osd.message === "frame" ? `${Format.time(film.timePos ?? 0, true)}  ·  ${i18nc("@info", "frame %1", Math.round((film.timePos ?? 0) * film.containerFps))}`
                : osd.message
        }
        Rectangle {
            anchors.verticalCenter: parent.verticalCenter
            visible: osd.kind === "volume"
            width: 100
            height: 4
            radius: 2
            color: Qt.alpha("white", 0.3)
            Rectangle {
                width: parent.width * (osd.kind === "volume" ? osd.value : 0) / 100
                height: 4
                radius: 2
                color: Look.accent
            }
        }
    }
}

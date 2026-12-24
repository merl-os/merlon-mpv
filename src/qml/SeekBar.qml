pragma ComponentBehavior: Bound

import QtQuick

/** Where the film goes. Dragging shows the nearest keyframe, and letting go, the exact place. */
Item {
    id: bar

    readonly property real duration: film.duration ?? 0
    readonly property real position: area.pressed ? area.target : waiting >= 0 ? waiting : now
    /** Where it has been sent, until the film gets there. */
    property real waiting: -1
    readonly property real now: film.timePos ?? 0
    onNowChanged: {
        if (waiting >= 0 && !film.seeking && Math.abs(now - waiting) < 1) {
            waiting = -1;
        }
    }
    readonly property bool busy: area.pressed || area.containsMouse

    readonly property real room: width - 2 * margin
    readonly property int margin: 10
    function place(time: real): real {
        return margin + (duration > 0 ? room * Math.max(0, Math.min(1, time / duration)) : 0);
    }
    function chapterAt(time: real): string {
        const chapter = film.chapterList.filter(chapter => chapter.time <= time + 0.001).pop();
        return chapter?.title ?? "";
    }

    implicitHeight: 28
    enabled: duration > 0 && film.seekable
    activeFocusOnTab: true
    Accessible.role: Accessible.Slider
    Accessible.name: i18nc("@info:whatsthis", "Position in the video")
    Keys.onLeftPressed: Actions.perform("back")
    Keys.onRightPressed: Actions.perform("forward")

    Timer {
        running: bar.waiting >= 0
        interval: 1500
        onTriggered: bar.waiting = -1
    }

    Rectangle {
        id: track
        x: bar.margin
        width: bar.room
        height: bar.busy ? 6 : 4
        radius: height / 2
        anchors.verticalCenter: parent.verticalCenter
        color: Qt.alpha("white", 0.32)
        Behavior on height {
            NumberAnimation { duration: 100 }
        }
        Rectangle {
            width: bar.place(bar.position) - bar.margin
            height: parent.height
            radius: height / 2
            color: Look.accent
        }
        // What is repeated.
        Rectangle {
            readonly property real start: typeof film.abLoopA === "number" ? bar.place(film.abLoopA) - bar.margin : 0
            readonly property real end: typeof film.abLoopB === "number" ? bar.place(film.abLoopB) - bar.margin : parent.width
            visible: typeof film.abLoopA === "number" || typeof film.abLoopB === "number"
            x: start
            y: -5
            width: Math.max(2, end - start)
            height: 3
            radius: 1.5
            color: Look.caution
        }
    }
    // Between chapters there is a gap.
    Repeater {
        model: bar.duration > 0 ? film.chapterList.filter(chapter => chapter.time > 0.5) : []
        Rectangle {
            required property var modelData
            x: Math.round(bar.place(modelData.time)) - 1
            width: 2
            height: track.height
            anchors.verticalCenter: parent.verticalCenter
            color: "black"
            opacity: 0.75
        }
    }
    SliderThumb {
        x: bar.place(bar.position) - width / 2
        anchors.verticalCenter: parent.verticalCenter
        visible: bar.enabled
        hovered: area.containsMouse
        down: area.pressed
        focused: bar.activeFocus
    }

    MouseArea {
        id: area
        property real target: 0
        readonly property real pointed: at(mouseX)
        function at(x: real): real {
            return bar.duration * Math.max(0, Math.min(1, (x - bar.margin) / bar.room));
        }
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        onPressed: mouse => {
            target = at(mouse.x);
            quick.restart();
        }
        onPositionChanged: mouse => {
            if (pressed) {
                target = at(mouse.x);
                if (!quick.running) {
                    quick.start();
                }
            }
        }
        onReleased: {
            quick.stop();
            bar.waiting = target;
            film.ask({ do: "seek", to: target });
        }
        // Not more than what can be decoded.
        Timer {
            id: quick
            interval: 80
            onTriggered: film.ask({ do: "seek", to: area.target, quick: true })
        }
    }
    Rectangle {
        id: tip
        readonly property real at: area.pressed ? area.target : area.pointed
        readonly property string chapter: bar.chapterAt(at)
        // Of this time that the mouse is here, and not of the previous one.
        property bool pictured: false
        readonly property bool shown: area.containsMouse || area.pressed
        onShownChanged: pictured = false
        onAtChanged: {
            if (shown) {
                film.ask({ do: "peek", at });
            }
        }
        Connections {
            target: film
            function onThumbnailChanged(): void {
                tip.pictured = tip.shown;
            }
        }
        x: Math.max(0, Math.min(bar.width - width, area.mouseX - width / 2))
        y: -height - 8
        width: picture.visible ? picture.width + 8 : Math.max(time.implicitWidth, Math.min(240, name.implicitWidth)) + 20
        height: texts.height + (picture.visible ? picture.height + 14 : 12)
        visible: shown
        radius: 4
        color: Look.raised
        border.width: 1
        border.color: Look.raisedLine
        Image {
            id: picture
            x: 4
            y: 4
            // At the size of most of the screens of today, one of its pixels is one of the screen.
            width: 200
            height: Math.round(width * (film.thumbnail.height ?? 0) / Math.max(1, film.thumbnail.width ?? 0))
            visible: tip.pictured
            cache: false
            source: film.thumbnail.number ? `image://thumbnail/${film.thumbnail.number}` : ""
        }
        Column {
            id: texts
            y: picture.visible ? picture.height + 8 : 6
            width: parent.width
            Label {
                id: name
                anchors.horizontalCenter: parent.horizontalCenter
                width: Math.min(implicitWidth, parent.width - 20)
                visible: tip.chapter.length > 0
                small: true
                dim: true
                text: tip.chapter
            }
            Label {
                id: time
                anchors.horizontalCenter: parent.horizontalCenter
                font.features: { "tnum": 1 }
                text: Format.time(tip.at)
            }
        }
    }
}

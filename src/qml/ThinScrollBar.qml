import QtQuick

/** The one of Windows 11: a line that gets thicker when the pointer is near. */
Item {
    id: bar

    property bool vertical: true
    property real position: 0
    property real size: 1
    signal moved(real position)

    readonly property bool wide: area.containsMouse || area.pressed

    implicitWidth: 12
    implicitHeight: 12
    visible: size < 1

    Rectangle {
        readonly property real room: (bar.vertical ? bar.height : bar.width) - 4
        readonly property real extent: Math.max(24, bar.size * room)
        readonly property real start: 2 + (room - extent) * (bar.size < 1 ? bar.position / (1 - bar.size) : 0)
        property real thickness: bar.wide ? 6 : 2

        x: bar.vertical ? bar.width - 3 - width : start
        y: bar.vertical ? start : bar.height - 3 - height
        width: bar.vertical ? thickness : extent
        height: bar.vertical ? extent : thickness
        radius: thickness / 2
        color: Qt.alpha(Look.ink, bar.wide ? 0.5 : 0.45)
        Behavior on thickness {
            NumberAnimation { duration: 120 }
        }
    }
    MouseArea {
        id: area
        property real grab: 0
        function at(mouse): real {
            return bar.vertical ? mouse.y / height : mouse.x / width;
        }
        anchors.fill: parent
        hoverEnabled: true
        onPressed: mouse => {
            const where = at(mouse);
            // Outside of it, it jumps there.
            grab = where >= bar.position && where <= bar.position + bar.size ? where - bar.position : bar.size / 2;
            bar.moved(Math.max(0, Math.min(1 - bar.size, where - grab)));
        }
        onPositionChanged: mouse => {
            if (pressed) {
                bar.moved(Math.max(0, Math.min(1 - bar.size, at(mouse) - grab)));
            }
        }
    }
}

import QtQuick

/** From `from` to `to`. It asks for the change; whoever has the value makes it. */
Item {
    id: slider

    property real from: 0
    property real to: 100
    property real value: 0
    property real step: 1
    /** From where it is painted, if it is not from the beginning. */
    property real origin: from
    property string text
    readonly property bool pressed: area.pressed
    signal moved(real value)

    readonly property real room: width - 20
    function place(value: real): real {
        return 10 + room * Math.max(0, Math.min(1, (value - from) / (to - from)));
    }

    implicitWidth: 120
    implicitHeight: 24
    activeFocusOnTab: true
    opacity: enabled ? 1 : Look.disabled
    Accessible.role: Accessible.Slider
    Accessible.name: text
    Keys.onLeftPressed: moved(Math.max(from, value - step))
    Keys.onRightPressed: moved(Math.min(to, value + step))

    Rectangle {
        x: 10
        width: parent.width - 20
        height: 4
        radius: 2
        anchors.verticalCenter: parent.verticalCenter
        color: Qt.alpha(Look.ink, Look.dark ? 0.4 : 0.35)
    }
    Rectangle {
        readonly property real one: slider.place(slider.origin)
        readonly property real other: slider.place(slider.value)
        x: Math.min(one, other)
        width: Math.abs(other - one)
        height: 4
        radius: 2
        anchors.verticalCenter: parent.verticalCenter
        color: Look.accent
    }
    SliderThumb {
        x: slider.place(slider.value) - width / 2
        anchors.verticalCenter: parent.verticalCenter
        hovered: area.containsMouse
        down: area.pressed
        focused: slider.activeFocus
    }
    MouseArea {
        id: area
        function send(x: real) {
            const value = slider.from + (slider.to - slider.from) * Math.max(0, Math.min(1, (x - 10) / slider.room));
            slider.moved(Math.round(value / slider.step) * slider.step);
        }
        anchors.fill: parent
        hoverEnabled: true
        preventStealing: true
        onPressed: mouse => send(mouse.x)
        onPositionChanged: mouse => {
            if (pressed) {
                send(mouse.x);
            }
        }
        onWheel: wheel => slider.moved(Math.max(slider.from, Math.min(slider.to, slider.value + Math.sign(wheel.angleDelta.y) * slider.step)))
    }
}

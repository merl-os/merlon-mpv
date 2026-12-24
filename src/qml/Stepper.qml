import QtQuick

/** An exact figure, with a button on each side. A click on it puts it back. */
Row {
    id: stepper

    property real value: 0
    property real usual: 0
    property real step: 1
    property real from: -Infinity
    property real to: Infinity
    property string text: String(value)
    signal moved(real value)

    function move(by: real) {
        // Without the errors of adding tenths.
        moved(Math.max(from, Math.min(to, Math.round((value + by) * 1000) / 1000)));
    }

    spacing: 2

    IconButton {
        implicitWidth: 30
        glyphSize: 14
        glyph: "subtract"
        text: i18nc("@action:button", "Less")
        autoRepeat: true
        onClicked: stepper.move(-stepper.step)
    }
    IconButton {
        implicitWidth: 74
        enabled: stepper.value !== stepper.usual
        opacity: 1
        text: i18nc("@info:tooltip", "Put it back")
        onClicked: stepper.moved(stepper.usual)
        Label {
            anchors.centerIn: parent
            font.features: { "tnum": 1 }
            text: stepper.text
            color: stepper.value !== stepper.usual ? Look.accent : Look.ink
        }
    }
    IconButton {
        implicitWidth: 30
        glyphSize: 14
        glyph: "add"
        text: i18nc("@action:button", "More")
        autoRepeat: true
        onClicked: stepper.move(stepper.step)
    }
}

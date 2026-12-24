import QtQuick

/** A circle with the accent inside, that grows when it is under the mouse. */
Rectangle {
    id: thumb

    property bool hovered: false
    property bool down: false
    property bool focused: false

    width: 20
    height: 20
    radius: 10
    color: Look.dark ? "#454545" : "white"
    border.width: focused ? 2 : 1
    border.color: focused ? Look.ink : Look.dark ? Qt.alpha("black", 0.3) : Qt.alpha("black", 0.12)

    Rectangle {
        anchors.centerIn: parent
        width: thumb.down ? 10 : thumb.hovered ? 14 : 12
        height: width
        radius: width / 2
        color: Look.accent
        Behavior on width {
            NumberAnimation { duration: 100 }
        }
    }
}

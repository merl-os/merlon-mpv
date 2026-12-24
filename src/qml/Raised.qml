import QtQuick

/** What is over the rest: menus, panels and dialogs. */
Rectangle {
    id: raised

    radius: 8
    color: Look.raised
    border.width: 1
    border.color: Look.raisedLine

    // Soft shadow, in a few steps, one over the other.
    Repeater {
        model: 7
        Rectangle {
            required property int index
            z: -1
            anchors.fill: parent
            anchors.margins: -index * 1.5
            anchors.topMargin: 3 - index * 1.5
            anchors.bottomMargin: -3 - index * 1.5
            radius: raised.radius + index * 1.5
            color: Qt.alpha("black", Look.dark ? 0.05 : 0.022)
        }
    }
    // The light that Windows puts on the edge of what is dark.
    Rectangle {
        anchors.fill: parent
        anchors.margins: 1
        radius: raised.radius - 1
        visible: Look.dark
        color: "transparent"
        border.width: 1
        border.color: Qt.alpha("white", 0.06)
    }
}

import QtQuick

/** A key, as it is painted on the keyboard. */
Rectangle {
    property string key

    width: label.implicitWidth + 14
    height: 22
    radius: 4
    color: Look.hover
    border.width: 1
    border.color: Look.line
    Label {
        id: label
        anchors.centerIn: parent
        small: true
        text: host.keyName(parent.key)
    }
}

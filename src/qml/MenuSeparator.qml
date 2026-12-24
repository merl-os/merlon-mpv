import QtQuick
import QtQuick.Templates as T

T.MenuSeparator {
    implicitWidth: 40
    implicitHeight: visible ? 7 : 0
    contentItem: Item {
        Rectangle {
            x: -4
            y: 3
            width: parent.width + 8
            height: 1
            color: Look.line
        }
    }
}

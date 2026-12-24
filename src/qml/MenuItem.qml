import QtQuick
import QtQuick.Templates as T

T.MenuItem {
    id: item

    /** Of an exclusive choice: a dot instead of a tick. */
    property bool exclusive: false
    /** The one of Actions.qml that it does, with its text and its key. */
    property string perform
    property string keys: perform ? Actions.key(perform) : ""

    text: perform ? Actions.texts[perform] : ""
    onTriggered: if (perform) Actions.perform(perform)

    implicitWidth: 34 + label.implicitWidth + (keys ? shortcut.implicitWidth + 28 : 0) + 34
    // With the space around it, so that one that is hidden leaves none.
    implicitHeight: visible ? 32 : 0
    topInset: 1
    bottomInset: 1
    hoverEnabled: true
    font: Look.font

    background: Rectangle {
        radius: 4
        color: item.highlighted && item.enabled ? Look.hover : "transparent"
    }
    contentItem: Item {
        opacity: item.enabled ? 1 : Look.disabled
        Label {
            id: label
            x: 34
            width: (shortcut.visible ? shortcut.x - 12 : parent.width - 24) - x
            anchors.verticalCenter: parent.verticalCenter
            text: item.text
        }
        Label {
            id: shortcut
            anchors { right: parent.right; rightMargin: 14; verticalCenter: parent.verticalCenter }
            visible: item.keys.length > 0 && !item.subMenu
            small: true
            dim: true
            text: item.keys
        }
    }
    indicator: Item {
        x: 10
        width: 16
        height: item.height
        Glyph {
            anchors.centerIn: parent
            implicitWidth: 16
            implicitHeight: 16
            visible: item.checked && !item.exclusive
            name: "checkmark"
        }
        Rectangle {
            anchors.centerIn: parent
            width: 5
            height: 5
            radius: 2.5
            visible: item.checked && item.exclusive
            color: Look.ink
        }
    }
    arrow: Glyph {
        x: item.width - width - 8
        y: (item.height - height) / 2
        implicitWidth: 14
        implicitHeight: 14
        visible: item.subMenu
        name: "chevron_right"
    }
}

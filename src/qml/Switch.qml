import QtQuick
import QtQuick.Templates as T

/** The one of Windows 11. It asks for the change; whoever has the value makes it. */
T.AbstractButton {
    id: button

    property bool on: false
    signal switched(bool on)

    implicitWidth: 40
    implicitHeight: 20
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    opacity: enabled ? 1 : Look.disabled
    Accessible.role: Accessible.CheckBox
    Accessible.checkable: true
    Accessible.checked: on
    onClicked: switched(!on)

    background: Rectangle {
        radius: 10
        color: button.on ? Qt.alpha(Look.accent, button.hovered ? 0.9 : 1) : Qt.alpha(Look.ink, button.hovered ? 0.07 : 0.03)
        border.width: button.visualFocus ? 2 : button.on ? 0 : 1
        border.color: button.visualFocus ? Look.ink : Qt.alpha(Look.ink, 0.5)
    }
    contentItem: Item {
        Rectangle {
            readonly property real size: button.down ? 14 : button.hovered ? 14 : 12
            anchors.verticalCenter: parent.verticalCenter
            x: button.on ? parent.width - width / 2 - 10 : 10 - width / 2
            width: size
            height: size
            radius: size / 2
            color: button.on ? Look.onAccent : Look.dimInk
            Behavior on x {
                NumberAnimation { duration: 120; easing.type: Easing.OutCubic }
            }
        }
    }
}

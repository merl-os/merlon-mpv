import QtQuick
import QtQuick.Templates as T

/** Only there when the film does not go at its speed: one click puts it back. */
T.AbstractButton {
    id: button

    visible: film.speed !== 1
    implicitWidth: label.implicitWidth + 16
    implicitHeight: 28
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    onClicked: Actions.perform("normal-speed")

    background: Rectangle {
        radius: 4
        color: Qt.alpha(Look.accent, button.hovered ? 0.35 : 0.22)
    }
    contentItem: Label {
        id: label
        horizontalAlignment: Text.AlignHCenter
        verticalAlignment: Text.AlignVCenter
        text: i18nc("@info speed", "%1×", Format.brief(film.speed, 2))
    }
    Tip {
        text: Actions.tip("normal-speed")
        visible: button.hovered && !button.down
    }
}

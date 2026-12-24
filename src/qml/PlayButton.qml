import QtQuick
import QtQuick.Templates as T

/** The round one, that is what everybody looks for. */
T.AbstractButton {
    id: button

    implicitWidth: 44
    implicitHeight: 44
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    text: film.pause ? i18nc("@action:button", "Play") : i18nc("@action:button", "Pause")
    onClicked: Actions.perform("play-pause")

    background: Rectangle {
        radius: width / 2
        color: Qt.alpha(Look.accent, button.down ? 0.8 : button.hovered ? 0.9 : 1)
        border.width: button.visualFocus ? 2 : 0
        border.color: "white"
    }
    contentItem: Item {
        Glyph {
            anchors.centerIn: parent
            name: film.pause ? "play" : "pause"
            color: Look.onAccent
        }
    }
    Tip {
        text: Actions.tip("play-pause")
        visible: button.hovered && !button.down
    }
}

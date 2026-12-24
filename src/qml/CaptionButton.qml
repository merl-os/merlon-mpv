import QtQuick
import QtQuick.Templates as T
import org.mediaplayer.core

/** Minimize, maximize and close, with the measures of PlasmaCenter's decoration. */
T.AbstractButton {
    id: button

    property alias shape: glyph.shape
    property bool activeWindow: true
    property real cornerRadius: 0
    readonly property bool closes: shape === CaptionGlyph.Close

    implicitWidth: 46
    implicitHeight: Look.titleBar
    hoverEnabled: true
    focusPolicy: Qt.NoFocus

    background: Rectangle {
        topRightRadius: button.cornerRadius
        color: button.closes && button.down ? "#b4271a"
             : button.closes && button.hovered ? "#c42b1c"
             : Qt.alpha(Look.ink, button.down ? 0.04 : button.hovered ? 0.08 : 0)
    }
    contentItem: Item {
        CaptionGlyph {
            id: glyph
            anchors.centerIn: parent
            color: button.closes && (button.hovered || button.down) ? "white"
                 : button.activeWindow || button.hovered ? Look.ink : Look.dimInk
        }
    }
}

import QtQuick
import QtQuick.Window
import org.mediaplayer.core

/** Over the film, so it goes away with the controls. */
Item {
    id: bar

    property string title
    property bool canGoBack: false
    readonly property bool maximized: host.visibility === Window.Maximized
    readonly property bool hovered: hover.hovered
    signal back()

    implicitHeight: Look.titleBar

    HoverHandler {
        id: hover
    }
    // Whatever is not a button moves the window.
    TapHandler {
        acceptedButtons: Qt.LeftButton
        gesturePolicy: TapHandler.DragThreshold
        onDoubleTapped: host.toggleMaximized()
    }
    DragHandler {
        target: null
        onActiveChanged: if (active) host.startSystemMove()
    }

    IconButton {
        id: backButton
        x: 4
        anchors.verticalCenter: parent.verticalCenter
        visible: bar.canGoBack
        glyph: "arrow_left"
        glyphSize: 16
        text: i18nc("@action:button", "Back")
        onClicked: bar.back()
    }
    Label {
        x: bar.canGoBack ? 48 : 16
        anchors.verticalCenter: parent.verticalCenter
        width: buttons.x - x - 12
        small: true
        text: bar.title
        dim: !host.active
    }
    Row {
        id: buttons
        anchors { top: parent.top; right: parent.right }

        CaptionButton {
            shape: CaptionGlyph.Minimize
            activeWindow: host.active
            text: i18nc("@action:button window", "Minimize")
            onClicked: host.showMinimized()
        }
        CaptionButton {
            shape: bar.maximized || host.visibility === Window.FullScreen ? CaptionGlyph.Restore : CaptionGlyph.Maximize
            activeWindow: host.active
            text: bar.maximized ? i18nc("@action:button window", "Restore") : i18nc("@action:button window", "Maximize")
            onClicked: host.visibility === Window.FullScreen ? host.toggleFullScreen() : host.toggleMaximized()
        }
        CaptionButton {
            shape: CaptionGlyph.Close
            activeWindow: host.active
            cornerRadius: host.square ? 0 : Look.radius - 1
            text: i18nc("@action:button window", "Close")
            onClicked: host.close()
        }
    }
}

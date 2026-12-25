pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T

/** A film of the home page: its picture, up to where it has been seen, and what it is called. */
T.AbstractButton {
    id: card

    /** { path, title, position, duration, face, size } */
    required property var about
    property bool pictured: Boolean(about.face)
    property bool canForget: false
    signal forgotten

    implicitHeight: picture.height + 54
    hoverEnabled: true
    focusPolicy: Qt.TabFocus
    text: about.title
    Keys.onReturnPressed: click()
    Keys.onEnterPressed: click()
    onClicked: film.ask({ do: "open", paths: [about.path] })

    Connections {
        target: film
        function onHappened(event) {
            if (event.event === "face" && event.file === card.about.face) {
                card.pictured = true;
            }
        }
    }

    background: Rectangle {
        radius: Look.radius
        color: Look.dark ? Qt.alpha("white", card.down ? 0.04 : card.hovered ? 0.085 : 0.05)
                         : Qt.alpha("white", card.down ? 0.4 : card.hovered ? 0.95 : 0.7)
        border.width: card.visualFocus ? 2 : 1
        border.color: card.visualFocus ? Look.ink : Look.line
    }
    contentItem: Item {
        Rectangle {
            id: picture
            x: 6
            y: 6
            width: parent.width - 12
            height: Math.round(width * 9 / 16)
            radius: 4
            color: Qt.alpha(Look.accent, 0.14)
            clip: true

            Glyph {
                visible: image.status !== Image.Ready
                anchors.centerIn: parent
                implicitWidth: 32
                implicitHeight: 32
                name: "video"
                color: Look.accent
            }
            Image {
                id: image
                anchors.fill: parent
                asynchronous: true
                fillMode: Image.PreserveAspectCrop
                source: card.pictured && card.about.face ? `image://face/${encodeURIComponent(card.about.face)}` : ""
            }
            Rectangle {
                anchors.fill: parent
                visible: card.hovered || card.visualFocus
                color: Qt.alpha("black", 0.35)
                Rectangle {
                    anchors.centerIn: parent
                    width: 44
                    height: 44
                    radius: 22
                    color: Look.accent
                    Glyph {
                        anchors.centerIn: parent
                        name: "play"
                        color: Look.onAccent
                    }
                }
            }
            Rectangle {
                anchors { left: parent.left; right: parent.right; bottom: parent.bottom }
                height: 4
                visible: card.about.position > 0
                color: Qt.alpha("black", 0.55)
                Rectangle {
                    width: parent.width * card.about.position / Math.max(1, card.about.duration)
                    height: 4
                    color: Look.accent
                }
            }
        }
        Column {
            anchors { left: parent.left; right: parent.right; bottom: parent.bottom; leftMargin: 10; rightMargin: 10; bottomMargin: 7 }
            spacing: 1
            Label {
                width: parent.width
                text: card.about.title
            }
            Label {
                width: parent.width
                small: true
                dim: true
                text: card.about.position > 0 ? i18nc("@info", "%1 left", Format.time(card.about.duration - card.about.position))
                    : card.about.duration > 0 ? Format.time(card.about.duration)
                    : card.about.size > 0 ? Qt.locale().formattedDataSize(card.about.size, 1) : ""
            }
        }
    }
    IconButton {
        anchors { right: parent.right; top: parent.top; margins: 10 }
        implicitWidth: 28
        implicitHeight: 26
        glyphSize: 12
        visible: card.canForget && card.hovered
        glyph: "dismiss"
        text: i18nc("@action:button", "Forget it")
        onClicked: card.forgotten()
        Rectangle {
            z: -1
            anchors.fill: parent
            radius: 4
            color: Qt.alpha(Look.window, 0.85)
        }
    }
    Tip {
        text: card.about.path
        visible: card.hovered && !card.down
    }
}

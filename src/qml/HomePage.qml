pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Templates as T

/** What there is without a film: the last ones, and how to open another. */
Page {
    id: page

    maximumWidth: 1040

    Column {
        width: parent.width
        spacing: 24

        Label {
            text: i18nc("@title", "Home")
            font.pointSize: Look.font.pointSize * 2
            font.weight: Font.DemiBold
        }
        Row {
            spacing: 8
            PushButton {
                highlighted: true
                text: i18nc("@action:button", "Open files…")
                onClicked: Actions.perform("open")
            }
            PushButton {
                text: i18nc("@action:button", "Open an address…")
                onClicked: Actions.perform("open-address")
            }
        }
        Label {
            width: parent.width
            visible: film.recent.length === 0
            dim: true
            wrapMode: Text.Wrap
            elide: Text.ElideNone
            text: i18nc("@info", "Or drop a video here. What you see will stay on this page, to go on where you left it.")
        }
        Item {
            width: parent.width
            height: 24
            visible: film.recent.length > 0
            Label {
                anchors.verticalCenter: parent.verticalCenter
                font.pointSize: Look.font.pointSize * 1.3
                font.weight: Font.DemiBold
                text: i18nc("@title", "Recent")
            }
            LinkButton {
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                text: i18nc("@action:button", "Forget them")
                onClicked: film.ask({ do: "forget" })
            }
        }
        Grid {
            readonly property int fit: Math.max(1, Math.floor((width + spacing) / 300))
            width: parent.width
            columns: fit
            spacing: 12
            Repeater {
                model: film.recent
                T.AbstractButton {
                    id: card
                    required property var modelData
                    width: Math.floor((parent.width - (parent.fit - 1) * parent.spacing) / parent.fit)
                    height: 84
                    hoverEnabled: true
                    focusPolicy: Qt.TabFocus
                    text: modelData.title
                    Keys.onReturnPressed: click()
                    onClicked: film.ask({ do: "open", paths: [modelData.path] })
                    background: Rectangle {
                        radius: 6
                        color: Look.dark ? Qt.alpha("white", card.down ? 0.04 : card.hovered ? 0.085 : 0.055)
                                         : Qt.alpha("white", card.down ? 0.4 : card.hovered ? 0.95 : 0.7)
                        border.width: card.visualFocus ? 2 : 1
                        border.color: card.visualFocus ? Look.ink : Look.line
                    }
                    contentItem: Item {
                        Rectangle {
                            x: 14
                            anchors.verticalCenter: parent.verticalCenter
                            width: 92
                            height: 56
                            radius: 4
                            color: Qt.alpha(Look.accent, 0.16)
                            Glyph {
                                visible: !face.visible
                                anchors.centerIn: parent
                                implicitWidth: 24
                                implicitHeight: 24
                                name: "video"
                                color: Look.accent
                            }
                            Image {
                                id: face
                                anchors.fill: parent
                                visible: status === Image.Ready
                                asynchronous: true
                                fillMode: Image.PreserveAspectCrop
                                source: card.modelData.face ? host.url(card.modelData.face) : ""
                            }
                        }
                        Column {
                            x: 120
                            width: parent.width - x - 40
                            anchors.verticalCenter: parent.verticalCenter
                            spacing: 3
                            Label {
                                width: parent.width
                                text: card.modelData.title
                            }
                            Label {
                                width: parent.width
                                small: true
                                dim: true
                                text: card.modelData.position > 0
                                    ? i18nc("@info", "%1 left", Format.time(card.modelData.duration - card.modelData.position))
                                    : Format.time(card.modelData.duration)
                            }
                            Rectangle {
                                width: parent.width
                                height: 3
                                radius: 1.5
                                visible: card.modelData.position > 0
                                color: Qt.alpha(Look.ink, 0.15)
                                Rectangle {
                                    width: parent.width * card.modelData.position / Math.max(1, card.modelData.duration)
                                    height: 3
                                    radius: 1.5
                                    color: Look.accent
                                }
                            }
                        }
                    }
                    IconButton {
                        anchors { right: parent.right; top: parent.top; margins: 6 }
                        implicitWidth: 28
                        implicitHeight: 26
                        glyphSize: 12
                        visible: card.hovered
                        glyph: "dismiss"
                        text: i18nc("@action:button", "Forget it")
                        onClicked: film.ask({ do: "forget", path: card.modelData.path })
                    }
                }
            }
        }
    }
}

pragma ComponentBehavior: Bound

import QtQuick

/** What there is without a film: the last ones, those of the folders, and how to open another. */
Page {
    id: page

    readonly property var library: film.library
    readonly property var folders: library.folders ?? []
    readonly property var films: library.films ?? []

    maximumWidth: 1240

    Column {
        width: parent.width
        spacing: 26

        Item {
            width: parent.width
            height: Math.max(name.height, open.height)
            Label {
                id: name
                anchors.verticalCenter: parent.verticalCenter
                font.pointSize: Look.font.pointSize * 2
                font.weight: Font.DemiBold
                text: i18nc("@title", "Home")
            }
            Row {
                id: open
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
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
        }

        FilmGrid {
            visible: film.recent.length > 0
            title: i18nc("@title", "Recent")
            films: film.recent
            rows: page.films.length > 0 ? 1 : 2
            canForget: true
            LinkButton {
                text: i18nc("@action:button", "Forget them")
                onClicked: film.ask({ do: "forget" })
            }
        }

        Column {
            width: parent.width
            spacing: 12
            FilmGrid {
                id: videos
                title: i18nc("@title", "Your videos")
                films: page.films
                rows: 4
                LinkButton {
                    text: i18nc("@action:button", "Add a folder…")
                    onClicked: folder.active ? folder.item.open() : folder.active = true
                }
            }
            Rectangle {
                width: parent.width
                height: 150
                // Until it is known, there is nothing to say.
                visible: page.library.films !== undefined && page.films.length === 0
                radius: Look.radius
                color: Qt.alpha(Look.ink, 0.035)
                border.width: 1
                border.color: Look.line
                Column {
                    anchors.centerIn: parent
                    width: parent.width - 48
                    spacing: 10
                    Glyph {
                        anchors.horizontalCenter: parent.horizontalCenter
                        implicitWidth: 36
                        implicitHeight: 36
                        name: "folder_open"
                        color: Look.accent
                    }
                    Label {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        text: i18nc("@info", "There are no videos in these folders.")
                    }
                    Label {
                        width: parent.width
                        horizontalAlignment: Text.AlignHCenter
                        dim: true
                        wrapMode: Text.Wrap
                        elide: Text.ElideNone
                        text: i18nc("@info", "Add the one where you keep them, or drop a video here.")
                    }
                }
            }
            Flow {
                width: parent.width
                spacing: 8
                Repeater {
                    model: page.folders
                    Rectangle {
                        id: chip
                        required property var modelData
                        width: where.width + (remove.visible ? 74 : 48)
                        height: 30
                        radius: 15
                        color: Qt.alpha(Look.ink, 0.05)
                        border.width: 1
                        border.color: Look.line
                        Glyph {
                            x: 12
                            anchors.verticalCenter: parent.verticalCenter
                            implicitWidth: 16
                            implicitHeight: 16
                            name: chip.modelData.there ? "folder_open" : "warning"
                            color: chip.modelData.there ? Look.dimInk : Look.caution
                        }
                        Label {
                            id: where
                            x: 36
                            anchors.verticalCenter: parent.verticalCenter
                            width: Math.min(implicitWidth, 260)
                            small: true
                            text: chip.modelData.name
                        }
                        HoverHandler {
                            id: over
                        }
                        Tip {
                            text: chip.modelData.there ? chip.modelData.path : i18nc("@info:tooltip", "%1 is not there now", chip.modelData.path)
                            visible: over.hovered && !remove.hovered
                        }
                        IconButton {
                            id: remove
                            anchors { right: parent.right; rightMargin: 4; verticalCenter: parent.verticalCenter }
                            implicitWidth: 26
                            implicitHeight: 24
                            glyphSize: 10
                            visible: page.library.chosen ?? false
                            glyph: "dismiss"
                            text: i18nc("@action:button", "Do not show this folder")
                            onClicked: film.choose("folders", page.folders.map(folder => folder.path).filter(path => path !== chip.modelData.path))
                        }
                    }
                }
            }
        }
    }
    Loader {
        id: folder
        active: false
        source: "FolderPicker.qml"
        onLoaded: {
            item.title = i18nc("@title:window", "Add a folder of videos");
            item.open();
        }
    }
    Connections {
        target: folder.item
        function onPicked(path) {
            const paths = page.folders.map(folder => folder.path);
            if (!paths.includes(path)) {
                film.choose("folders", [...paths, path]);
            }
        }
    }
}

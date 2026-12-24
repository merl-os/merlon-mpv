pragma ComponentBehavior: Bound

import QtQuick

/** What each key does, and how to change it. */
Column {
    id: page

    readonly property var plain: text => text.normalize("NFD").replace(/[\u0300-\u036f]/g, "").toLowerCase()

    padding: 18
    topPadding: 10
    spacing: 2

    TextField {
        id: search
        width: Math.min(320, parent.width - 36)
        glyph: "search"
        placeholderText: i18nc("@info:placeholder", "Search")
    }
    Repeater {
        model: film.actions
        Item {
            id: row
            required property var modelData
            readonly property string action: modelData.id
            readonly property var keys: film.shortcuts[action] ?? []
            readonly property bool first: Positioner.isFirstItem
            width: page.width - 36
            height: Math.max(36, keyRow.height + 10)
            visible: page.plain([Actions.groups[modelData.group], Actions.texts[action], ...keys.map(key => host.keyName(key))].join(" ")).includes(page.plain(search.text))

            Rectangle {
                width: parent.width
                height: 1
                color: Look.line
            }
            Label {
                anchors.verticalCenter: parent.verticalCenter
                width: keyRow.x - 12
                text: Actions.texts[row.action]
            }
            Row {
                id: keyRow
                anchors { right: parent.right; verticalCenter: parent.verticalCenter }
                spacing: 6
                Repeater {
                    model: row.keys
                    KeyCap {
                        id: cap
                        required property string modelData
                        anchors.verticalCenter: parent.verticalCenter
                        key: modelData
                        border.color: removal.containsMouse ? Look.negative : Look.line
                        MouseArea {
                            id: removal
                            anchors.fill: parent
                            hoverEnabled: true
                            onClicked: film.ask({ do: "bind", action: row.action, keys: row.keys.filter(key => key !== cap.modelData) })
                        }
                        Tip {
                            text: i18nc("@info:tooltip", "Click to remove it")
                            visible: removal.containsMouse
                        }
                    }
                }
                IconButton {
                    implicitWidth: 28
                    implicitHeight: 26
                    glyphSize: 14
                    glyph: "add"
                    text: i18nc("@action:button", "Add a key")
                    onClicked: dialog.ask(row.action)
                }
                IconButton {
                    implicitWidth: 28
                    implicitHeight: 26
                    glyphSize: 14
                    glyph: "reset"
                    text: i18nc("@action:button", "The usual ones")
                    enabled: film.settings.keys?.[row.action] !== undefined
                    opacity: enabled ? 1 : 0
                    onClicked: film.ask({ do: "bind", action: row.action, keys: null })
                }
            }
        }
    }
    KeyDialog {
        id: dialog
    }
}

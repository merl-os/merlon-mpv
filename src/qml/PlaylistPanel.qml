pragma ComponentBehavior: Bound

import QtQuick

Column {
    id: panel

    PanelSection {
        PanelRow {
            text: i18nc("@option:check", "Go on with the next one")
            note: i18nc("@info", "Of the folder. Those that are opened together always follow one another.")
            Switch {
                on: film.settings.playFolder ?? false
                onSwitched: on => film.choose("playFolder", on)
            }
        }
    }
    Repeater {
        model: film.playlist.items
        ChoiceRow {
            id: row
            required property var modelData
            required property int index
            width: panel.width
            text: modelData.name
            chosen: film.playlist.index === index
            onClicked: film.ask({ do: "play", index: index })
            IconButton {
                visible: row.hovered && !row.chosen
                implicitWidth: 28
                implicitHeight: 24
                glyphSize: 12
                glyph: "dismiss"
                text: i18nc("@action:button", "Take off the list")
                onClicked: film.ask({ do: "remove", index: row.index })
            }
        }
    }
}

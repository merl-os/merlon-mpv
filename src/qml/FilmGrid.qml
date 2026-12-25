pragma ComponentBehavior: Bound

import QtQuick

/** Films under a title, the first rows of them until all are asked for. */
Column {
    id: section

    property string title
    property var films: []
    property int rows: 2
    property bool all: false
    property bool canForget: false
    default property alias actions: side.data

    readonly property int fit: Math.max(1, Math.floor((width + grid.spacing) / 236))
    readonly property int shown: all ? films.length : Math.min(films.length, fit * rows)

    width: parent?.width ?? 0
    spacing: 12

    Item {
        width: parent.width
        height: 26
        Label {
            anchors.verticalCenter: parent.verticalCenter
            font.pointSize: Look.font.pointSize * 1.3
            font.weight: Font.DemiBold
            text: section.title
        }
        Row {
            id: side
            anchors { right: parent.right; verticalCenter: parent.verticalCenter }
            spacing: 18
        }
    }
    Grid {
        id: grid
        width: parent.width
        columns: section.fit
        spacing: 12
        Repeater {
            model: section.films.slice(0, section.shown)
            FilmCard {
                required property var modelData
                about: modelData
                pictured: modelData.pictured ?? Boolean(modelData.face)
                width: Math.floor((grid.width - (section.fit - 1) * grid.spacing) / section.fit)
                canForget: section.canForget
                onForgotten: film.ask({ do: "forget", path: modelData.path })
            }
        }
    }
    LinkButton {
        visible: section.films.length > section.shown || section.all && section.films.length > section.fit * section.rows
        text: section.all ? i18nc("@action:button", "Show fewer") : i18nc("@action:button", "Show all (%1)", section.films.length)
        onClicked: section.all = !section.all
    }
}

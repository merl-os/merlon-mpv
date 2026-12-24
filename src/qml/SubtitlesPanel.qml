pragma ComponentBehavior: Bound

import QtQuick

Column {
    id: panel

    readonly property var tracks: film.trackList.filter(track => track.type === "sub")
    readonly property var chosen: tracks.find(track => track.selected && track["main-selection"] !== 1)
    readonly property var second: tracks.find(track => track.selected && track["main-selection"] === 1)

    PanelSection {
        ChoiceRow {
            text: i18nc("@option no subtitles", "None")
            chosen: !panel.chosen || !film.subVisibility
            onClicked: film.set("sid", "no")
        }
        Repeater {
            model: panel.tracks
            ChoiceRow {
                required property var modelData
                text: Format.track(modelData)
                details: Format.trackDetails(modelData)
                chosen: panel.chosen?.id === modelData.id && film.subVisibility
                onClicked: {
                    film.set("sid", modelData.id);
                    film.set("sub-visibility", true);
                }
            }
        }
        Item {
            width: parent.width
            height: 44
            PushButton {
                y: 8
                width: parent.width
                text: i18nc("@action:button", "Load from a file…")
                onClicked: Actions.perform("load-subtitle")
            }
        }
        Label {
            width: parent.width
            topPadding: 4
            small: true
            dim: true
            wrapMode: Text.Wrap
            elide: Text.ElideNone
            text: i18nc("@info", "Or drop it on the video. Those with a similar name in the same folder load by themselves.")
        }
    }
    PanelSection {
        title: i18nc("@title:group", "Timing and look")
        PanelRow {
            text: i18nc("@label", "Delay")
            Stepper {
                step: 0.1
                value: film.subDelay
                text: Format.delay(film.subDelay)
                onMoved: value => film.set("sub-delay", value)
            }
        }
        PanelRow {
            text: i18nc("@label", "Size")
            Stepper {
                step: 0.05
                from: 0.2
                to: 4
                usual: 1
                value: film.subScale
                text: i18nc("@info", "%1%", Math.round(film.subScale * 100))
                onMoved: value => film.set("sub-scale", value)
            }
        }
        PanelRow {
            text: i18nc("@label", "Height")
            Stepper {
                step: -1
                from: 0
                to: 150
                usual: 100
                value: film.subPos
                text: Format.number(100 - film.subPos)
                onMoved: value => film.set("sub-pos", value)
            }
        }
    }
    PanelSection {
        title: i18nc("@title:group", "Two at a time")
        visible: panel.tracks.length > 1
        ComboBox {
            width: parent.width
            model: [{ value: "no", text: i18nc("@option no second subtitles", "Only one") }].concat(
                panel.tracks.filter(track => track.id !== panel.chosen?.id).map(track => ({ value: String(track.id), text: Format.track(track) })))
            chosen: panel.second ? String(panel.second.id) : "no"
            onPicked: value => film.set("secondary-sid", value)
        }
    }
}

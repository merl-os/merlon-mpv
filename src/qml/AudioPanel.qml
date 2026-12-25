pragma ComponentBehavior: Bound

import QtQuick

Column {
    id: panel

    readonly property var tracks: film.trackList.filter(track => track.type === "audio")

    PanelSection {
        Repeater {
            model: panel.tracks
            ChoiceRow {
                required property var modelData
                text: Format.track(modelData)
                details: Format.trackDetails(modelData)
                chosen: modelData.selected
                onClicked: film.set("aid", modelData.id)
            }
        }
        Label {
            width: parent.width
            visible: panel.tracks.length === 0
            dim: true
            text: i18nc("@info", "The video has no sound.")
        }
    }
    PanelSection {
        title: i18nc("@title:group", "Timing")
        PanelRow {
            text: i18nc("@label", "Delay")
            Stepper {
                step: 0.01
                value: film.audioDelay
                text: Format.delay(film.audioDelay)
                onMoved: value => film.set("audio-delay", value)
            }
        }
    }
    PanelSection {
        title: i18nc("@title:group", "Output")
        AudioOutputBox { width: parent.width }
        PanelRow {
            text: i18nc("@option:check", "Dolby and DTS untouched")
            unused: film.passthroughRefused
            note: film.passthroughRefused ? i18nc("@info", "Not used now: this output does not take them, so they are decoded here.")
                : i18nc("@info", "For a receiver to decode them. The sound cannot follow the pace of the screen then, and some frames may be repeated.")
            Switch {
                on: film.settings.passthrough ?? false
                onSwitched: on => film.choose("passthrough", on)
            }
        }
    }
}

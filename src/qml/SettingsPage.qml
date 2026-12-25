pragma ComponentBehavior: Bound

import QtQuick

/** What is chosen for ever. What is only for the video that is open is in its panels. */
Page {
    id: page

    readonly property var chosen: film.settings
    /** Where it is wider than the text. */
    readonly property bool wide: width > 620

    component Group: Label {
        topPadding: 16
        bottomPadding: 4
        font.weight: Font.DemiBold
    }
    component Seconds: Stepper {
        property string name
        value: page.chosen[name] ?? 0
        from: 0.5
        to: 600
        text: i18nc("@info", "%1 s", Format.brief(value, 1))
        onMoved: value => film.choose(name, value)
    }
    component Option: Switch {
        property string name
        on: page.chosen[name] ?? false
        onSwitched: on => film.choose(name, on)
    }
    component Languages: TextField {
        property string name
        readonly property string current: (page.chosen[name] ?? []).join(", ")
        width: page.wide ? 200 : 130
        text: current
        onCurrentChanged: text = current
        onEditingFinished: {
            const languages = text.toLowerCase().split(/[\s,;]+/).filter(code => code);
            if (languages.join(", ") !== current) {
                film.choose(name, languages);
            }
        }
    }
    function languageNames(codes: var): string {
        return codes.map(code => host.languageName(code) || code).join(", ");
    }

    Column {
        width: parent.width
        spacing: 4

        Label {
            text: i18nc("@title", "Settings")
            font.pointSize: Look.font.pointSize * 2
            font.weight: Font.DemiBold
        }

        // With mistakes in the file, what is changed here cannot be kept.
        Rectangle {
            width: parent.width
            height: mistake.height + 28
            visible: Boolean(film.mistake)
            radius: 4
            color: Qt.alpha(Look.caution, 0.12)
            border.width: 1
            border.color: Look.line
            Glyph {
                x: 18
                anchors.verticalCenter: parent.verticalCenter
                name: "warning"
                color: Look.caution
            }
            Column {
                id: mistake
                x: 54
                anchors.verticalCenter: parent.verticalCenter
                width: parent.width - x - open.width - 32
                Label {
                    width: parent.width
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    text: i18nc("@info", "There is a mistake in the settings file. Until it is mended, nothing that is changed here will be kept.")
                }
                Label {
                    width: parent.width
                    small: true
                    dim: true
                    wrapMode: Text.Wrap
                    elide: Text.ElideNone
                    font.family: "monospace"
                    text: String(film.mistake ?? "").trim()
                }
            }
            PushButton {
                id: open
                anchors { right: parent.right; rightMargin: 16; verticalCenter: parent.verticalCenter }
                text: i18nc("@action:button", "Open the file")
                onClicked: film.ask({ do: "edit-settings" })
            }
        }

        Group { text: i18nc("@title:group", "Picture") }
        SettingRow {
            title: i18nc("@label", "Quality")
            description: i18nc("@info", "How much work the graphics card does when scaling. Light is for modest ones, or for the battery.")
            QualityBox {}
        }
        SettingRow {
            title: i18nc("@label", "From HDR to SDR")
            description: i18nc("@info", "How the brightest parts get into a screen that is not HDR. On one that is, nothing is converted.")
            ToneMappingBox {}
        }
        SettingRow {
            title: i18nc("@option:check", "Measure each scene")
            description: i18nc("@info", "Otherwise, it goes by what the video says of itself: brighter, if it tells the truth.")
            Option { name: "measurePeak" }
        }
        SettingRow {
            title: i18nc("@option:check", "Convert the gamma of SDR")
            description: i18nc("@info", "Lightens the shadows as mpv does. Without it, the values of the video are not touched.")
            Switch {
                on: page.chosen.sdrGamma === "convert"
                onSwitched: on => film.choose("sdrGamma", on ? "convert" : "keep")
            }
        }
        SettingRow {
            title: i18nc("@option:check", "Smooth the bands")
            description: i18nc("@info", "In skies and shadows of videos with little quality. It also takes some detail.")
            Option { name: "deband" }
        }
        SettingRow {
            title: i18nc("@option:check", "Blend frames")
            description: i18nc("@info", "Evens out the movement when the screen is not a multiple of the video.")
            Option { name: "interpolation" }
        }

        Group { text: i18nc("@title:group", "Languages and subtitles") }
        SettingRow {
            title: i18nc("@label", "Languages of the subtitles")
            description: page.chosen.subtitleLanguages?.length ? page.languageNames(page.chosen.subtitleLanguages)
                : i18nc("@info", "Codes in order, such as “es, en”. Now, that of the system.")
            Languages { name: "subtitleLanguages" }
        }
        SettingRow {
            title: i18nc("@label", "Languages of the audio")
            description: page.chosen.audioLanguages?.length ? page.languageNames(page.chosen.audioLanguages)
                : i18nc("@info", "Codes in order, such as “es, en”. Now, that of the video.")
            Languages { name: "audioLanguages" }
        }
        SettingRow {
            title: i18nc("@label", "Brightness of the subtitles in HDR")
            description: i18nc("@info", "So that they do not dazzle in a dark scene. The usual is 203 cd/m².")
            Stepper {
                step: 10
                from: 40
                to: 1000
                usual: 203
                value: page.chosen.subtitleBrightness ?? 203
                text: i18nc("@info", "%1 cd/m²", Math.round(value))
                onMoved: value => film.choose("subtitleBrightness", value)
            }
        }

        Group { text: i18nc("@title:group", "Sound") }
        SettingRow {
            title: i18nc("@label", "Output")
            AudioOutputBox { width: page.wide ? 280 : 160 }
        }
        SettingRow {
            title: i18nc("@option:check", "Dolby and DTS untouched")
            description: i18nc("@info", "For a receiver to decode them. The sound cannot follow the pace of the screen then, and some frames may be repeated.")
            Option { name: "passthrough" }
        }

        Group { text: i18nc("@title:group", "Playback") }
        SettingRow {
            title: i18nc("@option:check", "Go on where a video was left")
            Option { name: "resume" }
        }
        SettingRow {
            title: i18nc("@option:check", "Remember what has been seen")
            description: i18nc("@info", "On this computer, for the home page and to go on with it.")
            Option { name: "remember" }
        }
        SettingRow {
            title: i18nc("@option:check", "Go on with the next video of the folder")
            Option { name: "playFolder" }
        }
        SettingCard {
            width: parent.width
            glyph: "timer"
            title: i18nc("@label", "Jumps")
            description: i18nc("@info", "How far the arrows and the buttons go.")
            expandable: true
            PanelRow {
                text: i18nc("@label", "Arrows")
                x: 67; width: parent.width - 83
                Seconds { name: "step"; usual: 5 }
            }
            PanelRow {
                text: i18nc("@label", "Arrows with Shift")
                x: 67; width: parent.width - 83
                Seconds { name: "stepSmall"; usual: 1; step: 0.5 }
            }
            PanelRow {
                text: i18nc("@label", "Arrows with Ctrl and Shift")
                x: 67; width: parent.width - 83
                Seconds { name: "stepLarge"; usual: 20; step: 5 }
            }
            PanelRow {
                text: i18nc("@label", "Button for going back")
                x: 67; width: parent.width - 83
                Seconds { name: "stepBackButton"; usual: 10; step: 5 }
            }
            PanelRow {
                text: i18nc("@label", "Button for going forward")
                x: 67; width: parent.width - 83
                Seconds { name: "stepForwardButton"; usual: 30; step: 5 }
            }
        }

        Group { text: i18nc("@title:group", "Window") }
        SettingRow {
            title: i18nc("@option:check", "Say what is being seen")
            description: i18nc("@info", "Such as 4K, HDR10 and the frames per second, next to the controls.")
            Option { name: "details" }
        }
        SettingRow {
            title: i18nc("@option:check", "Pictures over the seek bar")
            description: i18nc("@info", "Of where the mouse points, if the video is on this computer.")
            Option { name: "thumbnails" }
        }
        SettingRow {
            title: i18nc("@label", "Hide the controls after")
            Seconds { name: "hideAfter"; usual: 2.5; step: 0.5; to: 30 }
        }
        SettingRow {
            title: i18nc("@label", "Folder for the pictures of the video")
            description: page.chosen.pictures ?? i18nc("@info", "The one of the desktop.")
            PushButton {
                visible: Boolean(page.chosen.pictures)
                text: i18nc("@action:button", "The usual one")
                onClicked: film.choose("pictures", null)
            }
            PushButton {
                text: i18nc("@action:button", "Choose…")
                onClicked: pictures.active ? pictures.item.open() : pictures.active = true
            }
        }
        SettingCard {
            width: parent.width
            glyph: "keyboard"
            title: i18nc("@label", "Keys")
            description: i18nc("@info", "Those of Media Player Classic, and the ones that you want.")
            expandable: true
            Loader {
                width: parent.width
                active: parent.parent.visible
                sourceComponent: KeySettings { width: parent.width }
            }
        }

        Group { text: i18nc("@title:group", "For more") }
        SettingRow {
            title: i18nc("@label", "Settings file")
            description: i18nc("@info", "All of this, and any option of mpv, in %1", film.settingsFile)
            PushButton {
                text: i18nc("@action:button", "Open")
                onClicked: film.ask({ do: "edit-settings" })
            }
        }
    }
    Loader {
        id: pictures
        active: false
        source: "FolderPicker.qml"
        onLoaded: {
            item.title = i18nc("@title:window", "Folder for the pictures of the video");
            if (page.chosen.pictures) {
                item.currentFolder = host.url(page.chosen.pictures);
            }
            item.open();
        }
    }
    Connections {
        target: pictures.item
        function onPicked(path) {
            film.choose("pictures", path);
        }
    }
}

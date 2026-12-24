import QtQuick

Column {
    id: panel

    readonly property bool hdr: ["pq", "hlg"].includes(film.videoParams?.gamma)
    readonly property bool toSdr: hdr && !(film.output?.hdr ?? false)
    readonly property var knobs: [
        { name: "brightness", value: film.brightness, text: i18nc("@label", "Brightness") },
        { name: "contrast", value: film.contrast, text: i18nc("@label", "Contrast") },
        { name: "saturation", value: film.saturation, text: i18nc("@label", "Saturation") },
        { name: "gamma", value: film.gamma, text: i18nc("@label", "Gamma") },
        { name: "hue", value: film.hue, text: i18nc("@label", "Hue") },
    ]

    PanelSection {
        title: i18nc("@title:group", "HDR")
        PanelRow {
            text: i18nc("@label", "From HDR to SDR")
            note: panel.toSdr ? "" : panel.hdr ? i18nc("@info", "Not used now: the screen is in HDR.") : i18nc("@info", "Not used now: the video is SDR.")
            ComboBox {
                model: [
                    { value: "spline", text: i18nc("@option tone mapping", "Spline") },
                    { value: "bt.2390", text: "BT.2390" },
                    { value: "bt.2446a", text: "BT.2446a" },
                    { value: "st2094-40", text: "ST 2094-40" },
                    { value: "hable", text: "Hable" },
                    { value: "mobius", text: "Mobius" },
                    { value: "reinhard", text: "Reinhard" },
                    { value: "clip", text: i18nc("@option tone mapping", "Cut") },
                ]
                chosen: film.settings.toneMapping ?? "spline"
                onPicked: value => film.choose("toneMapping", value)
            }
        }
        PanelRow {
            text: i18nc("@option:check", "Measure each scene")
            note: i18nc("@info", "Otherwise, it goes by what the video says of itself: brighter, if it tells the truth.")
            Switch {
                on: film.settings.measurePeak ?? true
                onSwitched: on => film.choose("measurePeak", on)
            }
        }
    }
    PanelSection {
        title: i18nc("@title:group", "SDR")
        PanelRow {
            text: i18nc("@option:check", "Convert the gamma")
            note: i18nc("@info", "Lightens the shadows as mpv does. Without it, the values of the video are not touched.")
            Switch {
                on: film.settings.sdrGamma === "convert"
                onSwitched: on => film.choose("sdrGamma", on ? "convert" : "keep")
            }
        }
    }
    PanelSection {
        title: i18nc("@title:group", "Enhancements")
        PanelRow {
            text: i18nc("@option:check", "Smooth the bands")
            note: i18nc("@info", "In skies and shadows of videos with little quality. It also takes some detail.")
            Switch {
                on: film.settings.deband ?? false
                onSwitched: on => film.choose("deband", on)
            }
        }
        PanelRow {
            text: i18nc("@option:check", "Blend frames")
            note: i18nc("@info", "Evens out the movement when the screen is not a multiple of the video.")
            Switch {
                on: film.settings.interpolation ?? false
                onSwitched: on => film.choose("interpolation", on)
            }
        }
        PanelRow {
            text: i18nc("@label", "Interlaced video")
            ComboBox {
                model: [
                    { value: "no", text: i18nc("@option deinterlace", "Leave it") },
                    { value: "auto", text: i18nc("@option deinterlace", "If it is") },
                    { value: "yes", text: i18nc("@option deinterlace", "Always") },
                ]
                chosen: film.deinterlace === true ? "yes" : film.deinterlace === false ? "no" : film.deinterlace ?? "no"
                onPicked: value => film.set("deinterlace", value)
            }
        }
    }
    PanelSection {
        title: i18nc("@title:group", "Shape")
        PanelRow {
            text: i18nc("@label", "Proportion")
            ComboBox {
                model: [
                    { value: "-2", text: i18nc("@option aspect ratio", "Its own") },
                    { value: "1.7778", text: "16:9" },
                    { value: "1.3333", text: "4:3" },
                    { value: "1.85", text: "1,85:1" },
                    { value: "2.35", text: "2,35:1" },
                    { value: "2.39", text: "2,39:1" },
                ]
                chosen: film.videoAspectOverride > 0 ? String(Math.round(film.videoAspectOverride * 10000) / 10000) : "-2"
                onPicked: value => film.set("video-aspect-override", value)
            }
        }
        PanelRow {
            text: i18nc("@option:check", "Fill the screen")
            note: i18nc("@info", "Cuts what does not fit.")
            Switch {
                on: film.panscan > 0
                onSwitched: on => film.set("panscan", on ? 1 : 0)
            }
        }
    }
    PanelSection {
        title: i18nc("@title:group", "Adjustments")
        Repeater {
            model: panel.knobs.length
            PanelRow {
                required property int index
                readonly property var knob: panel.knobs[index]
                text: knob.text
                Slider {
                    width: 130
                    anchors.verticalCenter: parent.verticalCenter
                    from: -100
                    origin: 0
                    text: parent.parent.text
                    value: parent.parent.knob.value
                    // Easy to leave at zero.
                    onMoved: value => film.set(parent.parent.knob.name, Math.abs(value) < 4 ? 0 : value)
                }
                Label {
                    width: 30
                    anchors.verticalCenter: parent.verticalCenter
                    horizontalAlignment: Text.AlignRight
                    font.features: { "tnum": 1 }
                    text: parent.parent.knob.value
                }
            }
        }
        PushButton {
            width: parent.width
            enabled: panel.knobs.some(knob => knob.value !== 0)
            text: i18nc("@action:button", "Leave the video as it is")
            onClicked: panel.knobs.forEach(knob => film.set(knob.name, 0))
        }
    }
}

import QtQuick

/** How HDR gets into a screen that is not. */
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

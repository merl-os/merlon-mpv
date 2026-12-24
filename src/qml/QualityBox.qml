import QtQuick

/** How much work the graphics card does for each frame. */
ComboBox {
    model: [
        { value: "best", text: i18nc("@option quality", "Best") },
        { value: "balanced", text: i18nc("@option quality", "Balanced") },
        { value: "light", text: i18nc("@option quality", "Light") },
    ]
    chosen: film.settings.quality ?? "best"
    onPicked: value => film.choose("quality", value)
}

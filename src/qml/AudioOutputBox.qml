import QtQuick

ComboBox {
    // PipeWire is what there is; the rest are the same devices by other roads.
    model: film.audioDeviceList.filter(device => device.name === "auto" || device.name.startsWith("pipewire/")).map(device => ({
        value: device.name,
        text: device.name === "auto" ? i18nc("@option audio output", "That of the system") : device.description,
    }))
    chosen: film.settings.audioDevice ?? "auto"
    onPicked: value => film.choose("audioDevice", value)
}

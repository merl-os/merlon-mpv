import QtQuick

Column {
    PanelSection {
        PanelRow {
            text: i18nc("@label", "Video")
            Label {
                text: `${film.videoParams?.w ?? 0} × ${film.videoParams?.h ?? 0}`
            }
        }
    }
}

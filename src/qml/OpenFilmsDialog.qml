import QtQuick
import QtQuick.Dialogs

/** Of the system. In a file of its own for its libraries not to be loaded until it is asked for. */
FileDialog {
    parentWindow: host
    title: i18nc("@title:window", "Open")
    fileMode: FileDialog.OpenFiles
    nameFilters: [
        i18nc("@item:inlistbox", "Videos") + " (*.mkv *.mp4 *.m4v *.mov *.avi *.webm *.ts *.m2ts *.mts *.mpg *.mpeg *.vob *.wmv *.flv *.ogv *.3gp *.m3u *.m3u8)",
        i18nc("@item:inlistbox", "All files") + " (*)",
    ]
    onAccepted: film.ask({ do: "open", paths: selectedFiles.map(url => host.path(url)) })
}

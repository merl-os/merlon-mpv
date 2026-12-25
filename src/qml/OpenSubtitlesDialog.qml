import QtQuick
import QtQuick.Dialogs

/** Of the system, like that of the films. */
FileDialog {
    parentWindow: host
    title: i18nc("@title:window", "Load subtitles")
    fileMode: FileDialog.OpenFiles
    currentFolder: host.folder(film.path)
    nameFilters: [
        i18nc("@item:inlistbox", "Subtitles") + " (*.srt *.ass *.ssa *.sup *.sub *.idx *.vtt *.ttml *.smi *.mks)",
        i18nc("@item:inlistbox", "All files") + " (*)",
    ]
    onAccepted: film.ask({ do: "open", paths: selectedFiles.map(url => host.path(url)) })
}

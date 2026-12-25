import QtQuick
import QtQuick.Dialogs

/** Of the system. Through a Loader, for its libraries not to be loaded until it is asked for. */
FolderDialog {
    signal picked(string path)

    parentWindow: host
    onAccepted: picked(host.path(selectedFolder))
}

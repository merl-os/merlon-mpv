import QtQuick

/** An icon that does one of the actions. */
IconButton {
    property string perform

    implicitWidth: 40
    implicitHeight: 40
    text: Actions.tip(perform)
    onClicked: Actions.perform(perform)
}

import QtQuick
import org.kde.kirigami.primitives as Kirigami

/** One of our own icons, in the colour of the text. */
Kirigami.Icon {
    /** Name of a file in src/icons. */
    property string name

    implicitWidth: 20
    implicitHeight: 20
    source: name.length > 0 ? Qt.resolvedUrl(`icons/${name}.svg`) : ""
    isMask: true
    color: Look.ink
}

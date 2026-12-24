import QtQuick

Text {
    property bool small: false
    property bool dim: false

    font.family: small ? Look.smallFont.family : Look.font.family
    font.pointSize: small ? Look.smallFont.pointSize : Look.font.pointSize
    color: dim ? Look.dimInk : Look.ink
    elide: Text.ElideRight
    textFormat: Text.PlainText
}

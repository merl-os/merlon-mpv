pragma ComponentBehavior: Bound

import QtQuick
import QtQuick.Window

/** Everything, for whoever prefers the right button. */
Menu {
    id: menu

    readonly property bool loaded: film.loaded
    readonly property var audio: film.trackList.filter(track => track.type === "audio")
    readonly property var subtitles: film.trackList.filter(track => track.type === "sub")

    component Choices: Menu {
        id: choices
        property var entries: []
        signal chosen(var value)
        Instantiator {
            model: choices.entries
            delegate: MenuItem {
                required property var modelData
                text: modelData.text
                checkable: true
                exclusive: true
                checked: modelData.current
                onTriggered: choices.chosen(modelData.value)
            }
            onObjectAdded: (index, object) => choices.insertItem(index, object)
            onObjectRemoved: (index, object) => choices.removeItem(object)
        }
    }

    MenuItem { perform: "play-pause"; visible: menu.loaded }
    MenuItem { perform: "open" }
    MenuItem { perform: "open-address" }
    MenuSeparator { visible: menu.loaded }
    Choices {
        title: i18nc("@title:menu", "Audio")
        enabled: menu.audio.length > 0
        entries: menu.audio.map(track => ({ value: track.id, current: track.selected, text: [Format.track(track), Format.trackDetails(track)].join(" · ") }))
        onChosen: value => film.set("aid", value)
    }
    Choices {
        title: i18nc("@title:menu", "Subtitles")
        enabled: menu.subtitles.length > 0
        entries: [{ value: "no", current: !menu.subtitles.some(track => track.selected), text: i18nc("@option no subtitles", "None") }].concat(
            menu.subtitles.map(track => ({ value: track.id, current: track.selected, text: Format.track(track) })))
        onChosen: value => film.set("sid", value)
    }
    MenuItem { perform: "load-subtitle"; visible: menu.loaded }
    Choices {
        title: i18nc("@title:menu", "Chapters")
        enabled: film.chapterList.length > 0
        entries: film.chapterList.map((chapter, index) => ({
            value: index, current: film.chapter === index,
            text: `${Format.time(chapter.time)}  ${chapter.title || i18nc("@info", "Chapter %1", index + 1)}`,
        }))
        onChosen: value => film.set("chapter", value)
    }
    Choices {
        title: i18nc("@title:menu", "Speed")
        enabled: menu.loaded
        entries: [0.25, 0.5, 0.75, 0.9, 1, 1.1, 1.25, 1.5, 2].map(speed => ({
            value: speed, current: film.speed === speed, text: i18nc("@info speed", "%1×", Format.brief(speed, 2)),
        }))
        onChosen: value => film.set("speed", value)
    }
    Menu {
        title: i18nc("@title:menu", "Repeat and move")
        enabled: menu.loaded
        MenuItem { perform: "loop-film"; checkable: true; checked: film.loopFile === "inf" || film.loopFile === true }
        MenuItem { perform: "loop-start" }
        MenuItem { perform: "loop-end" }
        MenuItem { perform: "loop-clear" }
        MenuSeparator {}
        MenuItem { perform: "frame-back" }
        MenuItem { perform: "frame-forward" }
        MenuItem { perform: "go-to" }
        MenuItem { perform: "beginning" }
    }
    MenuSeparator { visible: menu.loaded }
    MenuItem { perform: "panel-fidelity"; visible: menu.loaded }
    MenuItem { perform: "statistics"; visible: menu.loaded }
    MenuItem { perform: "panel-picture"; visible: menu.loaded }
    MenuItem { perform: "panel-playlist"; visible: menu.loaded }
    MenuItem { perform: "save-picture"; visible: menu.loaded }
    MenuSeparator { visible: menu.loaded }
    Menu {
        title: i18nc("@title:menu", "Window")
        MenuItem { perform: "full-screen"; checkable: true; checked: host.visibility === Window.FullScreen }
        MenuItem { perform: "on-top" }
        MenuItem { perform: "size-50"; enabled: menu.loaded }
        MenuItem { perform: "size-100"; enabled: menu.loaded }
        MenuItem { perform: "size-200"; enabled: menu.loaded }
    }
    MenuItem { perform: "palette" }
    MenuItem { perform: "settings" }
    MenuItem { perform: "close-film"; visible: menu.loaded }
    MenuItem { perform: "quit" }
}

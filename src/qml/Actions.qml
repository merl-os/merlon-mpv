pragma Singleton

import QtQuick

/** What each action of engine/src/actions.rs is called. */
QtObject {
    readonly property var texts: ({
        "open": i18nc("@action", "Open files…"),
        "open-address": i18nc("@action", "Open an address…"),
        "load-subtitle": i18nc("@action", "Load subtitles…"),
        "save-picture": i18nc("@action", "Save a picture of the video"),
        "close-film": i18nc("@action", "Close the video"),
        "quit": i18nc("@action", "Quit"),

        "play-pause": i18nc("@action", "Play or pause"),
        "stop": i18nc("@action", "Stop"),
        "back-button": i18nc("@action", "Back %1 s", film.settings.stepBackButton),
        "forward-button": i18nc("@action", "Forward %1 s", film.settings.stepForwardButton),
        "back-small": i18nc("@action", "Back %1 s", film.settings.stepSmall),
        "forward-small": i18nc("@action", "Forward %1 s", film.settings.stepSmall),
        "back": i18nc("@action", "Back %1 s", film.settings.step),
        "forward": i18nc("@action", "Forward %1 s", film.settings.step),
        "back-large": i18nc("@action", "Back %1 s", film.settings.stepLarge),
        "forward-large": i18nc("@action", "Forward %1 s", film.settings.stepLarge),
        "frame-back": i18nc("@action", "Previous frame"),
        "frame-forward": i18nc("@action", "Next frame"),
        "beginning": i18nc("@action", "Go to the beginning"),
        "go-to": i18nc("@action", "Go to…"),
        "previous": i18nc("@action", "Previous chapter or video"),
        "next": i18nc("@action", "Next chapter or video"),
        "previous-film": i18nc("@action", "Previous video"),
        "next-film": i18nc("@action", "Next video"),
        "slower": i18nc("@action", "Slower"),
        "faster": i18nc("@action", "Faster"),
        "normal-speed": i18nc("@action", "Normal speed"),
        "loop-start": i18nc("@action", "Repeat from here (A)"),
        "loop-end": i18nc("@action", "Repeat up to here (B)"),
        "loop-clear": i18nc("@action", "Stop repeating A-B"),
        "loop-film": i18nc("@action", "Repeat the video"),

        "volume-up": i18nc("@action", "Louder"),
        "volume-down": i18nc("@action", "Quieter"),
        "mute": i18nc("@action", "Mute"),
        "next-audio": i18nc("@action", "Next audio track"),
        "previous-audio": i18nc("@action", "Previous audio track"),
        "audio-earlier": i18nc("@action", "Bring the audio forward"),
        "audio-later": i18nc("@action", "Delay the audio"),

        "toggle-subtitles": i18nc("@action", "Show or hide the subtitles"),
        "next-subtitle": i18nc("@action", "Next subtitles"),
        "previous-subtitle": i18nc("@action", "Previous subtitles"),
        "subtitles-earlier": i18nc("@action", "Bring the subtitles forward"),
        "subtitles-later": i18nc("@action", "Delay the subtitles"),
        "subtitles-bigger": i18nc("@action", "Bigger subtitles"),
        "subtitles-smaller": i18nc("@action", "Smaller subtitles"),
        "subtitles-up": i18nc("@action", "Move the subtitles up"),
        "subtitles-down": i18nc("@action", "Move the subtitles down"),

        "full-screen": i18nc("@action", "Full screen"),
        "leave": i18nc("@action", "Leave the full screen or what is open"),
        "on-top": i18nc("@action", "Always on top"),
        "size-50": i18nc("@action", "Window at 50% of the video"),
        "size-100": i18nc("@action", "Window at 100% of the video"),
        "size-200": i18nc("@action", "Window at 200% of the video"),
        "panel-fidelity": i18nc("@action", "Fidelity"),
        "statistics": i18nc("@action", "Figures over the video"),
        "panel-picture": i18nc("@action", "Picture"),
        "panel-subtitles": i18nc("@action", "Subtitles"),
        "panel-playlist": i18nc("@action", "Playlist"),
        "panel-audio": i18nc("@action", "Audio"),
        "settings": i18nc("@action", "Settings"),
        "palette": i18nc("@action", "All the actions and their keys"),
    })
    readonly property var groups: ({
        file: i18nc("@title:group of actions", "File"),
        playback: i18nc("@title:group of actions", "Playback"),
        audio: i18nc("@title:group of actions", "Audio"),
        subtitles: i18nc("@title:group of actions", "Subtitles"),
        view: i18nc("@title:group of actions", "View"),
    })

    /** The first of its keys, as people write them. */
    function key(id: string): string {
        return host.keyName(film.shortcuts[id]?.[0] ?? "");
    }
    /** For the tip of a button. */
    function tip(id: string): string {
        const name = key(id);
        return name ? i18nc("@info:tooltip action (key)", "%1 (%2)", texts[id].replace("…", ""), name) : texts[id];
    }
    function perform(id: string) {
        film.ask({ do: "act", action: id });
    }
}

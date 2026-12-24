// SPDX-License-Identifier: GPL-3.0-or-later
//! All that can be done, by its name, and the keys that do it. The keys are those of MPC-HC, for whoever
//! has them in the fingers. The texts are in Actions.qml.

use std::collections::{BTreeMap, HashMap};

pub struct Action {
    pub id: &'static str,
    pub group: &'static str,
    /// As Qt writes them.
    pub keys: &'static [&'static str],
    /// It is done by the window and not by the player.
    pub of_window: bool,
    /// It makes sense without a film.
    pub always: bool,
}

const fn film(group: &'static str, id: &'static str, keys: &'static [&'static str]) -> Action {
    Action { id, group, keys, of_window: false, always: false }
}

const fn window(group: &'static str, id: &'static str, keys: &'static [&'static str]) -> Action {
    Action { id, group, keys, of_window: true, always: true }
}

#[rustfmt::skip]
pub const ACTIONS: &[Action] = &[
    window("file", "open", &["Ctrl+O", "Q"]),
    window("file", "open-address", &["Ctrl+U"]),
    Action { of_window: true, ..film("file", "load-subtitle", &["Ctrl+L"]) },
    film("file", "save-picture", &["F5", "Alt+I"]),
    film("file", "close-film", &["Ctrl+C"]),
    window("file", "quit", &["Alt+X", "Ctrl+Q"]),

    film("playback", "play-pause", &["Space", "Media Play", "Toggle Media Play/Pause"]),
    film("playback", "stop", &[".", "Media Stop"]),
    film("playback", "back-button", &[]),
    film("playback", "forward-button", &[]),
    film("playback", "back-small", &["Shift+Left"]),
    film("playback", "forward-small", &["Shift+Right"]),
    film("playback", "back", &["Left"]),
    film("playback", "forward", &["Right"]),
    film("playback", "back-large", &["Ctrl+Shift+Left"]),
    film("playback", "forward-large", &["Ctrl+Shift+Right"]),
    film("playback", "frame-back", &["Ctrl+Left"]),
    film("playback", "frame-forward", &["Ctrl+Right"]),
    film("playback", "beginning", &["Home"]),
    Action { of_window: true, ..film("playback", "go-to", &["Ctrl+G"]) },
    film("playback", "previous", &["PgUp", "Media Previous"]),
    film("playback", "next", &["PgDown", "Media Next"]),
    film("playback", "previous-film", &["Ctrl+PgUp"]),
    film("playback", "next-film", &["Ctrl+PgDown"]),
    film("playback", "slower", &["Ctrl+Down"]),
    film("playback", "faster", &["Ctrl+Up"]),
    film("playback", "normal-speed", &["Ctrl+R"]),
    film("playback", "loop-start", &["["]),
    film("playback", "loop-end", &["]"]),
    film("playback", "loop-clear", &["\\"]),
    film("playback", "loop-film", &["Ctrl+Shift+R"]),

    film("audio", "volume-up", &["Up", "Volume Up"]),
    film("audio", "volume-down", &["Down", "Volume Down"]),
    film("audio", "mute", &["Ctrl+M", "Volume Mute"]),
    film("audio", "next-audio", &["A"]),
    film("audio", "previous-audio", &["Shift+A"]),
    film("audio", "audio-earlier", &["Num+-"]),
    film("audio", "audio-later", &["Num++"]),

    film("subtitles", "toggle-subtitles", &["W"]),
    film("subtitles", "next-subtitle", &["S"]),
    film("subtitles", "previous-subtitle", &["Shift+S"]),
    film("subtitles", "subtitles-earlier", &["F1"]),
    film("subtitles", "subtitles-later", &["F2"]),
    film("subtitles", "subtitles-bigger", &["Ctrl++", "Ctrl+="]),
    film("subtitles", "subtitles-smaller", &["Ctrl+-"]),
    film("subtitles", "subtitles-up", &["Shift+Up"]),
    film("subtitles", "subtitles-down", &["Shift+Down"]),

    window("view", "full-screen", &["Alt+Return", "F11", "F"]),
    window("view", "leave", &["Esc"]),
    Action { always: true, ..film("view", "on-top", &["Ctrl+A"]) },
    Action { of_window: true, ..film("view", "size-50", &["Alt+1"]) },
    Action { of_window: true, ..film("view", "size-100", &["Alt+2"]) },
    Action { of_window: true, ..film("view", "size-200", &["Alt+3"]) },
    window("view", "panel-fidelity", &["Ctrl+4", "I"]),
    window("view", "panel-picture", &["Ctrl+5"]),
    window("view", "panel-subtitles", &["Ctrl+6"]),
    window("view", "panel-playlist", &["Ctrl+7"]),
    window("view", "panel-audio", &["Ctrl+8"]),
    window("view", "settings", &["O"]),
    window("view", "palette", &["Ctrl+Shift+P", "Ctrl+K", "?", "Shift+?"]),
];

/// If it goes on while the key is held.
pub fn repeats(id: &str) -> bool {
    const NOT: &[&str] = &["button", "film", "audio", "subtitle", "start", "end", "clear"];
    let many = ["back", "forward", "frame", "volume", "audio-", "subtitles-", "slower", "faster"];
    many.iter().any(|start| id.starts_with(start)) && !NOT.iter().any(|end| id.ends_with(end))
}

pub fn find(id: &str) -> Option<&'static Action> {
    ACTIONS.iter().find(|action| action.id == id)
}

/// Keys → name of what they do. `changed`: name → keys, in place of the usual ones.
pub struct Keys(HashMap<String, &'static str>);

impl Keys {
    pub fn new(changed: &BTreeMap<String, Vec<String>>) -> Self {
        let mut keys = HashMap::new();
        for action in ACTIONS.iter().filter(|action| !changed.contains_key(action.id)) {
            keys.extend(action.keys.iter().map(|key| ((*key).to_owned(), action.id)));
        }
        // After, because what somebody has chosen takes the key from who had it.
        for (id, chosen) in changed {
            if let Some(action) = find(id) {
                keys.extend(chosen.iter().map(|key| (key.clone(), action.id)));
            }
        }
        Self(keys)
    }

    pub fn action(&self, key: &str) -> Option<&'static str> {
        self.0.get(key).copied()
    }

    /// `changed` with other keys for an action, `None` for the usual ones. Nobody else keeps them.
    pub fn bind(changed: &mut BTreeMap<String, Vec<String>>, id: &str, keys: Option<Vec<String>>) {
        for others in changed.values_mut() {
            others.retain(|key| !keys.iter().flatten().any(|taken| taken == key));
        }
        match keys {
            Some(keys) => changed.insert(id.to_owned(), keys),
            None => changed.remove(id),
        };
    }

    /// Of an action, those that it still has, in the usual order.
    pub fn of(&self, id: &str, changed: &BTreeMap<String, Vec<String>>) -> Vec<String> {
        let all = match changed.get(id) {
            Some(chosen) => chosen.clone(),
            None => {
                find(id).map(|action| action.keys.iter().map(|key| (*key).to_owned()).collect()).unwrap_or_default()
            }
        };
        all.into_iter().filter(|key| self.action(key) == Some(id)).collect()
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn no_key_does_two_things() {
        let count: usize = ACTIONS.iter().map(|action| action.keys.len()).sum();
        assert_eq!(Keys::new(&BTreeMap::new()).0.len(), count);
    }

    #[test]
    fn a_chosen_key_is_taken_from_who_had_it() {
        let changed = BTreeMap::from([("mute".to_owned(), vec!["Space".to_owned()])]);
        let keys = Keys::new(&changed);
        assert_eq!(keys.action("Space"), Some("mute"));
        assert_eq!(keys.action("Ctrl+M"), None);
        assert!(!keys.of("play-pause", &changed).contains(&"Space".to_owned()));
        assert_eq!(keys.of("mute", &changed), ["Space"]);
    }

    #[test]
    fn a_key_goes_from_one_to_another() {
        let mut changed = BTreeMap::new();
        Keys::bind(&mut changed, "mute", Some(vec!["M".to_owned()]));
        Keys::bind(&mut changed, "go-to", Some(vec!["M".to_owned(), "G".to_owned()]));
        assert_eq!(Keys::new(&changed).action("M"), Some("go-to"));
        assert!(changed["mute"].is_empty());
        Keys::bind(&mut changed, "mute", None);
        assert_eq!(Keys::new(&changed).action("Ctrl+M"), Some("mute"));
    }

    #[test]
    fn only_what_goes_by_steps_repeats() {
        let all: Vec<_> = ACTIONS.iter().map(|action| action.id).filter(|id| repeats(id)).collect();
        assert_eq!(all.len(), 20, "{all:?}");
        assert!(!repeats("play-pause") && !repeats("next-film") && !repeats("full-screen") && !repeats("mute"));
    }

    #[test]
    fn all_have_a_text() {
        let texts = include_str!("../../src/qml/Actions.qml");
        for action in ACTIONS {
            assert!(texts.contains(&format!("\"{}\":", action.id)), "{} has no text in Actions.qml", action.id);
        }
    }
}

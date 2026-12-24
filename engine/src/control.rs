// SPDX-License-Identifier: GPL-3.0-or-later
//! What the interface, the keyboard and the desktop ask for.

use crate::{
    actions::{Keys, find, repeats},
    director::{Director, Film, kebab},
    playlist::{Playlist, is_subtitle, title},
    request::Request,
    settings::Settings,
};
use serde_json::{Value, json};
use std::path::PathBuf;

/// For the answers of mpv that somebody waits for.
const NOTHING: u64 = 0;
const SUBTITLE: u64 = 1;
const PICTURE: u64 = 2;

const VOLUME_STEP: f64 = 5.0;
const DELAY_STEP: f64 = 0.1;
/// The ear needs more precision than the eye.
const AUDIO_DELAY_STEP: f64 = 0.01;
const SPEEDS: &[f64] = &[0.25, 0.5, 0.75, 0.9, 1.0, 1.1, 1.25, 1.5, 1.75, 2.0, 3.0, 4.0];

fn next_speed(speed: f64, faster: bool) -> f64 {
    let next = if faster {
        SPEEDS.iter().find(|step| **step > speed + 0.001)
    } else {
        SPEEDS.iter().rfind(|step| **step < speed - 0.001)
    };
    next.copied().unwrap_or(speed)
}

/// Turns so many of them, `None` being that there is none.
fn turn(ids: &[i64], current: Option<i64>, forward: bool, may_be_none: bool) -> Option<i64> {
    let mut all: Vec<_> = ids.iter().copied().map(Some).collect();
    if may_be_none || all.is_empty() {
        all.insert(0, None);
    }
    let place = all.iter().position(|id| *id == current).unwrap_or(0);
    all[(place + if forward { 1 } else { all.len() - 1 }) % all.len()]
}

impl Director {
    pub fn answer(&mut self, request: Request) {
        match request {
            Request::Open { paths, append } => self.open(&paths, append),
            Request::Key { key, again } => {
                if let Some(action) = self.keys.action(&key)
                    && (!again || repeats(action))
                {
                    self.act(action);
                }
            }
            Request::Act { action } => self.act(&action),
            Request::Seek { to, quick } => {
                let how = if quick { "absolute+keyframes" } else { "absolute+exact" };
                self.ask(NOTHING, &["seek", &format!("{to:.6}"), how]);
            }
            Request::Peek { at } => {
                if self.settings.settings.thumbnails {
                    self.thumbnails.peek(at);
                }
            }
            Request::Set { name, value } => self.set(&name, &value),
            Request::Choose { name, value } => self.choose(&kebab(&name), &value),
            Request::Bind { action, keys } => {
                let mut changed = self.settings.settings.keys.clone();
                Keys::bind(&mut changed, &action, keys);
                self.choose("keys", &json!(changed));
            }
            Request::EditSettings => match self.settings.file() {
                Ok(path) => {
                    let path = path.to_owned();
                    self.event("edit", json!({ "path": path }));
                }
                Err(error) => self.event("error", json!({ "kind": "settings", "text": error.to_string() })),
            },
            Request::ReloadSettings => {
                let before = self.settings.settings.clone();
                if self.settings.reload() {
                    self.changed_settings(&before);
                }
            }
            Request::NightLight { temperature } => self.night_light = temperature,
            Request::Cover { part } => {
                self.covered = part.clamp(0.0, 0.9);
                self.place_subtitles(self.subtitle_height);
            }
            Request::Play { index } => {
                let path = self.playlist.go(index).map(str::to_owned);
                self.load(path);
            }
            Request::Remove { index } => {
                self.playlist.remove(index);
                self.tell_playlist();
            }
            Request::Forget { path } => {
                self.history.forget(path.as_deref());
                self.history.save();
                self.tell(&json!({ "recent": self.history.recent() }));
            }
            Request::Capture { to } => {
                self.capture = Some(to);
                self.video.capture();
            }
            Request::Measure { seconds, to } => self.start_measuring(seconds, to),
        }
    }

    fn choose(&mut self, name: &str, value: &Value) {
        let before = self.settings.settings.clone();
        if let Err(error) = self.settings.set(name, value) {
            self.event("error", json!({ "kind": "settings", "text": error }));
        }
        self.changed_settings(&before);
    }

    fn changed_settings(&mut self, before: &Settings) {
        self.keys = Keys::new(&self.settings.settings.keys);
        self.apply_settings(before);
        self.tell_settings();
    }

    fn ask(&self, id: u64, arguments: &[&str]) {
        if let Err(error) = self.mpv.ask(id, arguments) {
            eprintln!("mediaplayer: {arguments:?}: {error}");
        }
    }

    pub fn reply(&mut self, id: u64, result: Result<Value, String>) {
        match (id, result) {
            (SUBTITLE, Ok(_)) => self.chose_subtitle(),
            (SUBTITLE, Err(error)) => self.event("error", json!({ "kind": "subtitle", "text": error })),
            (PICTURE, Ok(result)) => self.event("osd", json!({ "id": "picture", "value": result["filename"] })),
            (PICTURE, Err(error)) => self.event("error", json!({ "kind": "picture", "text": error })),
            // Such as a seek where it cannot be done.
            (_, Err(error)) => eprintln!("mediaplayer: {error}"),
            _ => {}
        }
    }

    fn osd(&self, id: &str, value: impl Into<Value>) {
        self.event("osd", json!({ "id": id, "value": value.into() }));
    }

    fn open(&mut self, paths: &[String], append: bool) {
        let (subtitles, films): (Vec<_>, Vec<_>) = paths.iter().cloned().partition(|path| is_subtitle(path));
        if films.is_empty() {
            if self.film.is_some() {
                subtitles.iter().for_each(|path| self.add_subtitle(path));
            }
            return;
        }
        if append && self.film.is_some() {
            self.playlist.append(&films);
            self.tell_playlist();
            return;
        }
        self.playlist = Playlist::open(&films);
        let path = self.playlist.current().map(str::to_owned);
        match path {
            Some(_) => self.load(path),
            None => self.event("error", json!({ "kind": "empty", "text": "", "path": films[0] })),
        }
        if let (Some(film), Some(path)) = (&mut self.loading, subtitles.into_iter().next()) {
            film.pending_subtitle = Some(path);
        }
    }

    fn load(&mut self, path: Option<String>) {
        let Some(path) = path else { return };
        // It will not be told of its end until the next one starts.
        self.remember();
        let mut film = Film { path, ..Film::default() };
        let mut options = Vec::new();
        let mut resumed = None;
        if let Some(seen) = self.history.find(&film.path) {
            resumed = seen.resume().filter(|_| self.settings.settings.resume);
            options.extend(resumed.map(|position| format!("start={position:.3}")));
            film.audio.clone_from(&seen.audio);
            film.subtitle.clone_from(&seen.subtitle);
            options.extend(seen.audio.as_ref().map(|id| format!("aid={id}")));
            match &seen.subtitle {
                Some(file) if file.starts_with('/') => film.pending_subtitle = Some(file.clone()),
                Some(id) => options.push(format!("sid={id}")),
                None => {}
            }
        }
        self.tell(&json!({ "loaded": true, "path": film.path, "title": title(&film.path), "eofReached": false }));
        self.tell_playlist();
        // It waits for the first frame to be seen: preparing it takes as long as some of the next ones.
        self.set("pause", &true.into());
        self.starting = Some(false);
        self.paused = false;
        self.tell(&json!({ "pause": false }));
        self.ask(NOTHING, &["loadfile", &film.path, "replace", "-1", &options.join(",")]);
        self.loading = Some(film);
        if let Some(position) = resumed {
            self.event("osd", json!({ "id": "resumed", "value": position }));
        }
    }

    pub fn tell_playlist(&self) {
        self.tell(&json!({ "playlist": self.playlist.describe() }));
    }

    pub fn after_the_end(&mut self) {
        if self.playlist.chosen || self.settings.settings.play_folder {
            let next = self.playlist.step(true).map(str::to_owned);
            self.load(next);
        }
    }

    pub fn add_subtitle(&mut self, path: &str) {
        self.ask(SUBTITLE, &["sub-add", path, "cached"]);
        self.set("sub-visibility", &true.into());
    }

    /// To find it chosen the next time.
    fn chose_subtitle(&mut self) {
        let chosen = self.mpv.value("current-tracks/sub");
        let file = chosen["external-filename"].as_str().map(str::to_owned);
        let id = chosen["id"].as_i64().map(|id| id.to_string());
        if let Some(film) = &mut self.film {
            film.subtitle = file.or(id).or(Some("no".into()));
        }
    }

    pub fn set(&mut self, name: &str, value: &Value) {
        if name == "audio-delay" {
            return self.set_audio_delay(value.as_f64().unwrap_or_default());
        }
        if name == "sub-pos" {
            return self.place_subtitles(value.as_f64().unwrap_or(100.0));
        }
        if name == "pause"
            && let Some(paused) = &mut self.starting
        {
            *paused = *value == true;
            self.paused = *paused;
            return self.tell(&json!({ "pause": value }));
        }
        let text = match value {
            Value::Bool(true) => "yes".into(),
            Value::Bool(false) => "no".into(),
            Value::String(text) => text.clone(),
            other => other.to_string(),
        };
        if let Err(error) = self.mpv.set(name, &text) {
            eprintln!("mediaplayer: {name}={text}: {error}");
        } else if name == "sid" {
            self.chose_subtitle();
        } else if name == "aid"
            && let Some(film) = &mut self.film
        {
            film.audio = Some(text);
        }
    }

    fn number(&self, name: &str) -> f64 {
        self.mpv.number(name).unwrap_or_default()
    }

    fn flag(&self, name: &str) -> bool {
        self.mpv.value(name) == true
    }

    /// Adds `step`, and shows how it ends up.
    fn move_by(&mut self, name: &str, step: f64, (lowest, highest): (f64, f64)) {
        // Without the errors of adding tenths.
        let value = (((self.number(name) + step) * 1000.0).round() / 1000.0).clamp(lowest, highest);
        self.set(name, &value.into());
        self.osd(name, value);
    }

    fn change_track(&mut self, kind: &str, forward: bool) {
        let of_kind: Vec<_> = self.tracks.iter().filter(|track| track.kind == kind).collect();
        let ids: Vec<_> = of_kind.iter().map(|track| track.id).collect();
        let current = of_kind.iter().find(|track| track.selected).map(|track| track.id);
        let next = turn(&ids, current, forward, kind == "sub");
        self.set(if kind == "sub" { "sid" } else { "aid" }, &next.map_or("no".into(), Value::from));
        if kind == "sub" && next.is_some() {
            self.set("sub-visibility", &true.into());
        }
        self.osd(kind, next);
    }

    fn jump(&self, seconds: f64) {
        self.ask(NOTHING, &["seek", &seconds.to_string(), "relative+exact"]);
        self.osd("seek", seconds);
    }

    fn step_film(&mut self, forward: bool) {
        let path = self.playlist.step(forward).map(str::to_owned);
        self.load(path);
    }

    pub fn act(&mut self, id: &str) {
        let Some(action) = find(id) else { return };
        if !action.always && self.film.is_none() {
            return;
        }
        if action.of_window {
            return self.event("act", json!({ "action": id }));
        }
        let steps = &self.settings.settings;
        match id {
            "save-picture" => self.save_picture(),
            "close-film" => self.ask(NOTHING, &["stop"]),

            "play-pause" => {
                if self.ended {
                    self.ask(NOTHING, &["seek", "0", "absolute+exact"]);
                }
                let pause = !self.ended && !self.paused;
                self.set("pause", &pause.into());
                self.osd("pause", pause);
            }
            "stop" => {
                self.set("pause", &true.into());
                self.ask(NOTHING, &["seek", "0", "absolute+exact"]);
                self.osd("stop", Value::Null);
            }
            "back-button" => self.jump(-steps.step_back_button),
            "forward-button" => self.jump(steps.step_forward_button),
            "back-small" => self.jump(-steps.step_small),
            "forward-small" => self.jump(steps.step_small),
            "back" => self.jump(-steps.step),
            "forward" => self.jump(steps.step),
            "back-large" => self.jump(-steps.step_large),
            "forward-large" => self.jump(steps.step_large),
            "frame-back" => {
                self.ask(NOTHING, &["frame-back-step"]);
                self.osd("frame", -1);
            }
            "frame-forward" => {
                self.ask(NOTHING, &["frame-step"]);
                self.osd("frame", 1);
            }
            "beginning" => {
                self.ask(NOTHING, &["seek", "0", "absolute+exact"]);
                self.osd("seek", Value::Null);
            }
            "previous" | "next" => {
                let forward = id == "next";
                let (chapter, last) = (self.number("chapter"), self.number("chapters") - 1.0);
                // Past the last one, the next film. Before the first one, its beginning, and then the previous.
                let at_the_start = self.film.as_ref().is_some_and(|film| film.position < 3.0);
                if last >= 0.0 && if forward { chapter < last } else { chapter > 0.0 || !at_the_start } {
                    self.ask(NOTHING, &["add", "chapter", if forward { "1" } else { "-1" }]);
                    self.osd("chapter", Value::Null);
                } else if forward || at_the_start {
                    self.step_film(forward);
                } else {
                    self.ask(NOTHING, &["seek", "0", "absolute+exact"]);
                    self.osd("seek", Value::Null);
                }
            }
            "previous-film" => self.step_film(false),
            "next-film" => self.step_film(true),
            "slower" | "faster" => {
                let speed = next_speed(self.number("speed"), id == "faster");
                self.set("speed", &speed.into());
                self.osd("speed", speed);
            }
            "normal-speed" => {
                self.set("speed", &1.into());
                self.osd("speed", 1);
            }
            "loop-start" | "loop-end" => {
                let position = self.number("time-pos");
                let end = if id == "loop-start" { "ab-loop-a" } else { "ab-loop-b" };
                self.set(end, &position.into());
                self.osd(end, position);
            }
            "loop-clear" => {
                self.set("ab-loop-a", &"no".into());
                self.set("ab-loop-b", &"no".into());
                self.osd("ab-loop-a", Value::Null);
            }
            "loop-film" => {
                let on = self.mpv.get("loop-file").as_deref() == Some("no");
                self.set("loop-file", &if on { "inf" } else { "no" }.into());
                self.osd("loop-film", on);
            }

            "on-top" => match crate::on_top::toggle(self.video.for_player()) {
                Ok(above) => self.osd("on-top", above),
                Err(error) => self.event("error", json!({ "kind": "on-top", "text": error.to_string() })),
            },

            "volume-up" | "volume-down" => {
                let up = id == "volume-up";
                if up && self.flag("mute") {
                    self.set("mute", &false.into());
                }
                self.move_by("volume", if up { VOLUME_STEP } else { -VOLUME_STEP }, (0.0, 100.0));
            }
            "mute" => {
                let mute = !self.flag("mute");
                self.set("mute", &mute.into());
                self.osd("mute", mute);
            }
            "next-audio" => self.change_track("audio", true),
            "previous-audio" => self.change_track("audio", false),
            "audio-earlier" | "audio-later" => {
                let step = if id == "audio-later" { AUDIO_DELAY_STEP } else { -AUDIO_DELAY_STEP };
                self.set_audio_delay(((self.audio_delay + step) * 1000.0).round() / 1000.0);
                self.osd("audio-delay", self.audio_delay);
            }

            "toggle-subtitles" => {
                let chosen = self.tracks.iter().any(|track| track.kind == "sub" && track.selected);
                if chosen {
                    let visible = !self.flag("sub-visibility");
                    self.set("sub-visibility", &visible.into());
                    self.osd("sub-visibility", visible);
                } else {
                    self.change_track("sub", true);
                }
            }
            "next-subtitle" => self.change_track("sub", true),
            "previous-subtitle" => self.change_track("sub", false),
            "subtitles-earlier" => self.move_by("sub-delay", -DELAY_STEP, (-3600.0, 3600.0)),
            "subtitles-later" => self.move_by("sub-delay", DELAY_STEP, (-3600.0, 3600.0)),
            "subtitles-bigger" => self.move_by("sub-scale", 0.05, (0.2, 4.0)),
            "subtitles-smaller" => self.move_by("sub-scale", -0.05, (0.2, 4.0)),
            "subtitles-up" | "subtitles-down" => {
                let step = if id == "subtitles-up" { -1.0 } else { 1.0 };
                self.place_subtitles((self.subtitle_height + step).clamp(0.0, 150.0));
                self.osd("sub-pos", self.subtitle_height);
            }
            _ => eprintln!("mediaplayer: {id}: nobody does it"),
        }
    }

    /// Of the film as it is, and not as big as it is seen.
    fn save_picture(&self) {
        let Some(film) = &self.film else { return };
        let folder = self.settings.settings.pictures.clone().unwrap_or_else(pictures);
        let time = film.position.max(0.0);
        let (minutes, seconds) = ((time / 60.0) as u64, time % 60.0);
        // Without the colons, which are not liked by all the disks.
        let name = format!("{} {}.{:02}.{seconds:06.3}.png", title(&film.path), minutes / 60, minutes % 60);
        let path = folder.join(name.replace('/', "-"));
        let _ = std::fs::create_dir_all(&folder);
        self.ask(PICTURE, &["screenshot-to-file", &path.to_string_lossy(), "subtitles"]);
    }
}

/// The folder of pictures of the desktop, whatever it is called.
fn pictures() -> PathBuf {
    let home = PathBuf::from(std::env::var_os("HOME").unwrap_or_default());
    let config = std::env::var_os("XDG_CONFIG_HOME").map_or_else(|| home.join(".config"), PathBuf::from);
    let folders = std::fs::read_to_string(config.join("user-dirs.dirs")).unwrap_or_default();
    let named =
        folders.lines().find_map(|line| line.strip_prefix("XDG_PICTURES_DIR=")).map(|name| name.trim_matches('"'));
    match named.map(|name| name.strip_prefix("$HOME/").ok_or(name)) {
        Some(Ok(inside)) => home.join(inside),
        Some(Err(whole)) if whole.starts_with('/') => whole.into(),
        _ => home,
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn speeds_go_by_steps() {
        assert_eq!(next_speed(1.0, true), 1.1);
        assert_eq!(next_speed(1.0, false), 0.9);
        assert_eq!(next_speed(1.3, false), 1.25);
        assert_eq!(next_speed(4.0, true), 4.0);
    }

    #[test]
    fn tracks_go_round() {
        assert_eq!(turn(&[1, 2], Some(2), true, true), None);
        assert_eq!(turn(&[1, 2], None, false, true), Some(2));
        assert_eq!(turn(&[1, 2], Some(2), true, false), Some(1));
        assert_eq!(turn(&[], None, true, false), None);
    }

    #[test]
    fn all_the_actions_are_done_by_somebody() {
        let code = include_str!("control.rs");
        for action in crate::actions::ACTIONS.iter().filter(|action| !action.of_window) {
            assert!(code.contains(&format!("\"{}\"", action.id)), "{}", action.id);
        }
    }
}

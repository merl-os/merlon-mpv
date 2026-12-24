// SPDX-License-Identifier: GPL-3.0-or-later
//! What has been seen and where it was left.

use crate::settings::write;
use serde::{Deserialize, Serialize};
use serde_json::{Value, json};
use std::{
    fs,
    path::{Path, PathBuf},
};

const KEPT: usize = 200;
const SHOWN: usize = 12;

#[derive(Clone, Debug, Default, Deserialize, PartialEq, Serialize)]
#[serde(default)]
pub struct Seen {
    pub path: String,
    pub title: String,
    pub position: f64,
    pub duration: f64,
    /// Chosen tracks, `no` if none: the ones that mpv chooses by itself are not kept.
    #[serde(skip_serializing_if = "Option::is_none")]
    pub audio: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub subtitle: Option<String>,
}

impl Seen {
    /// Where to go on from, if it is worth it: neither the beginning nor the credits.
    pub fn resume(&self) -> Option<f64> {
        let left = self.duration - self.position;
        (self.position > 30.0 && left > (self.duration * 0.05).clamp(10.0, 240.0)).then_some(self.position)
    }
}

#[derive(Debug, Default, Deserialize, Serialize)]
#[serde(default)]
struct Content {
    volume: Option<f64>,
    /// The last one goes first.
    seen: Vec<Seen>,
}

pub struct History {
    path: PathBuf,
    content: Content,
    changed: bool,
}

impl History {
    pub fn load(path: PathBuf) -> Self {
        let content = fs::read(&path).ok().and_then(|text| serde_json::from_slice(&text).ok()).unwrap_or_default();
        Self { path, content, changed: false }
    }

    pub fn find(&self, path: &str) -> Option<&Seen> {
        self.content.seen.iter().find(|seen| seen.path == path)
    }

    pub fn put(&mut self, seen: Seen) {
        self.content.seen.retain(|other| other.path != seen.path);
        self.content.seen.insert(0, seen);
        self.content.seen.truncate(KEPT);
        self.changed = true;
    }

    pub fn forget(&mut self, path: Option<&str>) {
        self.content.seen.retain(|seen| path.is_some_and(|path| seen.path != path));
        self.changed = true;
    }

    pub fn volume(&self) -> f64 {
        self.content.volume.unwrap_or(100.0).clamp(0.0, 100.0)
    }

    pub fn set_volume(&mut self, volume: f64) {
        self.changed |= self.content.volume != Some(volume);
        self.content.volume = Some(volume);
    }

    /// Those that are still there. One on a disk that is not connected now is not forgotten.
    pub fn recent(&self) -> Value {
        self.content
            .seen
            .iter()
            .filter(|seen| seen.path.contains("://") || Path::new(&seen.path).exists())
            .take(SHOWN)
            .map(|seen| {
                json!({
                    "path": seen.path,
                    "title": seen.title,
                    "position": seen.resume().unwrap_or(0.0),
                    "duration": seen.duration,
                    "folder": Path::new(&seen.path).parent().and_then(Path::file_name).map(|name| name.to_string_lossy()),
                })
            })
            .collect()
    }

    pub fn save(&mut self) {
        if std::mem::take(&mut self.changed)
            && let Ok(text) = serde_json::to_vec_pretty(&self.content)
            && let Err(error) = write(&self.path, &text)
        {
            eprintln!("mediaplayer: {}: {error}", self.path.display());
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn seen(path: &str, position: f64) -> Seen {
        Seen { path: path.into(), title: path.into(), position, duration: 6000.0, ..Seen::default() }
    }

    #[test]
    fn neither_the_beginning_nor_the_credits() {
        assert_eq!(seen("a", 10.0).resume(), None);
        assert_eq!(seen("a", 1234.0).resume(), Some(1234.0));
        assert_eq!(seen("a", 5900.0).resume(), None);
        assert_eq!(Seen { duration: 90.0, ..seen("short", 45.0) }.resume(), Some(45.0));
    }

    #[test]
    fn the_last_goes_first_and_only_once() {
        let path = std::env::temp_dir().join(format!("mediaplayer-history-{}/history.json", std::process::id()));
        let mut history = History::load(path.clone());
        for name in ["a", "b", "a"] {
            history.put(seen(name, 100.0));
        }
        history.set_volume(40.0);
        history.save();
        let again = History::load(path);
        assert_eq!(again.content.seen.iter().map(|seen| seen.path.as_str()).collect::<Vec<_>>(), ["a", "b"]);
        assert_eq!(again.volume(), 40.0);
    }
}

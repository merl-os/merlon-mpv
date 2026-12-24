// SPDX-License-Identifier: GPL-3.0-or-later
//! What the interface can ask for.

use serde::Deserialize;
use serde_json::Value;
use std::path::PathBuf;

#[derive(Debug, Deserialize)]
#[serde(tag = "do", rename_all = "kebab-case", deny_unknown_fields)]
pub enum Request {
    /// Files, folders, lists or addresses. If it is a file of subtitles, for the film that there is.
    Open {
        paths: Vec<String>,
        #[serde(default)]
        append: bool,
    },
    /// As Qt writes it, such as `Ctrl+Shift+Left`. `again` if it is only that it is still held.
    Key {
        key: String,
        #[serde(default)]
        again: bool,
    },
    /// One of `actions.rs`.
    Act {
        action: String,
    },
    /// In seconds. Quick is to the nearest keyframe, for while the bar is dragged.
    Seek {
        to: f64,
        #[serde(default)]
        quick: bool,
    },
    /// A small picture of that second, for the seek bar.
    Peek {
        at: f64,
    },
    /// Something of mpv, until the end of the film or of the program.
    Set {
        name: String,
        value: Value,
    },
    /// Something of the settings, for ever. With the names that the interface is told, `likeThis`.
    Choose {
        name: String,
        value: Value,
    },
    /// Other keys for an action, in place of the usual ones, or these again if there are none.
    Bind {
        action: String,
        keys: Option<Vec<String>>,
    },
    /// The file of the settings is going to be opened with something else.
    EditSettings,
    /// In case somebody has written in it.
    ReloadSettings,
    /// How much of the window, from the bottom, is covered by the controls: the subtitles go up. From 0 to 1.
    Cover {
        part: f64,
    },
    /// Plasma is making the screen warmer, in kelvin, or no longer.
    NightLight {
        temperature: Option<f64>,
    },
    /// One of the list.
    Play {
        index: usize,
    },
    Remove {
        index: usize,
    },
    /// One of the recent ones, or all of them.
    Forget {
        #[serde(default)]
        path: Option<String>,
    },
    /// The next frame as the compositor gets it, as a PPM of 10 bits. For the tests.
    Capture {
        to: PathBuf,
    },
    /// How the playback of these seconds goes, after a few to settle. For the tests.
    Measure {
        seconds: f64,
        to: PathBuf,
    },
}

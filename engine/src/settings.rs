// SPDX-License-Identifier: GPL-3.0-or-later
//! What is chosen, in a file that is also meant to be written by hand: only what somebody touches is
//! changed in it, and its comments stay.

use serde::{Deserialize, Serialize};
use std::{collections::BTreeMap, fs, io, path::PathBuf};
use toml_edit::{DocumentMut, Item};

#[derive(Clone, Debug, Deserialize, PartialEq, Serialize)]
#[serde(default, rename_all = "kebab-case")]
pub struct Settings {
    /// `keep`, or `convert` from the curve of the film to gamma 2.2.
    pub sdr_gamma: String,
    pub tone_mapping: String,
    /// Measure each scene, instead of believing what the film says of itself.
    pub measure_peak: bool,
    /// These two change the picture: they are never on by themselves.
    pub deband: bool,
    pub interpolation: bool,

    /// Codes such as `es` or `en`, in order. Empty: subtitles, that of the system; audio, that of the film.
    pub subtitle_languages: Vec<String>,
    pub audio_languages: Vec<String>,
    /// In nits, on an HDR screen.
    pub subtitle_brightness: f64,
    /// Dolby and DTS as they are, for a receiver to decode them.
    pub passthrough: bool,

    /// In seconds.
    pub step_small: f64,
    pub step: f64,
    pub step_large: f64,
    pub step_back_button: f64,
    pub step_forward_button: f64,

    pub resume: bool,
    pub remember: bool,
    /// Go on with the next one of the folder.
    pub play_folder: bool,
    pub details: bool,
    /// Seconds without moving the mouse for the controls to go.
    pub hide_after: f64,
    pub pictures: Option<PathBuf>,

    /// Name of the action → keys, in place of the usual ones.
    pub keys: BTreeMap<String, Vec<String>>,
    /// Any option of mpv, which goes over everything else.
    pub mpv: BTreeMap<String, String>,
}

impl Default for Settings {
    fn default() -> Self {
        Self {
            sdr_gamma: "keep".into(),
            tone_mapping: "spline".into(),
            measure_peak: true,
            deband: false,
            interpolation: false,
            subtitle_languages: Vec::new(),
            audio_languages: Vec::new(),
            subtitle_brightness: 203.0,
            passthrough: false,
            step_small: 1.0,
            step: 5.0,
            step_large: 20.0,
            step_back_button: 10.0,
            step_forward_button: 30.0,
            resume: true,
            remember: true,
            play_folder: false,
            details: true,
            hide_after: 2.5,
            pictures: None,
            keys: BTreeMap::new(),
            mpv: BTreeMap::new(),
        }
    }
}

impl Settings {
    /// Those that are of mpv. What it is told on its own goes last, over the rest.
    pub fn mpv_options(&self) -> Vec<(String, String)> {
        let yes = |yes| if yes { "yes" } else { "no" }.to_owned();
        let brightness = (self.subtitle_brightness.round() as i64).to_string();
        let ours = [
            ("tone-mapping", self.tone_mapping.clone()),
            ("hdr-compute-peak", yes(self.measure_peak)),
            ("deband", yes(self.deband)),
            ("interpolation", yes(self.interpolation)),
            ("slang", self.subtitle_languages.join(",")),
            ("alang", self.audio_languages.join(",")),
            ("sub-hdr-peak", brightness.clone()),
            ("image-subs-hdr-peak", brightness),
            ("audio-spdif", if self.passthrough { "ac3,eac3,truehd,dts-hd" } else { "" }.into()),
        ];
        let theirs = self.mpv.iter().map(|(name, value)| (name.clone(), value.clone()));
        ours.into_iter().map(|(name, value)| (name.to_owned(), value)).chain(theirs).collect()
    }
}

pub struct Store {
    path: PathBuf,
    /// `None` if the file has mistakes: it is not touched until somebody mends it.
    document: Option<DocumentMut>,
    pub settings: Settings,
    pub mistake: Option<String>,
}

impl Store {
    pub fn load(path: PathBuf) -> Self {
        let text = fs::read_to_string(&path).unwrap_or_default();
        let read = || -> Result<(DocumentMut, Settings), String> {
            let document: DocumentMut = text.parse().map_err(|error: toml_edit::TomlError| error.to_string())?;
            let settings = toml_edit::de::from_document(document.clone()).map_err(|error| error.to_string())?;
            Ok((document, settings))
        };
        match read() {
            Ok((document, settings)) => Self { path, document: Some(document), settings, mistake: None },
            Err(mistake) => {
                eprintln!("mediaplayer: {}: {mistake}", path.display());
                Self { path, document: None, settings: Settings::default(), mistake: Some(mistake) }
            }
        }
    }

    /// `name` as in the file.
    pub fn set(&mut self, name: &str, value: &serde_json::Value) -> Result<(), String> {
        let mut all = serde_json::to_value(&self.settings).map_err(|error| error.to_string())?;
        let known = all.as_object_mut().and_then(|all| all.get_mut(name)).ok_or(format!("{name}: no such setting"))?;
        *known = value.clone();
        // Through the types, so that nothing gets in that could not be read later.
        self.settings = serde_json::from_value(all).map_err(|error| format!("{name}: {error}"))?;
        let Some(document) = &mut self.document else {
            return Err(self.mistake.clone().unwrap_or_default());
        };
        let written = toml_edit::ser::to_document(&self.settings).map_err(|error| error.to_string())?;
        document[name] = written.get(name).cloned().unwrap_or(Item::None);
        write(&self.path, document.to_string().as_bytes()).map_err(|error| error.to_string())
    }

    pub fn path(&self) -> &std::path::Path {
        &self.path
    }
}

/// All or nothing, for a power cut not to leave half a file.
pub fn write(path: &std::path::Path, content: &[u8]) -> io::Result<()> {
    if let Some(folder) = path.parent() {
        fs::create_dir_all(folder)?;
    }
    let new = path.with_extension("new");
    fs::write(&new, content)?;
    fs::rename(new, path)
}

/// `variable` as the desktop defines it, or `usual` in the home folder; and inside, our folder.
pub fn folder(variable: &str, usual: &str) -> PathBuf {
    let base = std::env::var_os(variable).map(PathBuf::from).filter(|path| path.is_absolute());
    base.unwrap_or_else(|| PathBuf::from(std::env::var_os("HOME").unwrap_or_default()).join(usual)).join("mediaplayer")
}

#[cfg(test)]
mod tests {
    use super::*;
    use serde_json::json;

    fn file(name: &str, content: &str) -> PathBuf {
        let path = std::env::temp_dir().join(format!("mediaplayer-{}-{name}/settings.toml", std::process::id()));
        write(&path, content.as_bytes()).unwrap();
        path
    }

    #[test]
    fn what_is_written_by_hand_stays() {
        let path = file("comments", "# mine\ndeband = true # just in case\n\n[mpv]\nsub-font = \"Inter\"\n");
        let mut store = Store::load(path.clone());
        assert!(store.settings.deband);
        assert_eq!(store.settings.mpv["sub-font"], "Inter");
        store.set("tone-mapping", &json!("bt.2390")).unwrap();
        let text = fs::read_to_string(&path).unwrap();
        assert!(text.contains("# mine") && text.contains("# just in case") && text.contains("sub-font"), "{text}");
        assert_eq!(Store::load(path).settings.tone_mapping, "bt.2390");
    }

    #[test]
    fn a_file_with_mistakes_is_not_overwritten() {
        let path = file("mistake", "deband = \"maybe\"\n");
        let mut store = Store::load(path.clone());
        assert!(store.mistake.is_some());
        assert!(store.set("deband", &json!(true)).is_err());
        assert!(store.settings.deband); // for now, at least
        assert_eq!(fs::read_to_string(path).unwrap(), "deband = \"maybe\"\n");
    }

    #[test]
    fn only_what_exists_and_of_its_type() {
        let mut store = Store::load(file("types", ""));
        assert!(store.set("nonsense", &json!(1)).is_err());
        assert!(store.set("deband", &json!("yes")).is_err());
        assert!(store.set("keys", &json!({ "mute": ["M"] })).is_ok());
        assert!(store.set("subtitle-languages", &json!(["es", "en"])).is_ok());
        let again = Store::load(store.path().to_owned()).settings;
        assert_eq!(again, store.settings);
    }
}

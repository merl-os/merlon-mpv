// SPDX-License-Identifier: GPL-3.0-or-later
//! What is chosen, in a file that is also meant to be written by hand: only what somebody touches is
//! changed in it, and its comments stay.

use serde::{Deserialize, Serialize};
use std::{collections::BTreeMap, fs, io, path::PathBuf, time::SystemTime};
use toml_edit::{DocumentMut, Item};

#[derive(Clone, Debug, Deserialize, PartialEq, Serialize)]
#[serde(default, rename_all = "kebab-case")]
pub struct Settings {
    /// `best`, `balanced` or `light`.
    pub quality: String,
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
    /// As mpv calls it.
    pub audio_device: String,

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
    /// Over the seek bar.
    pub thumbnails: bool,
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
            quality: "best".into(),
            sdr_gamma: "keep".into(),
            tone_mapping: "spline".into(),
            measure_peak: true,
            deband: false,
            interpolation: false,
            subtitle_languages: Vec::new(),
            audio_languages: Vec::new(),
            subtitle_brightness: 203.0,
            passthrough: false,
            audio_device: "auto".into(),
            step_small: 1.0,
            step: 5.0,
            step_large: 20.0,
            step_back_button: 10.0,
            step_forward_button: 30.0,
            resume: true,
            remember: true,
            play_folder: false,
            details: true,
            thumbnails: true,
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
        // Where mpv has a profile for it, what the profile says.
        let (scale, antiring, percentile, recovery, reduce, exact) = match self.quality.as_str() {
            "light" => ("bilinear", "0", "0", "0", "bilinear", false),
            "balanced" => ("lanczos", "0", "0", "0", "hermite", true),
            _ => ("ewa_lanczossharp", "0.6", "99.995", "0.3", "hermite", true),
        };
        let ours = [
            ("scale", scale.into()),
            ("scale-antiring", antiring.into()),
            ("hdr-peak-percentile", percentile.into()),
            ("hdr-contrast-recovery", recovery.into()),
            ("dscale", reduce.into()),
            ("correct-downscaling", yes(exact)),
            ("linear-downscaling", yes(exact)),
            ("sigmoid-upscaling", yes(exact)),
            ("tone-mapping", self.tone_mapping.clone()),
            ("hdr-compute-peak", yes(self.measure_peak)),
            ("deband", yes(self.deband)),
            ("interpolation", yes(self.interpolation)),
            ("slang", self.subtitle_languages.join(",")),
            ("alang", self.audio_languages.join(",")),
            ("sub-hdr-peak", brightness.clone()),
            ("image-subs-hdr-peak", brightness),
            ("audio-device", self.audio_device.clone()),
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
    /// When the file was written, for knowing if somebody else does it.
    modified: Option<SystemTime>,
}

/// What a file has to begin with, for whoever opens it.
fn template() -> String {
    let mut text = include_str!("settings.toml").to_owned();
    for action in crate::actions::ACTIONS {
        text += &format!("# {} = {:?}\n", action.id, action.keys);
    }
    text
}

fn modified(path: &std::path::Path) -> Option<SystemTime> {
    fs::metadata(path).and_then(|file| file.modified()).ok()
}

impl Store {
    pub fn load(path: PathBuf) -> Self {
        let modified = modified(&path);
        let text = fs::read_to_string(&path).unwrap_or_default();
        let read = || -> Result<(DocumentMut, Settings), String> {
            let document: DocumentMut = text.parse().map_err(|error: toml_edit::TomlError| error.to_string())?;
            let settings = toml_edit::de::from_document(document.clone()).map_err(|error| error.to_string())?;
            Ok((document, settings))
        };
        match read() {
            Ok((document, settings)) => Self { path, document: Some(document), settings, mistake: None, modified },
            Err(mistake) => {
                eprintln!("mediaplayer: {}: {mistake}", path.display());
                Self { path, document: None, settings: Settings::default(), mistake: Some(mistake), modified }
            }
        }
    }

    /// If somebody else has written it. With mistakes, what there was goes on.
    pub fn reload(&mut self) -> bool {
        if modified(&self.path) == self.modified {
            return false;
        }
        let before = std::mem::take(&mut self.settings);
        *self = Self::load(std::mem::take(&mut self.path));
        if self.mistake.is_some() {
            self.settings = before;
        }
        true
    }

    /// The file, to write in it by hand.
    pub fn file(&mut self) -> io::Result<&std::path::Path> {
        if !self.path.exists() {
            write(&self.path, template().as_bytes())?;
            *self = Self::load(std::mem::take(&mut self.path));
        }
        Ok(&self.path)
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
        put(document, name, written.get(name).cloned().unwrap_or(Item::None));
        write(&self.path, document.to_string().as_bytes()).map_err(|error| error.to_string())?;
        self.modified = modified(&self.path);
        Ok(())
    }

    pub fn path(&self) -> &std::path::Path {
        &self.path
    }
}

/// Without how it is written: spaces, quotes and comments.
fn words(item: &Item) -> Option<Vec<&str>> {
    item.as_str().map(|text| vec![text]).or_else(|| item.as_array()?.iter().map(|value| value.as_str()).collect())
}

/// Lists of names, such as that of the keys, go in a section of their own, and only what is different in it is
/// written.
fn put(document: &mut DocumentMut, name: &str, value: Item) {
    let new = match value.into_table() {
        Ok(new) => new,
        Err(value) => {
            document[name] = value;
            return;
        }
    };
    let section = document.entry(name).or_insert_with(toml_edit::table);
    let Some(old) = section.as_table_like_mut() else {
        *section = Item::Table(new);
        return;
    };
    let gone: Vec<_> = old.iter().map(|(key, _)| key.to_owned()).filter(|key| !new.contains_key(key)).collect();
    for key in gone {
        old.remove(&key);
    }
    for (key, value) in &new {
        match old.get_mut(key) {
            Some(before) if words(before) == words(value) => {}
            Some(before) => *before = value.clone(),
            None => {
                old.insert(key, value.clone());
            }
        }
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
    fn keys_go_in_their_section() {
        let path = file("keys", "deband = true\n\n[keys]\n# with the thumb\nmute = [ 'N' ] # mine\nopen = [\"P\"]\n");
        let mut store = Store::load(path.clone());
        store.set("keys", &json!({ "mute": ["N"], "go-to": ["M", "G"] })).unwrap();
        store.set("interpolation", &json!(true)).unwrap();
        let text = fs::read_to_string(&path).unwrap();
        assert!(text.contains("# with the thumb\nmute = [ 'N' ] # mine\ngo-to = [\"M\", \"G\"]\n"), "{text}");
        assert!(!text.contains("open"), "{text}");
        assert_eq!(Store::load(path).settings, store.settings);

        let path = file("no-keys", "");
        let mut store = Store::load(path.clone());
        store.set("keys", &json!({ "mute": ["N"] })).unwrap();
        assert_eq!(fs::read_to_string(&path).unwrap(), "[keys]\nmute = [\"N\"]\n");
    }

    #[test]
    fn the_file_to_begin_with_says_the_truth() {
        let text = template();
        assert_eq!(toml_edit::de::from_str::<Settings>(&text).unwrap(), Settings::default());
        let option = |line: &str| line.split_once(" = ").is_some_and(|(name, _)| !name.contains(' '));
        let all: String = text
            .lines()
            .map(|line| line.strip_prefix("# ").filter(|line| option(line)).unwrap_or(line).to_owned() + "\n")
            .collect();
        let read: Settings = toml_edit::de::from_str(&all).unwrap();
        let mut usual = Settings { pictures: read.pictures.clone(), mpv: read.mpv.clone(), ..Settings::default() };
        usual.keys = crate::actions::ACTIONS
            .iter()
            .map(|action| (action.id.to_owned(), action.keys.iter().map(|key| (*key).to_owned()).collect()))
            .collect();
        assert_eq!(read, usual);
        let known = serde_json::to_value(usual).unwrap();
        for name in known.as_object().unwrap().keys() {
            assert!(all.contains(&format!("\n{name} = ")) || all.contains(&format!("\n[{name}]")), "{name}");
        }
    }

    #[test]
    fn what_somebody_else_writes_is_read() {
        let path = file("reload", "");
        let mut store = Store::load(path.clone());
        assert!(!store.reload());
        store.set("deband", &json!(true)).unwrap();
        assert!(!store.reload());
        let write_later = |text: &str, seconds| {
            fs::write(&path, text).unwrap();
            let later = SystemTime::now() + std::time::Duration::from_secs(seconds);
            fs::File::options().write(true).open(&path).unwrap().set_modified(later).unwrap();
        };
        write_later("step = 7.0\n", 10);
        assert!(store.reload() && store.settings.step == 7.0 && !store.settings.deband);
        write_later("step = \n", 20);
        assert!(store.reload() && store.settings.step == 7.0 && store.mistake.is_some());
        write_later("step = 8.0\n", 30);
        assert!(store.reload() && store.settings.step == 8.0 && store.mistake.is_none());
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

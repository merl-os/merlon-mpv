// SPDX-License-Identifier: GPL-3.0-or-later
//! What comes after: the films that are opened together, or those that are in the same folder.

use serde_json::{Value, json};
use std::{
    cmp::Ordering,
    fs,
    path::{Path, PathBuf},
};

const FILMS: &[&str] = &[
    "3gp", "asf", "avi", "divx", "flv", "m2ts", "m2v", "m4v", "mkv", "mov", "mp4", "mpeg", "mpg", "mts", "mxf", "ogm",
    "ogv", "rm", "rmvb", "ts", "vob", "webm", "wmv", "y4m",
];
const SUBTITLES: &[&str] = &["ass", "idx", "lrc", "mks", "scc", "smi", "srt", "ssa", "sub", "sup", "ttml", "vtt"];

const ADDRESSES: &[&str] = &["ftp", "ftps", "http", "https", "rtmp", "rtmps", "rtsp", "sftp", "smb", "srt"];

fn has_extension(path: &Path, list: &[&str]) -> bool {
    path.extension().is_some_and(|extension| list.contains(&extension.to_string_lossy().to_lowercase().as_str()))
}

pub fn is_subtitle(path: &str) -> bool {
    has_extension(Path::new(path), SUBTITLES)
}

/// Numbers by their value, so that "2" goes before "10", and without case.
pub fn natural(a: &str, b: &str) -> Ordering {
    let (mut a, mut b) =
        (a.chars().flat_map(char::to_lowercase).peekable(), b.chars().flat_map(char::to_lowercase).peekable());
    let number = |text: &mut std::iter::Peekable<_>| {
        let mut digits = String::new();
        while let Some(digit) = text.next_if(char::is_ascii_digit) {
            digits.push(digit);
        }
        digits.trim_start_matches('0').to_owned()
    };
    loop {
        match (a.peek().copied(), b.peek().copied()) {
            (None, None) => return Ordering::Equal,
            (None, _) => return Ordering::Less,
            (_, None) => return Ordering::Greater,
            (Some(x), Some(y)) if x.is_ascii_digit() && y.is_ascii_digit() => {
                let (x, y) = (number(&mut a), number(&mut b));
                match x.len().cmp(&y.len()).then_with(|| x.cmp(&y)) {
                    Ordering::Equal => {}
                    other => return other,
                }
            }
            (Some(x), Some(y)) if x == y => {
                a.next();
                b.next();
            }
            (Some(x), Some(y)) => return x.cmp(&y),
        }
    }
}

#[derive(Default)]
pub struct Playlist {
    items: Vec<String>,
    index: usize,
    /// Chosen by somebody, and not just what there was in the folder.
    pub chosen: bool,
}

impl Playlist {
    /// Files, folders, lists or addresses.
    pub fn open(paths: &[String]) -> Self {
        if let [path] = paths
            && Path::new(path).is_file()
            && !is_list(path)
        {
            let items = path_folder(path).map(|folder| films(&folder)).unwrap_or_default();
            // It may have an extension that is not known.
            return match items.iter().position(|item| item == path) {
                Some(index) => Self { items, index, chosen: false },
                None => Self { items: vec![path.clone()], index: 0, chosen: false },
            };
        }
        let items = paths
            .iter()
            .flat_map(|path| {
                if Path::new(path).is_dir() {
                    films(Path::new(path))
                } else if is_list(path) {
                    read_list(Path::new(path))
                } else {
                    vec![path.clone()]
                }
            })
            .collect();
        Self { items, index: 0, chosen: true }
    }

    pub fn append(&mut self, paths: &[String]) {
        self.items.extend(Self::open_each(paths));
        self.chosen = true;
    }

    fn open_each(paths: &[String]) -> Vec<String> {
        paths
            .iter()
            .flat_map(|path| if Path::new(path).is_dir() { films(Path::new(path)) } else { vec![path.clone()] })
            .collect()
    }

    pub fn current(&self) -> Option<&str> {
        self.items.get(self.index).map(String::as_str)
    }

    pub fn go(&mut self, index: usize) -> Option<&str> {
        self.items.get(index)?;
        self.index = index;
        self.current()
    }

    pub fn step(&mut self, forward: bool) -> Option<&str> {
        self.go(if forward { self.index + 1 } else { self.index.checked_sub(1)? })
    }

    pub fn remove(&mut self, index: usize) {
        if index < self.items.len() && index != self.index {
            self.items.remove(index);
            self.index -= usize::from(index < self.index);
        }
    }

    pub fn describe(&self) -> Value {
        json!({ "items": self.items.iter().map(|path| json!({ "path": path, "name": title(path) })).collect::<Value>(), "index": self.index })
    }
}

pub fn name(path: &str) -> String {
    if path.contains("://") {
        return path.to_owned();
    }
    Path::new(path).file_name().map_or(path.into(), |name| name.to_string_lossy().into_owned())
}

/// For people: without the extension, which says nothing of the film.
pub fn title(path: &str) -> String {
    let name = name(path);
    match name.rsplit_once('.') {
        Some((title, extension)) if !title.is_empty() && extension.len() < 6 && !path.contains("://") => title.into(),
        _ => name,
    }
}

fn path_folder(path: &str) -> Option<PathBuf> {
    Path::new(path).parent().map(Path::to_owned)
}

fn films(folder: &Path) -> Vec<String> {
    let mut films: Vec<_> = fs::read_dir(folder)
        .into_iter()
        .flatten()
        .flatten()
        .map(|entry| entry.path())
        .filter(|path| has_extension(path, FILMS) && path.is_file())
        .filter(|path| !path.file_name().is_some_and(|name| name.to_string_lossy().starts_with('.')))
        .filter_map(|path| path.to_str().map(str::to_owned))
        .collect();
    films.sort_by(|a, b| natural(a, b));
    films
}

/// Those with parts of a stream inside are not lists of films.
fn is_list(path: &str) -> bool {
    has_extension(Path::new(path), &["m3u", "m3u8"])
        && fs::read_to_string(path).is_ok_and(|text| !text.contains("#EXT-X-"))
}

fn read_list(path: &Path) -> Vec<String> {
    let folder = path.parent().unwrap_or(Path::new("/"));
    fs::read_to_string(path)
        .unwrap_or_default()
        .lines()
        .map(|line| line.trim_start_matches('\u{feff}').trim())
        .filter(|line| !line.is_empty() && !line.starts_with('#'))
        .filter_map(|line| match line.split_once("://") {
            // mpv has others that are not addresses, and a list may come from anywhere.
            Some((kind, _)) => ADDRESSES.contains(&kind.to_lowercase().as_str()).then(|| line.to_owned()),
            None => Some(folder.join(line).to_string_lossy().into_owned()),
        })
        .collect()
}

#[cfg(test)]
mod tests {
    use super::*;

    fn folder(name: &str, files: &[&str]) -> PathBuf {
        let folder = std::env::temp_dir().join(format!("mediaplayer-{name}-{}", std::process::id()));
        fs::create_dir_all(&folder).unwrap();
        for file in files {
            fs::write(folder.join(file), "").unwrap();
        }
        folder
    }

    #[test]
    fn numbers_are_ordered_by_value() {
        let mut names = ["Cap 10", "cap 2", "Cap 01", "Bonus", "Cap 1b"];
        names.sort_by(|a, b| natural(a, b));
        assert_eq!(names, ["Bonus", "Cap 01", "Cap 1b", "cap 2", "Cap 10"]);
    }

    #[test]
    fn one_file_brings_those_of_its_folder() {
        let folder = folder("folder", &["e2.mkv", "e10.mkv", "e1.mkv", "e1.srt", ".hidden.mkv"]);
        let path = |name: &str| folder.join(name).to_string_lossy().into_owned();
        let mut list = Playlist::open(&[path("e2.mkv")]);
        assert!(!list.chosen);
        assert_eq!(list.current(), Some(path("e2.mkv").as_str()));
        assert_eq!(list.step(true), Some(path("e10.mkv").as_str()));
        assert_eq!(list.step(true), None);
        assert_eq!(list.step(false), Some(path("e2.mkv").as_str()));
        list.remove(0);
        assert_eq!(list.current(), Some(path("e2.mkv").as_str()));
    }

    #[test]
    fn a_list_is_read_and_a_stream_is_not() {
        let folder = folder("lists", &["a.mkv"]);
        fs::write(folder.join("list.m3u"), "#EXTM3U\na.mkv\nhttps://example.org/b.mkv\nedl://c.mkv\n").unwrap();
        fs::write(folder.join("stream.m3u8"), "#EXTM3U\n#EXT-X-VERSION:3\npart1.ts\n").unwrap();
        let open = |name: &str| Playlist::open(&[folder.join(name).to_string_lossy().into_owned()]).items;
        assert_eq!(
            open("list.m3u"),
            [folder.join("a.mkv").to_string_lossy().into_owned(), "https://example.org/b.mkv".into()]
        );
        assert_eq!(open("stream.m3u8").len(), 1);
    }
}

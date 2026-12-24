// SPDX-License-Identifier: GPL-3.0-or-later
//! The translations are kept by hand: checks that nothing is missing from them nor left over.

use std::{
    collections::{BTreeMap, BTreeSet},
    fs,
    path::{Path, PathBuf},
};

/// Context, text and, if it has one, plural.
type Text = Vec<String>;

fn files(folder: &str, endings: &[&str]) -> Vec<PathBuf> {
    let mut files = Vec::new();
    let mut folders = vec![Path::new(env!("CARGO_MANIFEST_DIR")).join("..").join(folder)];
    while let Some(folder) = folders.pop() {
        for entry in fs::read_dir(folder).unwrap() {
            let path = entry.unwrap().path();
            if path.is_dir() {
                folders.push(path);
            } else if path.extension().is_some_and(|ending| endings.iter().any(|known| ending == *known)) {
                files.push(path);
            }
        }
    }
    files.sort();
    files
}

/// The string in quotes that `text` starts with, as it is written, and what follows.
fn quoted(text: &str) -> Option<(String, &str)> {
    let inside = text.trim_start().strip_prefix('"')?;
    let mut escaped = false;
    let end = inside.find(|letter| {
        let end = letter == '"' && !escaped;
        escaped = letter == '\\' && !escaped;
        end
    })?;
    Some((inside[..end].to_owned(), &inside[end + 1..]))
}

fn used() -> BTreeSet<Text> {
    let mut used = BTreeSet::new();
    for file in files("src", &["cpp", "h", "qml"]) {
        let content = fs::read_to_string(&file).unwrap();
        for (place, _) in content.match_indices("i18n") {
            let call = &content[place..];
            let count = match call.split_once('(').map(|(name, _)| name) {
                Some("i18nc") => 2,
                Some("i18ncp") => 3,
                Some(name) if name.chars().all(char::is_alphanumeric) => panic!("{}: {name}", file.display()),
                _ => continue,
            };
            let mut rest = call.split_once('(').unwrap().1;
            let mut text = Text::new();
            for _ in 0..count {
                let (string, after) = quoted(rest).unwrap_or_else(|| {
                    panic!("{}: a text that is not written there: {}", file.display(), call.lines().next().unwrap())
                });
                text.push(string);
                rest = after.trim_start().trim_start_matches(',');
            }
            used.insert(text);
        }
    }
    used
}

/// What it is for → its translations.
fn translated(file: &Path) -> BTreeMap<Text, Vec<String>> {
    let mut all = BTreeMap::new();
    for entry in fs::read_to_string(file).unwrap().split("\n\n") {
        let (mut text, mut translations) = (Text::new(), Vec::new());
        for line in entry.lines() {
            let Some((name, value)) = line.split_once(' ') else { continue };
            let Some((value, _)) = quoted(value) else { continue };
            match name {
                "msgctxt" | "msgid" | "msgid_plural" => text.push(value),
                "msgstr" | "msgstr[0]" | "msgstr[1]" => translations.push(value),
                _ => {}
            }
        }
        // The first one is the header, without a context.
        if text.len() > 1 {
            let again = all.insert(text.clone(), translations);
            assert!(again.is_none(), "{}: twice: {text:?}", file.display());
        }
    }
    all
}

/// `%1`, `%2`… in order.
fn places(text: &str) -> Vec<char> {
    let mut places: Vec<_> = text.split('%').skip(1).filter_map(|rest| rest.chars().next()).collect();
    places.retain(char::is_ascii_digit);
    places.sort_unstable();
    places
}

#[test]
fn everything_is_translated() {
    let used = used();
    assert!(used.len() > 300, "{}", used.len());
    let languages = files("po", &["po"]);
    assert!(!languages.is_empty());
    for file in languages {
        let known = translated(&file);
        let mut wrong = Vec::new();
        wrong.extend(used.iter().filter(|text| !known.contains_key(*text)).map(|text| format!("missing: {text:?}")));
        wrong.extend(known.keys().filter(|text| !used.contains(*text)).map(|text| format!("not used: {text:?}")));
        for (text, translations) in &known {
            // For the singular "one frame" would do, but none does it.
            let fits = |translation: &String| !translation.is_empty() && places(translation) == places(&text[1]);
            if translations.len() != text.len() - 1 || !translations.iter().all(fits) {
                wrong.push(format!("bad translation: {text:?}: {translations:?}"));
            }
        }
        assert!(wrong.is_empty(), "{}:\n{}", file.display(), wrong.join("\n"));
    }
}

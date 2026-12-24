// SPDX-License-Identifier: GPL-3.0-or-later
//! Whether what is seen is what the film has, and if not, why. It only judges: the facts come from
//! `director.rs`, and what each finding is called and how it is mended is in `Fidelity.qml`.

use crate::screens::{Mode, Profile, Screen};
use serde::Serialize;
use serde_json::{Value, json};

/// How much mpv can change the speed for the frames to fit the refreshes (`video-sync-max-video-change`).
const ELASTIC: f64 = 0.01;
/// Frames that last more or less than they should, of the last ones, for it to be a finding. One may come from
/// anything that has moved on the screen.
const LATE: u64 = 3;
/// In kelvin. That of daylight, which is the white of films.
const DAYLIGHT: f64 = 6500.0;
/// In pixels, for the roundings.
const ABOUT: f64 = 2.0;

/// From best to worst.
#[derive(Clone, Copy, Debug, Eq, Ord, PartialEq, PartialOrd, Serialize)]
#[serde(rename_all = "lowercase")]
pub enum Level {
    /// Worth knowing, but the picture is the same.
    Note,
    /// Nobody can tell from here. It is said, and never taken for good.
    Unknown,
    /// Something changes the picture because there is no other way, or because somebody has asked for it.
    Adapted,
    /// Quality is lost for no reason.
    Degraded,
}

#[derive(Clone, Copy, Debug, Default, PartialEq, Serialize)]
pub struct Sound {
    pub rate: f64,
    pub channels: i64,
}

#[derive(Clone, Debug, Default, PartialEq, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct Facts {
    // The film.
    pub codec: String,
    pub profile: String,
    pub width: f64,
    pub height: f64,
    pub bits: u32,
    pub transfer: String,
    pub primaries: String,
    /// In nits, or 0 if it does not say.
    pub film_peak: f64,
    /// That of the scene, if it is being measured.
    pub scene_peak: f64,
    pub dolby_vision: Option<i64>,
    /// Frames per second, 0 if they are not regular.
    pub rate: f64,
    pub interlaced: bool,

    // How it is decoded and drawn.
    pub decoder: Option<String>,
    /// Frames that have not been shown: of the last ones, and since it was opened.
    pub lost: u64,
    pub lost_in_all: u64,
    pub drawn_width: f64,
    pub drawn_height: f64,
    pub scaler: String,
    pub tone_mapping: String,
    /// That the graphics card takes for each frame.
    pub milliseconds: f64,
    pub renderer: String,
    pub deinterlaced: bool,
    pub gamma_converted: bool,
    pub adjusted: bool,
    /// With less work than it takes to do it well.
    pub light: bool,
    pub debanded: bool,
    pub blended: bool,
    pub shaders: usize,
    pub stretched: bool,
    pub cropped: bool,
    pub speed: f64,

    // What the compositor gets.
    pub output_bits: u32,
    pub output_hdr: bool,
    /// In nits, with the white at 203, as mpv and the film count them.
    pub output_peak: f64,
    /// The film fits in the screen, and nobody has touched its brightness or its colours.
    pub untouched: bool,
    pub refused: bool,

    // Up to the eye.
    pub screen: Option<Screen>,
    /// In kelvin, if Plasma is making the screen warmer.
    pub night_light: Option<f64>,
    pub refresh_rate: f64,
    /// Of the last ones: how many there have been, and how many have not lasted what they should.
    pub frames: u64,
    pub late: u64,
    /// Without the compositor drawing anything.
    pub direct: bool,

    // The sound.
    pub sound: Option<String>,
    pub sound_in: Option<Sound>,
    pub sound_out: Option<Sound>,
    pub passthrough: bool,
    /// What it is sped up by for the picture to go with the screen.
    pub sound_speed: f64,
}

#[derive(Clone, Debug, PartialEq, Serialize)]
pub struct Finding {
    pub id: &'static str,
    /// Where it happens, of those of `Fidelity.path`.
    pub step: &'static str,
    pub level: Level,
    /// What the text needs.
    #[serde(flatten)]
    pub with: Value,
}

fn step(id: &str) -> &'static str {
    match id {
        "dolby-vision-layer" | "interlaced" => "film",
        "processor" | "lost" => "decoder",
        "refused" | "fewer-bits" => "output",
        "night-light" => "compositor",
        "no-screen" | "no-profile" => "screen",
        "no-pace" | "uneven" | "too-slow" | "late" => "pace",
        "fewer-channels" | "other-rate" | "sound-stretched" => "sound",
        _ => "drawing",
    }
}

/// Each frame lasts as many refreshes as the others.
fn even(refresh: f64, rate: f64) -> bool {
    let each = refresh / rate;
    each.round() >= 1.0 && (each / each.round() - 1.0).abs() <= ELASTIC
}

/// The refresh rate of the screen that is best for this film, without changing its size.
fn better(screen: &Screen, rate: f64) -> Option<Mode> {
    let same = |mode: &&Mode| (mode.width, mode.height) == (screen.mode.width, screen.mode.height);
    // 47.952 before 48 for 23.976, and then the fastest.
    let exact = |mode: &Mode| {
        let each = mode.rate / rate;
        (each / each.round() - 1.0).abs() < 0.0002
    };
    screen
        .modes
        .iter()
        .filter(same)
        .filter(|mode| even(mode.rate, rate))
        .max_by(|a, b| exact(a).cmp(&exact(b)).then(a.rate.total_cmp(&b.rate)))
        .copied()
}

impl Facts {
    fn hdr(&self) -> bool {
        matches!(self.transfer.as_str(), "pq" | "hlg")
    }

    /// From worst to best.
    pub fn findings(&self) -> Vec<Finding> {
        use Level::{Adapted, Degraded, Note, Unknown};
        let mut findings = Vec::new();
        let mut add = |id, level, with| findings.push(Finding { id, step: step(id), level, with });
        let none = || json!({});
        let screen = self.screen.clone().unwrap_or_default();

        // Film.
        match self.dolby_vision {
            // The second layer has part of the picture, and there is no free decoder that adds it.
            Some(7) => add("dolby-vision-layer", Adapted, none()),
            _ if self.interlaced && !self.deinterlaced => add("interlaced", Degraded, none()),
            _ => {}
        }

        // Decoder.
        if self.decoder.is_none() {
            add("processor", Note, none());
        }
        if self.lost > 0 {
            add(
                "lost",
                Degraded,
                json!({ "count": self.lost, "processor": self.decoder.is_none(), "light": self.light }),
            );
        }

        // Drawing.
        if self.hdr() && !self.output_hdr {
            add(
                "hdr-to-sdr",
                Adapted,
                json!({ "can": screen.can_hdr, "on": screen.hdr, "white": screen.white, "peak": screen.peak }),
            );
        } else if self.hdr() && !self.untouched {
            add("too-bright", Adapted, json!({ "film": self.film_peak, "screen": self.output_peak }));
        } else if !self.hdr() && matches!(self.primaries.as_str(), "bt.2020" | "display-p3" | "dci-p3" | "adobe") {
            add("wide-gamut", Adapted, none());
        }
        if self.gamma_converted && !self.hdr() {
            add("gamma-converted", Adapted, none());
        }
        for (id, yes) in [
            ("adjusted", self.adjusted),
            ("light", self.light),
            ("debanded", self.debanded),
            ("blended", self.blended),
            ("shaders", self.shaders > 0),
            ("deinterlaced", self.deinterlaced),
            ("stretched", self.stretched),
            ("cropped", self.cropped),
        ] {
            if yes {
                add(id, Adapted, none());
            }
        }
        if self.speed > 0.0 && (self.speed - 1.0).abs() > 0.0005 {
            add("speed", Adapted, json!({ "speed": self.speed }));
        }
        if self.drawn_width > 0.0 && self.drawn_width < self.width - ABOUT && self.drawn_height < self.height - ABOUT {
            let whole = f64::from(screen.mode.width) > self.drawn_width + ABOUT
                && f64::from(screen.mode.height) > self.drawn_height + ABOUT;
            add("shrunk", Adapted, json!({ "part": self.drawn_width / self.width, "whole": whole }));
        }

        // What the compositor gets, and what it does with it.
        if self.refused {
            add("refused", if self.hdr() { Degraded } else { Unknown }, none());
        }
        if self.output_bits > 0 && self.output_bits < self.bits {
            add("fewer-bits", Adapted, json!({ "film": self.bits, "output": self.output_bits }));
        }
        if let Some(temperature) = self.night_light.filter(|temperature| (temperature - DAYLIGHT).abs() > 50.0) {
            add("night-light", Degraded, json!({ "temperature": temperature }));
        }

        // Screen.
        match &self.screen {
            None => add("no-screen", Unknown, none()),
            Some(screen) => {
                let profile = if screen.hdr { &screen.hdr_profile } else { &screen.profile };
                if *profile == Profile::Assumed {
                    add("no-profile", Unknown, json!({ "hdr": screen.hdr }));
                }
            }
        }

        // Pace.
        let rate = self.rate * if self.speed > 0.0 { self.speed } else { 1.0 };
        if rate <= 0.0 {
            add("no-pace", Unknown, none());
        } else if self.refresh_rate > 0.0 && !self.blended && !even(self.refresh_rate, rate) {
            // If there is a better one, it is for no reason.
            let better = better(&screen, rate).map(|mode| mode.rate);
            let level = if better.is_some() { Degraded } else { Adapted };
            let id = if self.refresh_rate < rate { "too-slow" } else { "uneven" };
            add(id, level, json!({ "rate": rate, "refresh": self.refresh_rate, "better": better }));
        }
        if self.late >= LATE {
            add("late", Degraded, json!({ "count": self.late, "frames": self.frames }));
        }

        // Sound.
        if let (Some(before), Some(after)) = (self.sound_in, self.sound_out)
            && !self.passthrough
        {
            if after.channels < before.channels {
                add("fewer-channels", Adapted, json!({ "film": before.channels, "output": after.channels }));
            }
            if (after.rate - before.rate).abs() > 1.0 {
                add("other-rate", Note, json!({ "film": before.rate, "output": after.rate }));
            } else if (self.sound_speed - 1.0).abs() > 0.000_01 {
                add("sound-stretched", Note, json!({ "part": self.sound_speed - 1.0 }));
            }
        }

        findings.sort_by_key(|finding| std::cmp::Reverse(finding.level));
        findings
    }

    /// For the interface.
    pub fn report(&self) -> Value {
        let findings = self.findings();
        let verdict = match findings.first().map(|finding| finding.level) {
            Some(Level::Degraded) => "degraded",
            Some(Level::Adapted) => "adapted",
            _ => "faithful",
        };
        let sure = findings.iter().all(|finding| finding.level != Level::Unknown);
        json!({ "verdict": verdict, "sure": sure, "findings": findings, "facts": self })
    }
}

/// Of each colour, from the name of a pixel format of mpv: `yuv420p10`, `p010`, `nv12`…
pub fn bits(format: &str) -> u32 {
    let digits = |text: &str| text.chars().take_while(char::is_ascii_digit).collect::<String>();
    let after = |start: usize| digits(&format[start..]).parse::<u32>().ok();
    let bits = match format.as_bytes() {
        // P010, P210, P410: with the first digit for how the colour is stored.
        [b'p', b'0'..=b'4', b'1', _, ..] => after(2),
        _ => ["yuv420p", "yuv422p", "yuv444p", "yuva420p", "yuva444p", "gbrp", "gbrap", "gray", "xv", "y"]
            .into_iter()
            .find_map(|start| format.starts_with(start).then(|| after(start.len()))?),
    };
    match bits {
        // What is kept in 16 has 12: there are no films with more.
        Some(16) => 12,
        Some(bits @ 9..=14) => bits,
        _ => 8,
    }
}

/// From the value of PQ, from 0 to 1, to nits. SMPTE ST 2084.
pub fn nits(value: f64) -> f64 {
    const M1: f64 = 2610.0 / 16384.0;
    const M2: f64 = 2523.0 / 4096.0 * 128.0;
    const C1: f64 = 3424.0 / 4096.0;
    const C2: f64 = 2413.0 / 4096.0 * 32.0;
    const C3: f64 = 2392.0 / 4096.0 * 32.0;
    let value = value.clamp(0.0, 1.0).powf(1.0 / M2);
    10_000.0 * ((value - C1).max(0.0) / (C2 - C3 * value)).powf(1.0 / M1)
}

#[cfg(test)]
mod tests {
    use super::*;

    const CINEMA: f64 = 24000.0 / 1001.0;

    fn mode(rate: f64) -> Mode {
        Mode { width: 3840, height: 2160, rate }
    }

    /// A television that can do everything, with its own profile and at twice the speed of the cinema.
    fn television() -> Screen {
        Screen {
            name: "DP-1".into(),
            mode: mode(47.952),
            modes: [23.976, 47.952, 50.0, 59.94, 60.0].map(mode).to_vec(),
            can_hdr: true,
            hdr: true,
            profile: Profile::Maker,
            hdr_profile: Profile::Maker,
            peak: 1000.0,
            white: 203.0,
            ..Screen::default()
        }
    }

    /// An HDR film on it, full screen.
    fn perfect() -> Facts {
        Facts {
            codec: "hevc".into(),
            width: 3840.0,
            height: 2160.0,
            bits: 10,
            transfer: "pq".into(),
            primaries: "bt.2020".into(),
            film_peak: 1000.0,
            rate: CINEMA,
            decoder: Some("nvdec".into()),
            drawn_width: 3840.0,
            drawn_height: 2160.0,
            speed: 1.0,
            output_bits: 10,
            output_hdr: true,
            output_peak: 1000.0,
            untouched: true,
            screen: Some(television()),
            refresh_rate: 47.952,
            frames: 480,
            sound_speed: 1.0,
            ..Facts::default()
        }
    }

    /// The same in SDR, on a usual screen that knows its colours.
    fn plain() -> Facts {
        Facts {
            transfer: "bt.1886".into(),
            primaries: "bt.709".into(),
            bits: 8,
            output_hdr: false,
            untouched: false,
            screen: Some(Screen { can_hdr: false, hdr: false, ..television() }),
            ..perfect()
        }
    }

    /// The verdict, and what it is for.
    #[track_caller]
    fn expect(facts: &Facts, verdict: &str, ids: &[&str]) {
        let report = facts.report();
        let found: Vec<_> = facts.findings().iter().map(|finding| finding.id).collect();
        assert_eq!((report["verdict"].as_str().unwrap(), &found[..]), (verdict, ids));
    }

    #[test]
    fn nothing_to_say_is_faithful() {
        expect(&perfect(), "faithful", &[]);
        expect(&plain(), "faithful", &[]);
        assert_eq!(perfect().report()["sure"], true);
        // Making it bigger is what the screen asks for.
        expect(&Facts { width: 1920.0, height: 1080.0, ..perfect() }, "faithful", &[]);
        // Wider than the screen, with bands above and below.
        let wide = Facts { width: 3840.0, height: 1600.0, drawn_height: 1600.0, ..perfect() };
        expect(&wide, "faithful", &[]);
    }

    #[test]
    fn what_nobody_knows_is_said() {
        let assumed = Screen { hdr_profile: Profile::Assumed, ..television() };
        for facts in [
            (Facts { screen: Some(assumed), ..perfect() }, "no-profile"),
            (Facts { screen: None, ..perfect() }, "no-screen"),
            (Facts { rate: 0.0, ..perfect() }, "no-pace"),
            (Facts { refused: true, ..plain() }, "refused"),
        ] {
            expect(&facts.0, "faithful", &[facts.1]);
            assert_eq!(facts.0.report()["sure"], false);
        }
        // The one of HDR does not count while it is off.
        let screen = Screen { hdr_profile: Profile::Assumed, hdr: false, ..television() };
        expect(&Facts { screen: Some(screen), ..plain() }, "faithful", &[]);
    }

    #[test]
    fn hdr_without_an_hdr_screen_is_adapted() {
        let off = Screen { hdr: false, ..television() };
        let facts = Facts { output_hdr: false, untouched: false, screen: Some(off), ..perfect() };
        expect(&facts, "adapted", &["hdr-to-sdr"]);
        let finding = &facts.findings()[0];
        assert_eq!((&finding.with["can"], &finding.with["on"]), (&json!(true), &json!(false)));
    }

    #[test]
    fn what_the_screen_cannot_do_is_adapted() {
        expect(&Facts { untouched: false, output_peak: 600.0, ..perfect() }, "adapted", &["too-bright"]);
        expect(&Facts { primaries: "bt.2020".into(), ..plain() }, "adapted", &["wide-gamut"]);
        expect(&Facts { output_bits: 8, ..perfect() }, "adapted", &["fewer-bits"]);
        expect(&Facts { dolby_vision: Some(7), ..perfect() }, "adapted", &["dolby-vision-layer"]);
        expect(&Facts { dolby_vision: Some(8), ..perfect() }, "faithful", &[]);
    }

    #[test]
    fn what_somebody_has_asked_for_is_adapted() {
        for (facts, id) in [
            (Facts { gamma_converted: true, ..plain() }, "gamma-converted"),
            (Facts { adjusted: true, ..perfect() }, "adjusted"),
            (Facts { light: true, ..perfect() }, "light"),
            (Facts { debanded: true, ..perfect() }, "debanded"),
            (Facts { blended: true, ..perfect() }, "blended"),
            (Facts { shaders: 2, ..perfect() }, "shaders"),
            (Facts { stretched: true, ..perfect() }, "stretched"),
            (Facts { cropped: true, ..perfect() }, "cropped"),
            (Facts { speed: 2.0, ..perfect() }, "speed"),
        ] {
            expect(&facts, "adapted", &[id]);
        }
    }

    #[test]
    fn a_window_smaller_than_the_film_loses_detail() {
        let facts = Facts { drawn_width: 1920.0, drawn_height: 1080.0, ..perfect() };
        expect(&facts, "adapted", &["shrunk"]);
        assert_eq!(facts.findings()[0].with["whole"], true);
        let small = Mode { width: 1920, height: 1080, rate: 47.952 };
        let facts = Facts { screen: Some(Screen { mode: small, ..television() }), ..facts };
        assert_eq!(facts.findings()[0].with["whole"], false); // it is already as big as it can be
    }

    #[test]
    fn interlaced_video() {
        expect(&Facts { interlaced: true, ..plain() }, "degraded", &["interlaced"]);
        expect(&Facts { interlaced: true, deinterlaced: true, ..plain() }, "adapted", &["deinterlaced"]);
    }

    #[test]
    fn cinema_at_60_hz() {
        let facts = Facts { refresh_rate: 60.0, ..perfect() };
        expect(&facts, "degraded", &["uneven"]);
        assert_eq!(facts.findings()[0].with["better"], 47.952);
        // Without anything better, that is what there is.
        let only = Screen { modes: vec![mode(29.56), mode(60.0)], ..television() };
        expect(&Facts { screen: Some(only), ..facts.clone() }, "adapted", &["uneven"]);
        // And if it has been smoothed, it is another thing.
        expect(&Facts { blended: true, ..facts }, "adapted", &["blended"]);
    }

    #[test]
    fn the_paces_that_fit() {
        let at = |rate, refresh_rate| Facts { rate, refresh_rate, ..perfect() };
        for (rate, refresh) in [(24.0, 47.952), (CINEMA, 119.88), (25.0, 50.0), (30.0, 60.0), (59.94, 60.0)] {
            expect(&at(rate, refresh), "faithful", &[]);
        }
        expect(&at(25.0, 60.0), "degraded", &["uneven"]);
        expect(&at(60.0, 47.952), "degraded", &["too-slow"]);
        // Faster on purpose: it no longer fits.
        expect(&Facts { speed: 1.1, ..perfect() }, "adapted", &["speed", "uneven"]);
    }

    #[test]
    fn what_goes_wrong_is_degraded() {
        expect(&Facts { lost: 2, lost_in_all: 5, ..perfect() }, "degraded", &["lost"]);
        expect(&Facts { late: 3, ..perfect() }, "degraded", &["late"]);
        expect(&Facts { late: 2, ..perfect() }, "faithful", &[]);
        expect(&Facts { night_light: Some(4500.0), ..perfect() }, "degraded", &["night-light"]);
        expect(&Facts { night_light: Some(6500.0), ..perfect() }, "faithful", &[]);
        expect(&Facts { refused: true, ..perfect() }, "degraded", &["refused"]);
    }

    #[test]
    fn what_does_not_change_the_picture_is_only_a_note() {
        expect(&Facts { decoder: None, ..perfect() }, "faithful", &["processor"]);
        let sound = |rate, channels| Some(Sound { rate, channels });
        let facts = Facts { sound_in: sound(48000.0, 6), sound_out: sound(48000.0, 6), ..perfect() };
        expect(&facts, "faithful", &[]);
        expect(&Facts { sound_speed: 1.001, ..facts.clone() }, "faithful", &["sound-stretched"]);
        expect(&Facts { sound_out: sound(44100.0, 6), ..facts.clone() }, "faithful", &["other-rate"]);
        expect(&Facts { sound_out: sound(48000.0, 2), ..facts.clone() }, "adapted", &["fewer-channels"]);
        // To a receiver that will know what to do.
        expect(&Facts { sound_out: sound(192_000.0, 2), passthrough: true, ..facts }, "faithful", &[]);
    }

    #[test]
    fn the_worst_goes_first() {
        let facts = Facts { decoder: None, adjusted: true, refresh_rate: 60.0, screen: None, ..perfect() };
        let levels: Vec<_> = facts.findings().iter().map(|finding| finding.level).collect();
        assert_eq!(levels, [Level::Adapted, Level::Adapted, Level::Unknown, Level::Note]);
    }

    /// Each one has to have its words there.
    #[test]
    fn the_interface_can_say_all() {
        let words = include_str!("../../src/qml/Fidelity.qml");
        let source = include_str!("fidelity.rs").split("#[cfg(test)]").next().unwrap();
        let ids =
            source.split("add(").skip(1).filter_map(|rest| rest.trim_start().strip_prefix('"')?.split('"').next());
        let table = source.split("for (id, yes) in [").nth(1).unwrap().split(']').next().unwrap();
        let ids: Vec<_> = ids.chain(table.split('"').skip(1).step_by(2)).chain(["too-slow", "uneven"]).collect();
        assert!(ids.len() > 25, "{ids:?}");
        for id in ids {
            assert!(words.contains(&format!("case \"{id}\":")), "{id}");
        }
    }

    #[test]
    fn bits_of_the_formats() {
        for (format, expected) in
            [("p010", 10), ("p012", 12), ("p016", 12), ("p210", 10), ("nv12", 8), ("yuv420p", 8), ("yuv420p10", 10)]
        {
            assert_eq!(bits(format), expected, "{format}");
        }
        assert_eq!((bits("yuv444p12"), bits("gbrp10"), bits("gray"), bits("")), (12, 10, 8, 8));
    }

    #[test]
    fn nits_of_pq() {
        assert!((nits(1.0) - 10_000.0).abs() < 0.01);
        assert!((nits(0.508_078_4) - 100.0).abs() < 0.1);
        assert!(nits(0.0).abs() < 1e-9);
    }
}

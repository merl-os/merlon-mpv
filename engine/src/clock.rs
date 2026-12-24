// SPDX-License-Identifier: GPL-3.0-or-later
//! How long each frame of the film is really on the screen, from the times the compositor gives.
//!
//! A film of 24 fps on a display of 60 Hz has to alternate 2 and 3 refreshes; anything else is a stutter.

use serde_json::{Value, json};
use std::collections::BTreeMap;

#[derive(Clone, Debug, Default)]
pub struct PresentClock {
    refresh: i64,
    last: i64,
    /// When the current frame of the film came up.
    shown: i64,
    commits: u64,
    discarded: u64,
    direct: u64,
    gaps: u64,
    /// Refreshes on the screen → how many frames.
    durations: BTreeMap<i64, u64>,
    /// From each refresh until it is known here: how many, their sum and that of their squares, in ms.
    delays: (u64, f64, f64),
    longest_delay: f64,
}

impl PresentClock {
    /// Times in ns. `repeat`: the same frame of the film once more. `direct`: without composition.
    pub fn presented(&mut self, time: i64, refresh: i64, repeat: bool, direct: bool) {
        if refresh > 0 {
            self.refresh = refresh;
        }
        self.commits += 1;
        self.direct += u64::from(direct);
        if self.last > 0 && self.refreshes(time - self.last) > 1 {
            self.gaps += 1;
        }
        self.last = time;
        if repeat {
            return;
        }
        if self.shown > 0 {
            *self.durations.entry(self.refreshes(time - self.shown)).or_default() += 1;
        }
        self.shown = time;
    }

    /// What mpv takes for the time of the refresh is when it is told, so it matters that this hardly varies.
    pub fn told(&mut self, delay: i64) {
        let delay = delay as f64 / 1e6;
        let (count, sum, squares) = &mut self.delays;
        *count += 1;
        *sum += delay;
        *squares += delay * delay;
        self.longest_delay = self.longest_delay.max(delay);
    }

    pub fn discarded(&mut self) {
        self.discarded += 1;
    }

    fn refreshes(&self, span: i64) -> i64 {
        if self.refresh > 0 { (span as f64 / self.refresh as f64).round() as i64 } else { 0 }
    }

    pub fn refresh_rate(&self) -> f64 {
        if self.refresh > 0 { 1e9 / self.refresh as f64 } else { 0.0 }
    }

    /// How many frames of the film there have been, and how many of them have not lasted what they should.
    /// `film_rate`: frames per second of the film, to know which durations are right.
    pub fn frames(&self, film_rate: f64) -> (u64, u64) {
        let ideal = if film_rate > 0.0 { self.refresh_rate() / film_rate } else { 0.0 };
        // Almost a multiple, like 23.976 at 48 Hz, is played as the multiple.
        let right = if (ideal - ideal.round()).abs() < 0.01 {
            ideal.round()..=ideal.round()
        } else {
            ideal.floor()..=ideal.ceil()
        };
        let off = self.durations.iter().filter(|(length, _)| !right.contains(&(**length as f64)));
        (self.durations.values().sum(), off.map(|(_, count)| count).sum())
    }

    /// Commits that have been seen, and how many of them without composition.
    pub fn commits(&self) -> (u64, u64) {
        (self.commits, self.direct)
    }

    pub fn report(&self, film_rate: f64) -> Value {
        let (frames, off) = self.frames(film_rate);
        let (count, sum, squares) = self.delays;
        let mean = if count > 0 { sum / count as f64 } else { 0.0 };
        let deviation = if count > 0 { (squares / count as f64 - mean * mean).max(0.0).sqrt() } else { 0.0 };
        json!({
            "toldAfterMs": { "mean": mean, "deviation": deviation, "longest": self.longest_delay },
            "refreshRate": self.refresh_rate(),
            "commits": self.commits,
            "discarded": self.discarded,
            "direct": self.direct,
            "gaps": self.gaps,
            "frames": frames,
            "framesOffCadence": off,
            "refreshesPerFrame": self.durations.iter().map(|(length, count)| (length.to_string(), json!(count)))
                .collect::<serde_json::Map<_, _>>(),
        })
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const HZ60: i64 = 16_666_667;

    fn play(pattern: &[i64], refresh: i64) -> PresentClock {
        let mut clock = PresentClock::default();
        let mut time = 1_000_000_000;
        for length in pattern.iter().cycle().take(100) {
            for refreshes in 0..*length {
                clock.presented(time, refresh, refreshes > 0, true);
                time += refresh;
            }
        }
        clock
    }

    #[test]
    fn film_at_60_hz_alternates() {
        let report = play(&[2, 3], HZ60).report(24000.0 / 1001.0);
        assert_eq!(report["framesOffCadence"], 0);
        assert_eq!(report["gaps"], 0);
        assert_eq!(report["refreshesPerFrame"]["2"], 50);
    }

    #[test]
    fn a_frame_that_stays_too_long_is_seen() {
        assert_eq!(play(&[2, 3, 2, 4], HZ60).report(24000.0 / 1001.0)["framesOffCadence"], 24);
    }

    #[test]
    fn at_twice_the_speed_all_last_the_same() {
        let refresh = 1_000_000_000 / 48;
        assert_eq!(play(&[2], refresh).report(24000.0 / 1001.0)["framesOffCadence"], 0);
        assert!(play(&[2, 3], refresh).report(24000.0 / 1001.0)["framesOffCadence"].as_u64() > Some(40));
    }

    #[test]
    fn a_missed_refresh_is_a_gap() {
        let mut clock = PresentClock::default();
        for tick in [1, 2, 4, 5] {
            clock.presented(tick * HZ60, HZ60, false, false);
        }
        assert_eq!(clock.report(60.0)["gaps"], 1);
    }
}

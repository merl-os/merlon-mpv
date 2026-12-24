// SPDX-License-Identifier: GPL-3.0-or-later
//! What the film is drawn as, from what the display can do.

use serde_json::{Value, json};

/// SDR white, in cd/m², for mpv and for BT.2408.
pub const SDR_WHITE: f64 = 203.0;

/// CIE xy of red, green, blue and white.
pub type Gamut = [[f64; 2]; 4];

/// What the compositor would like to be given for the display a surface is on. Luminances in cd/m².
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct DisplayColor {
    pub reference: f64,
    pub maximum: f64,
    /// The darkest and the brightest that the display can do.
    pub target_minimum: f64,
    pub target_maximum: f64,
    pub gamut: Option<Gamut>,
}

impl DisplayColor {
    /// How many times brighter than SDR white the display can go.
    pub fn headroom(&self) -> f64 {
        let peak = if self.target_maximum > 0.0 { self.target_maximum } else { self.maximum };
        if self.reference > 0.0 && peak > 0.0 { peak / self.reference } else { 1.0 }
    }

    /// An HDR display may be described with a relative curve that goes above its own white.
    pub fn is_hdr(&self) -> bool {
        self.headroom() > 1.0001
    }
}

/// What a film says of itself. Luminances in cd/m², and 0 what it does not say.
#[derive(Clone, Copy, Debug, Default, PartialEq)]
pub struct FilmColor {
    pub hdr: bool,
    /// The SDR curve that is to be left as it is, by its name in mpv.
    pub curve: Option<&'static str>,
    /// Of the screen on which it was mastered.
    pub minimum: f64,
    pub maximum: f64,
    pub gamut: Option<Gamut>,
    /// Of its brightest pixel, and of its brightest frame on average.
    pub max_cll: f64,
    pub max_fall: f64,
}

/// The curves of an SDR screen. Any other, like those of the cameras, has to be converted.
const SDR_CURVES: [&str; 8] =
    ["bt.1886", "srgb", "gamma1.8", "gamma2.0", "gamma2.2", "gamma2.4", "gamma2.6", "gamma2.8"];

pub fn sdr_curve(name: &str) -> Option<&'static str> {
    SDR_CURVES.into_iter().find(|curve| *curve == name)
}

impl FilmColor {
    /// The brightest that can come, if it is known. The two that say it are often wrong, so the worst.
    pub fn peak(&self) -> Option<f64> {
        let peak = self.maximum.max(self.max_cll);
        (peak > 0.0).then_some(peak)
    }
}

/// The same value goes to mpv, as options, and to the compositor, as the description of the surface: if
/// the two do not say the same, the colours are wrong. With one exception, `Sdr::curve`.
#[derive(Clone, Copy, Debug, PartialEq)]
pub enum OutputColor {
    /// Gamma 2.2 and BT.709. `curve` is what mpv is told in place of 2.2 for it to leave the values of an SDR
    /// film as they are, which is how other players show them. Converted, their shadows are lighter.
    Sdr { curve: &'static str },
    /// PQ and BT.2020. `peak` is in mpv's scale, where SDR white is always 203. `film` is what it was before
    /// mpv lowered it to that peak, or what it still is if `untouched`: the display can do all of it.
    Hdr { peak: f64, film: FilmColor, untouched: bool },
}

impl OutputColor {
    pub fn choose(display: &DisplayColor, film: &FilmColor) -> Self {
        if !film.hdr || !display.is_hdr() {
            return Self::Sdr { curve: film.curve.unwrap_or("gamma2.2") };
        }
        // In Wayland the luminances only mean something next to the reference, and that of PQ is 203: a
        // display with its white at 300 and a peak of 600 is, for mpv, one that goes from 203 to 406.
        let peak = (display.headroom() * SDR_WHITE).clamp(SDR_WHITE, 10_000.0);
        Self::Hdr { peak, film: *film, untouched: film.peak().is_some_and(|brightest| brightest <= peak + 0.5) }
    }

    /// Without a value, the one that the user has chosen or that mpv has.
    pub fn mpv_options(&self) -> [(&'static str, Option<String>); 7] {
        let (transfer, primaries, peak) = match self {
            Self::Sdr { curve } => (*curve, "bt.709", SDR_WHITE),
            Self::Hdr { peak, .. } => ("pq", "bt.2020", *peak),
        };
        let untouched = match self {
            Self::Hdr { film, untouched: true, .. } => Some(film),
            _ => None,
        };
        // By default mpv measures the peak of what it draws and gets some more than there is, so it would
        // compress a film that needs nothing. And it moves the black of the film to that of the display.
        let if_untouched = |value: &str| untouched.map(|_| value.to_owned());
        let contrast = untouched.filter(|film| film.minimum > 0.0).map(|film| peak.round() / film.minimum);
        [
            ("target-trc", Some(transfer.into())),
            ("target-prim", Some(primaries.into())),
            ("target-peak", Some((peak.round() as i64).to_string())),
            ("hdr-compute-peak", if_untouched("no")),
            ("tone-mapping", if_untouched("clip")),
            ("gamut-mapping-mode", if_untouched("clip")),
            ("target-contrast", contrast.map(|contrast| contrast.round().to_string())),
        ]
    }

    /// For the interface.
    pub fn describe(&self) -> Value {
        match self {
            Self::Sdr { curve } => json!({ "hdr": false, "curve": curve }),
            Self::Hdr { peak, untouched, .. } => json!({ "hdr": true, "peak": peak.round(), "untouched": untouched }),
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    const SDR: DisplayColor =
        DisplayColor { reference: 200.0, maximum: 200.0, target_minimum: 0.01, target_maximum: 200.0, gamut: None };
    const HDR: DisplayColor = DisplayColor { maximum: 10_000.0, target_maximum: 400.0, ..SDR };
    const FILM: FilmColor = FilmColor {
        hdr: true,
        curve: None,
        minimum: 0.0001,
        maximum: 1000.0,
        gamut: None,
        max_cll: 900.0,
        max_fall: 200.0,
    };

    const CONVERTED: OutputColor = OutputColor::Sdr { curve: "gamma2.2" };

    fn values(options: [(&'static str, Option<String>); 7]) -> [String; 7] {
        options.map(|(_, value)| value.unwrap_or("-".into()))
    }

    #[test]
    fn an_hdr_film_needs_an_hdr_display() {
        assert_eq!(OutputColor::choose(&SDR, &FILM), CONVERTED);
        assert_eq!(OutputColor::choose(&HDR, &FilmColor::default()), CONVERTED);
        assert!(matches!(OutputColor::choose(&HDR, &FILM), OutputColor::Hdr { .. }));
    }

    #[test]
    fn nothing_known_of_the_display_is_sdr() {
        assert_eq!(OutputColor::choose(&DisplayColor::default(), &FILM), CONVERTED);
    }

    #[test]
    fn the_peak_is_relative_to_white() {
        let OutputColor::Hdr { peak, .. } = OutputColor::choose(&HDR, &FILM) else { panic!() };
        assert!((peak - 406.0).abs() < 1e-9); // twice the white, whatever the white is
    }

    #[test]
    fn mpv_and_the_compositor_are_told_the_same() {
        let options = OutputColor::choose(&HDR, &FILM).mpv_options();
        assert_eq!(values(options), ["pq", "bt.2020", "406", "-", "-", "-", "-"]);
        let options = CONVERTED.mpv_options();
        assert_eq!(values(options), ["gamma2.2", "bt.709", "203", "-", "-", "-", "-"]);
    }

    #[test]
    fn an_sdr_film_keeps_its_curve() {
        let film = |name| FilmColor { curve: sdr_curve(name), ..FilmColor::default() };
        for display in [SDR, HDR] {
            let transfer = |name| OutputColor::choose(&display, &film(name)).mpv_options()[0].1.clone().unwrap();
            assert_eq!(transfer("bt.1886"), "bt.1886");
            assert_eq!(transfer("srgb"), "srgb");
            assert_eq!(transfer("s-log2"), "gamma2.2");
        }
    }

    #[test]
    fn a_film_that_the_display_can_do_is_left_alone() {
        let display = DisplayColor { target_maximum: 1000.0, reference: 203.0, ..HDR };
        let options = OutputColor::choose(&display, &FILM).mpv_options();
        assert_eq!(values(options), ["pq", "bt.2020", "1000", "no", "clip", "clip", "10000000"]);

        let untouched = |film| matches!(OutputColor::choose(&display, &film), OutputColor::Hdr { untouched: true, .. });
        assert!(!untouched(FilmColor { max_cll: 1200.0, ..FILM }));
        assert!(!untouched(FilmColor { maximum: 0.0, max_cll: 0.0, ..FILM })); // who knows what will come
    }
}

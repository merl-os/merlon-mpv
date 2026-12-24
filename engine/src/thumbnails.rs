// SPDX-License-Identifier: GPL-3.0-or-later
//! Small pictures of the film that is open, from its keyframes: those of the seek bar and the one that it is
//! remembered with. They come from another mpv, which draws in memory and does not touch the graphics card.

use crate::{
    fidelity::nits,
    mpv::{Mpv, NO_SCRIPTS, check, sys},
    output::SDR_WHITE,
};
use std::{
    ffi::{c_char, c_int, c_void},
    path::PathBuf,
    ptr::null_mut,
    sync::{Arc, Condvar, Mutex, PoisonError},
    thread::JoinHandle,
    time::{Duration, Instant},
};

/// In pixels, for a screen with a good scale.
const LARGEST: (f64, f64) = (400.0, 300.0);
/// Without anybody asking for more, what the film takes in memory is given back.
const IDLE: Duration = Duration::from_secs(30);
/// For a frame to come. With some files it never does.
const PATIENCE: Duration = Duration::from_secs(4);
/// Where the picture to remember it with is, for it not to be the logo of the studio.
const FACE: f64 = 0.2;

pub struct Picture<'a> {
    /// Where it has to be kept, or `None` if it is for now.
    pub file: Option<PathBuf>,
    /// Four bytes each: red, green, blue and nothing.
    pub pixels: &'a [u8],
    pub size: (c_int, c_int),
}

#[derive(Default)]
struct Wanted {
    film: Option<String>,
    at: Option<f64>,
    face: Option<PathBuf>,
    /// mpv has another frame.
    frame: bool,
    quit: bool,
}

#[derive(Default)]
struct Shared {
    wanted: Mutex<Wanted>,
    changed: Condvar,
}

impl Shared {
    fn change(&self, change: impl FnOnce(&mut Wanted)) {
        change(&mut self.wanted.lock().unwrap_or_else(PoisonError::into_inner));
        self.changed.notify_all();
    }
}

pub struct Thumbnails {
    shared: Arc<Shared>,
    thread: Option<JoinHandle<()>>,
}

impl Thumbnails {
    pub fn new(give: impl Fn(&Picture) + Send + 'static) -> std::io::Result<Self> {
        let shared = Arc::new(Shared::default());
        let thread = std::thread::Builder::new().name("thumbnails".into()).spawn({
            let shared = shared.clone();
            move || run(&shared, &give)
        })?;
        Ok(Self { shared, thread: Some(thread) })
    }

    /// Only of a file: from the network it would be too much.
    pub fn of(&self, path: Option<&str>) {
        self.shared.change(|wanted| {
            wanted.film = path.filter(|path| path.starts_with('/')).map(str::to_owned);
            (wanted.at, wanted.face) = (None, None);
        });
    }

    /// The nearest that there is to it. If it does not have time for all, the last one counts.
    pub fn peek(&self, at: f64) {
        self.shared.change(|wanted| wanted.at = Some(at));
    }

    pub fn face(&self, file: PathBuf) {
        self.shared.change(|wanted| wanted.face = Some(file));
    }
}

impl Drop for Thumbnails {
    fn drop(&mut self) {
        self.shared.change(|wanted| wanted.quit = true);
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
    }
}

fn run(shared: &Arc<Shared>, give: &impl Fn(&Picture)) {
    let mut artist: Option<Artist> = None;
    // What is on its way, and since when.
    let mut doing: Option<(Option<PathBuf>, Instant)> = None;
    loop {
        let (mut wanted, idle) = {
            let wanted = shared.wanted.lock().unwrap_or_else(PoisonError::into_inner);
            let nothing = |wanted: &mut Wanted| {
                let free = doing.is_none() && wanted.film.is_some() && (wanted.at.is_some() || wanted.face.is_some());
                !(wanted.quit || wanted.frame || free)
            };
            let limit = if doing.is_some() { PATIENCE } else { IDLE };
            let (mut wanted, wait) =
                shared.changed.wait_timeout_while(wanted, limit, nothing).unwrap_or_else(PoisonError::into_inner);
            let mut taken = Wanted { film: wanted.film.clone(), quit: wanted.quit, ..Wanted::default() };
            taken.frame = std::mem::take(&mut wanted.frame);
            if doing.is_none() || doing.as_ref().is_some_and(|(_, since)| since.elapsed() > PATIENCE) {
                doing = None;
                // Somebody is waiting for the first.
                taken.at = wanted.at.take();
                if taken.at.is_none() {
                    taken.face = wanted.face.take();
                }
            }
            (taken, wait.timed_out())
        };
        if wanted.quit {
            return;
        }
        if idle {
            artist = None;
            doing = None;
            continue;
        }
        if wanted.frame
            && let Some(artist) = &mut artist
            && artist.draw()
            && let Some((file, _)) = doing.take()
        {
            give(&Picture { file, pixels: &artist.pixels, size: artist.size });
            // There may be something else since.
            shared.changed.notify_all();
            continue;
        }
        let Some(film) = wanted.film.filter(|_| wanted.at.is_some() || wanted.face.is_some()) else { continue };
        if artist.as_ref().is_none_or(|artist| artist.film != film) {
            // One of each film: there is nothing to clean from the previous one.
            drop(artist.take());
            artist = Artist::new(shared, film).inspect_err(|error| eprintln!("mediaplayer: thumbnails: {error}")).ok();
        }
        if let Some(artist) = &mut artist {
            artist.go(wanted.at);
            doing = Some((wanted.face.take(), Instant::now()));
        }
    }
}

struct Artist {
    film: String,
    mpv: Mpv,
    context: *mut sys::mpv_render_context,
    /// For the callback of mpv, which outlives nothing of this.
    _shared: Arc<Shared>,
    pixels: Vec<u8>,
    size: (c_int, c_int),
}

impl Artist {
    fn new(shared: &Arc<Shared>, film: String) -> Result<Self, String> {
        let mpv = Mpv::new().ok_or("mpv does not start")?;
        for (name, value) in [
            ("config", "no"),
            ("vo", "libmpv"),
            ("terminal", "no"),
            ("idle", "yes"),
            ("pause", "yes"),
            ("keep-open", "always"),
            ("aid", "no"),
            ("sid", "no"),
            ("sub-auto", "no"),
            ("audio-file-auto", "no"),
            ("cover-art-auto", "no"),
            ("osd-level", "0"),
            ("hr-seek", "no"),
            ("cache", "no"),
            ("demuxer-readahead-secs", "0"),
            ("demuxer-max-bytes", "4MiB"),
            ("hwdec", "no"),
            // The film goes first. At this size nobody sees what is missing.
            ("vd-lavc-threads", "4"),
            ("vd-lavc-skiploopfilter", "all"),
            ("vd-lavc-fast", "yes"),
            ("sws-scaler", "bilinear"),
        ]
        .into_iter()
        .chain(NO_SCRIPTS)
        {
            // An option that this mpv does not have is not needed for it to work.
            if let Err(error) = mpv.set(name, value) {
                eprintln!("mediaplayer: thumbnails: {name}: {error}");
            }
        }
        mpv.initialize().map_err(|error| error.to_string())?;
        let mut artist =
            Self { film, mpv, context: null_mut(), _shared: shared.clone(), pixels: Vec::new(), size: (0, 0) };
        let mut parameters = [
            sys::mpv_render_param {
                type_: sys::MPV_RENDER_PARAM_API_TYPE,
                data: sys::MPV_RENDER_API_TYPE_SW.as_ptr().cast_mut().cast(),
            },
            sys::mpv_render_param { type_: sys::MPV_RENDER_PARAM_INVALID, data: null_mut() },
        ];
        // SAFETY: the parameters are those of render.h, and what the callback gets lives in `_shared`.
        unsafe {
            check(sys::mpv_render_context_create(&mut artist.context, artist.mpv.raw(), parameters.as_mut_ptr()))
                .map_err(|error| error.to_string())?;
            sys::mpv_render_context_set_update_callback(
                artist.context,
                Some(frame_ready),
                Arc::as_ptr(&artist._shared).cast_mut().cast(),
            );
        }
        Ok(artist)
    }

    /// `None`: where the film has its face.
    fn go(&mut self, at: Option<f64>) {
        let place = match at {
            Some(at) => format!("{at:.3}"),
            None => format!("{}%", FACE * 100.0),
        };
        let done = if self.mpv.get("path").is_none() {
            // Opening it there saves decoding its beginning.
            let start = format!("start={place}");
            self.mpv.ask(0, &["loadfile", &self.film, "replace", "-1", &start])
        } else {
            let how = if at.is_some() { "absolute+keyframes" } else { "absolute-percent+keyframes" };
            self.mpv.ask(0, &["seek", place.trim_end_matches('%'), how])
        };
        if let Err(error) = done {
            eprintln!("mediaplayer: thumbnails: {error}");
        }
        // Nobody reads them, and there is not room for so many.
        while !matches!(self.mpv.wait(0.0), crate::mpv::Event::None) {}
    }

    /// If there was something to draw.
    fn draw(&mut self) -> bool {
        // SAFETY: from this thread only.
        let flags = unsafe { sys::mpv_render_context_update(self.context) };
        if flags & u64::from(sys::MPV_RENDER_UPDATE_FRAME) == 0 {
            return false;
        }
        let number = |name: &str| self.mpv.number(name).unwrap_or_default();
        let (width, height) = (number("video-out-params/dw"), number("video-out-params/dh"));
        if width < 1.0 || height < 1.0 {
            return false;
        }
        let scale = (LARGEST.0 / width).min(LARGEST.1 / height).min(1.0);
        let round = |length: f64| ((length * scale).round() as c_int).max(1);
        self.size = (round(width), round(height));
        let stride = self.size.0 as usize * 4;
        self.pixels.clear();
        self.pixels.resize(stride * self.size.1 as usize, 0);

        let mut size = [self.size.0, self.size.1];
        let mut stride = stride;
        let mut parameters = [
            (sys::MPV_RENDER_PARAM_SW_SIZE, size.as_mut_ptr().cast::<c_void>()),
            (sys::MPV_RENDER_PARAM_SW_FORMAT, c"rgb0".as_ptr().cast_mut().cast()),
            (sys::MPV_RENDER_PARAM_SW_STRIDE, (&raw mut stride).cast()),
            (sys::MPV_RENDER_PARAM_SW_POINTER, self.pixels.as_mut_ptr().cast()),
            (sys::MPV_RENDER_PARAM_INVALID, null_mut()),
        ]
        .map(|(type_, data)| sys::mpv_render_param { type_, data });
        // SAFETY: of the types that render.h asks for, and with room for all the lines.
        if unsafe { sys::mpv_render_context_render(self.context, parameters.as_mut_ptr()) } < 0 {
            return false;
        }
        let transfer = self.mpv.get("video-out-params/gamma").unwrap_or_default();
        if transfer == "pq" {
            darken(&mut self.pixels);
        }
        self.pixels.as_chunks_mut::<4>().0.iter_mut().for_each(|pixel| pixel[3] = 255);
        true
    }
}

impl Drop for Artist {
    fn drop(&mut self) {
        if !self.context.is_null() {
            // SAFETY: created in `new`, and before the mpv that it is of.
            unsafe { sys::mpv_render_context_free(self.context) };
        }
    }
}

unsafe extern "C" fn frame_ready(shared: *mut c_void) {
    // SAFETY: what `new` gave, alive for as long as the context.
    unsafe { &*shared.cast::<Shared>() }.change(|wanted| wanted.frame = true);
}

/// From PQ and BT.2020, that mpv leaves as they are when it draws in memory, to what a usual screen shows. It is
/// far from what libplacebo does with the film, but it is enough to know which scene it is.
fn darken(pixels: &mut [u8]) {
    let light: Vec<f32> = (0..=255).map(|value| (nits(f64::from(value) / 255.0) / SDR_WHITE) as f32).collect();
    let gamma: Vec<u8> = (0..=1023).map(|value| ((f64::from(value) / 1023.0).powf(1.0 / 2.2) * 255.0) as u8).collect();
    for pixel in pixels.as_chunks_mut::<4>().0 {
        let [r, g, b] = [0, 1, 2].map(|channel| light[usize::from(pixel[channel])]);
        // BT.2087, the other way round.
        let out = [
            1.6605 * r - 0.5876 * g - 0.0728 * b,
            -0.1246 * r + 1.1329 * g - 0.0083 * b,
            -0.0182 * r - 0.1006 * g + 1.1187 * b,
        ];
        // Reinhard on the brightest, for the colour not to change: 1000 nits are white.
        let peak = out.into_iter().fold(0.0_f32, f32::max);
        let white = (1000.0 / SDR_WHITE) as f32;
        let scale = if peak > 0.0 { (1.0 + peak / (white * white)) / (1.0 + peak) } else { 0.0 };
        for (to, from) in pixel.iter_mut().zip(out) {
            *to = gamma[((from * scale).clamp(0.0, 1.0) * 1023.0) as usize];
        }
    }
}

/// For C++: with a name that ends in zero, or empty.
pub type Give = unsafe extern "C" fn(*mut c_void, *const c_char, *const u8, c_int, c_int);

#[cfg(test)]
mod tests {
    use super::*;

    fn darkened(value: u8) -> [u8; 3] {
        let mut pixel = [value, value, value, 0];
        darken(&mut pixel);
        [pixel[0], pixel[1], pixel[2]]
    }

    #[test]
    fn greys_stay_grey_and_in_order() {
        let mut before = 0;
        for value in [0, 40, 80, 130, 150, 192] {
            let [r, g, b] = darkened(value);
            assert!(r.abs_diff(g) <= 2 && g.abs_diff(b) <= 2, "{value}: {r} {g} {b}");
            assert!(g >= before);
            before = g;
        }
        assert_eq!(darkened(0), [0, 0, 0]);
        // 1000 nits.
        assert!(darkened(192)[1] > 245);
    }
}

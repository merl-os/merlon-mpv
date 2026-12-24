// SPDX-License-Identifier: GPL-3.0-or-later
//! mpv and its video, and the thread that keeps the two in agreement about the colour.

use crate::{
    mpv::{Event, Mpv},
    output::{DisplayColor, FilmColor, OutputColor, SDR_WHITE, sdr_curve},
    video::{Geometry, Notice, Size, VideoSurface},
};
use serde_json::{Value, json};
use std::{
    error::Error,
    ffi::c_void,
    fs,
    io::{self, Write},
    path::{Path, PathBuf},
    sync::{Arc, mpsc},
    thread::JoinHandle,
    time::{Duration, Instant},
};

/// Before measuring, for mpv to find the pace of the screen.
const WARM_UP: Duration = Duration::from_secs(4);
/// An option for the tests, that is not of mpv: takes the display for one of HDR with this peak, in cd/m².
const PRETEND_PEAK: &str = "pretend-peak";
/// `keep`, the usual one, or `convert`: what is done with the curve of an SDR film. Not of mpv either.
const SDR_GAMMA: &str = "sdr-gamma";
const COUNTERS: [&str; 4] =
    ["frame-drop-count", "decoder-frame-drop-count", "mistimed-frame-count", "vo-delayed-frame-count"];
const SHOWN: [&str; 5] = ["pause", "time-pos", "duration", "media-title", "hwdec-current"];

enum Message {
    Video(Notice),
    Load(String),
    Capture(PathBuf),
    Measure(Duration, PathBuf),
    Quit,
}

pub struct Player {
    mpv: Arc<Mpv>,
    video: Arc<VideoSurface>,
    messages: mpsc::Sender<Message>,
    thread: Option<JoinHandle<()>>,
}

impl Player {
    /// `tell` gets what changes, as a JSON object, from a thread of the player.
    ///
    /// # Safety
    /// `display` and `parent` must be a live `wl_display` and `wl_surface`, and outlive the player.
    pub unsafe fn new(
        display: *mut c_void,
        parent: *mut c_void,
        options: &[(String, String)],
        tell: impl Fn(&Value) + Send + 'static,
    ) -> Result<Self, Box<dyn Error>> {
        let mpv = Arc::new(Mpv::new().ok_or("mpv does not start")?);
        let (ours, options): (Vec<_>, Vec<_>) =
            options.iter().partition(|(name, _)| [PRETEND_PEAK, SDR_GAMMA].contains(&name.as_str()));
        let ours = |wanted| ours.iter().rfind(|(name, _)| name == wanted).map(|(_, value)| value.as_str());
        let convert_gamma = match ours(SDR_GAMMA) {
            None | Some("keep") => false,
            Some("convert") => true,
            Some(other) => return Err(format!("{SDR_GAMMA}={other}: keep or convert").into()),
        };
        let own = [
            ("vo", "libmpv"),
            ("config", "no"),
            ("idle", "yes"),
            ("terminal", "yes"),
            ("msg-level", "all=warn"),
            ("osc", "no"),
            ("input-default-bindings", "no"),
            ("profile", "high-quality"),
            ("hwdec", "auto-safe"),
            ("video-sync", "display-resample"),
            // From HDR to SDR.
            ("tone-mapping", "spline"),
            ("hdr-compute-peak", "yes"),
            ("keep-open", "yes"),
        ];
        let theirs = options.iter().map(|(name, value)| (name.as_str(), value.as_str()));
        for (name, value) in own.into_iter().chain(theirs) {
            mpv.set(name, value).map_err(|error| format!("{name}={value}: {error}"))?;
        }
        mpv.initialize().map_err(|error| error.to_string())?;
        let usual = OutputColor::Sdr { curve: "" }.mpv_options().map(|(name, _)| mpv.get(name).unwrap_or_default());
        for property in SHOWN {
            mpv.observe(property).map_err(|error| error.to_string())?;
        }

        let (messages, received) = mpsc::channel();
        let notify = {
            let (mpv, messages) = (mpv.clone(), messages.clone());
            move |notice| {
                let _ = messages.send(Message::Video(notice));
                mpv.wake();
            }
        };
        // SAFETY: promised by the caller.
        let video = Arc::new(unsafe { VideoSurface::new(display, parent, mpv.clone(), notify)? });
        let director = Director {
            mpv: mpv.clone(),
            video: video.clone(),
            tell: Box::new(tell),
            display: DisplayColor::default(),
            pretended_peak: ours(PRETEND_PEAK).and_then(|peak| peak.parse().ok()),
            convert_gamma,
            film: None,
            output: None,
            usual,
            held: false,
            capture: None,
            measure: None,
        };
        let thread = std::thread::Builder::new().name("player".into()).spawn(move || director.run(&received))?;
        Ok(Self { mpv, video, messages, thread: Some(thread) })
    }

    fn send(&self, message: Message) {
        let _ = self.messages.send(message);
        self.mpv.wake();
    }

    pub fn load(&self, path: &str) {
        self.send(Message::Load(path.into()));
    }

    pub fn command(&self, arguments: &[&str]) {
        if let Err(error) = self.mpv.command(arguments) {
            eprintln!("mediaplayer: {arguments:?}: {error}");
        }
    }

    pub fn resize(&self, geometry: Geometry) {
        self.video.resize(geometry);
    }

    /// # Safety
    /// As in `VideoSurface::place_below`.
    pub unsafe fn place_below(&self, sibling: *mut c_void) {
        unsafe { self.video.place_below(sibling) }
    }

    /// Writes the next frame as the compositor gets it, as a PPM of 10 bits.
    pub fn capture(&self, path: PathBuf) {
        self.send(Message::Capture(path));
    }

    /// Writes how the playback of the next `time` has gone.
    pub fn measure(&self, time: Duration, path: PathBuf) {
        self.send(Message::Measure(time, path));
    }
}

impl Drop for Player {
    fn drop(&mut self) {
        self.send(Message::Quit);
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
        // The video, now without other owners, goes before mpv: it is what draws for it.
    }
}

struct Measure {
    start: Instant,
    end: Instant,
    path: PathBuf,
    /// Of the counters and of the processor, once it has started.
    before: Option<([f64; 4], f64)>,
}

struct Director {
    mpv: Arc<Mpv>,
    video: Arc<VideoSurface>,
    tell: Box<dyn Fn(&Value) + Send>,
    display: DisplayColor,
    pretended_peak: Option<f64>,
    convert_gamma: bool,
    film: Option<FilmColor>,
    output: Option<OutputColor>,
    /// What the options that depend on the output were before touching them, in the same order.
    usual: [String; 7],
    held: bool,
    capture: Option<PathBuf>,
    measure: Option<Measure>,
}

impl Director {
    fn run(mut self, messages: &mpsc::Receiver<Message>) {
        loop {
            let event = self.mpv.wait(if self.measure.is_some() { 0.1 } else { -1.0 });
            match event {
                Event::Shutdown => return,
                Event::StartFile => {
                    // Until it is known what this film is.
                    self.film = None;
                    self.held = true;
                    self.video.hold();
                }
                Event::VideoReconfig => self.look_at_the_film(),
                Event::PlaybackRestart => {
                    self.look_at_the_film();
                    if self.held {
                        self.held = false;
                        self.video.release(None);
                    }
                }
                Event::EndFile { error: Some(error) } => (self.tell)(&json!({ "error": error })),
                Event::Property { name, value } => (self.tell)(&json!({ name: value })),
                Event::EndFile { .. } | Event::None => {}
            }
            for message in messages.try_iter() {
                match message {
                    Message::Quit => return,
                    Message::Load(path) => {
                        if let Err(error) = self.mpv.command(&["loadfile", &path]) {
                            (self.tell)(&json!({ "error": error.to_string() }));
                        }
                    }
                    Message::Capture(path) => {
                        self.capture = Some(path);
                        self.video.capture();
                    }
                    Message::Measure(time, path) => {
                        let start = Instant::now() + WARM_UP;
                        self.measure = Some(Measure { start, end: start + time, path, before: None });
                    }
                    Message::Video(notice) => self.notice(notice),
                }
            }
            self.keep_measuring();
        }
    }

    fn notice(&mut self, notice: Notice) {
        match notice {
            Notice::Display(mut display) => {
                if let Some(peak) = self.pretended_peak {
                    display.reference = SDR_WHITE;
                    display.target_maximum = peak;
                }
                self.display = display;
                (self.tell)(&json!({ "display": describe(&display) }));
                self.agree_on_color();
            }
            Notice::RefreshRate(rate) => {
                // mpv cannot know it by itself, and without it there is no display-resample.
                if let Err(error) = self.mpv.set("display-fps-override", &format!("{rate:.6}")) {
                    eprintln!("mediaplayer: display-fps-override: {error}");
                }
                (self.tell)(&json!({ "refreshRate": rate }));
            }
            Notice::ColorRefused => (self.tell)(&json!({ "colorRefused": true })),
            Notice::Failed(error) => (self.tell)(&json!({ "error": error })),
            Notice::Captured(pixels, size) => {
                if let Some(path) = self.capture.take() {
                    let result = write_ppm(&path, &pixels, size).err().map(|error| error.to_string());
                    (self.tell)(&json!({ "captured": path, "error": result }));
                }
            }
        }
    }

    fn look_at_the_film(&mut self) {
        let Some(transfer) = self.mpv.get("video-params/gamma") else { return };
        let number = |name: &str| self.mpv.number(&format!("video-params/{name}"));
        let point = |name: &str| Some([number(&format!("prim-{name}-x"))?, number(&format!("prim-{name}-y"))?]);
        let gamut = || Some([point("red")?, point("green")?, point("blue")?, point("white")?]);
        self.film = Some(FilmColor {
            hdr: matches!(transfer.as_str(), "pq" | "hlg"),
            curve: if self.convert_gamma { None } else { sdr_curve(&transfer) },
            minimum: number("min-luma").unwrap_or_default(),
            maximum: number("max-luma").unwrap_or_default(),
            gamut: gamut(),
            max_cll: number("max-cll").unwrap_or_default(),
            max_fall: number("max-fall").unwrap_or_default(),
        });
        self.agree_on_color();
    }

    /// mpv and the compositor are told the same, and no frame is shown in between.
    fn agree_on_color(&mut self) {
        let Some(film) = &self.film else { return };
        let output = OutputColor::choose(&self.display, film);
        if self.output == Some(output) {
            if std::mem::take(&mut self.held) {
                self.video.release(None);
            }
            return;
        }
        self.video.hold();
        for ((name, value), usual) in output.mpv_options().into_iter().zip(&self.usual) {
            let value = value.as_ref().unwrap_or(usual);
            if let Err(error) = self.mpv.set(name, value) {
                eprintln!("mediaplayer: {name}={value}: {error}");
            }
        }
        self.held = false;
        self.output = Some(output);
        self.video.release(Some(output));
        (self.tell)(&json!({ "output": output.summary() }));
    }

    fn keep_measuring(&mut self) {
        let now = Instant::now();
        let Some(measure) = &mut self.measure else { return };
        if measure.before.is_none() && now >= measure.start {
            measure.start = now;
            measure.before = Some((counters(&self.mpv), processor_time()));
            self.video.reset_clock();
        }
        if now < measure.end {
            return;
        }
        let Some(Measure { start, path, before: Some((before, processor)), .. }) = self.measure.take() else { return };
        let seconds = (now - start).as_secs_f64();
        let get = |name| self.mpv.get(name);
        let mut counted = serde_json::Map::new();
        for ((name, after), before) in COUNTERS.iter().zip(counters(&self.mpv)).zip(before) {
            counted.insert((*name).into(), json!(after - before));
        }
        let report = json!({
            "seconds": seconds,
            "film": {
                "size": [get("video-params/w"), get("video-params/h")],
                "transfer": get("video-params/gamma"),
                "primaries": get("video-params/primaries"),
                "framesPerSecond": self.mpv.number("container-fps"),
            },
            "decoder": get("hwdec-current"),
            "display": describe(&self.display),
            "output": self.output.map(|output| output.mpv_options().map(|(name, _)| self.mpv.get(name))),
            "presentation": self.video.clock().report(self.mpv.number("container-fps").unwrap_or_default()),
            "mpv": counted,
            "vsyncJitter": self.mpv.number("vsync-jitter"),
            "processor": (processor_time() - processor) / seconds,
        });
        let result = fs::write(&path, format!("{report:#}\n")).err().map(|error| error.to_string());
        (self.tell)(&json!({ "measured": path, "error": result }));
    }
}

fn describe(display: &DisplayColor) -> Value {
    json!({
        "hdr": display.is_hdr(),
        "white": display.reference,
        "peak": display.target_maximum,
        "headroom": display.headroom(),
        "gamut": display.gamut,
    })
}

fn counters(mpv: &Mpv) -> [f64; 4] {
    COUNTERS.map(|name| mpv.number(name).unwrap_or_default())
}

/// Seconds that this program has used, in all its threads.
fn processor_time() -> f64 {
    let mut usage = std::mem::MaybeUninit::<libc::rusage>::zeroed();
    // SAFETY: it only writes the structure, for which all zeros is a valid value.
    let usage = unsafe {
        libc::getrusage(libc::RUSAGE_SELF, usage.as_mut_ptr());
        usage.assume_init()
    };
    let seconds = |time: libc::timeval| time.tv_sec as f64 + time.tv_usec as f64 / 1e6;
    seconds(usage.ru_utime) + seconds(usage.ru_stime)
}

fn write_ppm(path: &Path, pixels: &[u16], (width, height): Size) -> io::Result<()> {
    let mut file = io::BufWriter::new(fs::File::create(path)?);
    write!(file, "P6\n{width} {height}\n1023\n")?;
    for value in pixels {
        file.write_all(&value.to_be_bytes())?;
    }
    file.flush()
}

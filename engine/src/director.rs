// SPDX-License-Identifier: GPL-3.0-or-later
//! The thread that listens to mpv, to the video and to the interface, and keeps all of them in agreement.
//! What the interface asks for is in `control.rs`.

use crate::{
    actions::{ACTIONS, Keys},
    awake::Awake,
    history::History,
    mpv::{Event, Mpv},
    output::{DisplayColor, FilmColor, OutputColor, SDR_WHITE, sdr_curve},
    player::Message,
    playlist::Playlist,
    settings::{Settings, Store, folder},
    video::{Notice, Size, VideoSurface},
};
use serde_json::{Map, Value, json};
use std::{
    error::Error,
    fs,
    io::{self, Write},
    path::{Path, PathBuf},
    sync::{Arc, mpsc},
    time::{Duration, Instant},
};

/// Before measuring, for mpv to find the pace of the screen.
const WARM_UP: Duration = Duration::from_secs(4);
/// How often it is written where the film goes, in case the light goes out.
const REMEMBER_EVERY: Duration = Duration::from_secs(30);
/// Seconds between one position and the next that the interface is told of.
const TELL_EVERY: f64 = 0.1;
/// An option for the tests, that is not of mpv: takes the display for one of HDR with this peak, in cd/m².
const PRETEND_PEAK: &str = "pretend-peak";
/// Not of mpv either: the one of the settings.
const SDR_GAMMA: &str = "sdr-gamma";
const COUNTERS: [&str; 4] =
    ["frame-drop-count", "decoder-frame-drop-count", "mistimed-frame-count", "vo-delayed-frame-count"];

/// What the interface knows of mpv, under the same name but `likeThis`.
const SHOWN: &[&str] = &[
    "ab-loop-a",
    "ab-loop-b",
    "audio-device",
    "audio-device-list",
    "brightness",
    "chapter",
    "chapter-list",
    "container-fps",
    "contrast",
    "deinterlace",
    "duration",
    "eof-reached",
    "gamma",
    "hue",
    "hwdec-current",
    "idle-active",
    "loop-file",
    "media-title",
    "mute",
    "panscan",
    "pause",
    "paused-for-cache",
    "saturation",
    "seekable",
    "seeking",
    "speed",
    "sub-delay",
    "sub-scale",
    "sub-visibility",
    "time-pos",
    "track-list",
    "video-aspect-override",
    "video-params",
    "volume",
];

/// What every film starts with. The rest, like the volume, goes on.
const OF_EACH_FILM: &str = "ab-loop-a,ab-loop-b,aid,deinterlace,loop-file,panscan,secondary-sid,sid,speed,sub-delay,\
     sub-visibility,video-aspect-override";

/// What `Director::set_up` leaves ready.
pub struct Started {
    pretended_peak: Option<f64>,
    convert_gamma: Option<bool>,
    usual: [String; 7],
    settings: Store,
    history: History,
    given: Vec<String>,
}

/// The film that is open.
#[derive(Default)]
pub struct Film {
    pub path: String,
    /// The last that was known, because when it ends it is too late to ask.
    pub position: f64,
    pub duration: f64,
    /// Chosen by somebody.
    pub audio: Option<String>,
    pub subtitle: Option<String>,
    /// To add once it is open.
    pub pending_subtitle: Option<String>,
}

pub struct Track {
    pub kind: String,
    pub id: i64,
    pub selected: bool,
}

struct Measure {
    start: Instant,
    end: Instant,
    path: PathBuf,
    /// Of the counters and of the processor, once it has started.
    before: Option<([f64; 4], f64)>,
}

pub struct Director {
    pub mpv: Arc<Mpv>,
    pub video: Arc<VideoSurface>,
    tell: Box<dyn Fn(&Value) + Send>,

    display: DisplayColor,
    pretended_peak: Option<f64>,
    /// If it was said when starting, over the settings.
    convert_gamma: Option<bool>,
    color: Option<FilmColor>,
    output: Option<OutputColor>,
    /// What the options that depend on the output are when it does not need them otherwise, in the same order.
    usual: [String; 7],
    held: bool,

    pub settings: Store,
    pub history: History,
    pub keys: Keys,
    /// Options of mpv that were given when starting: the settings do not touch them.
    given: Vec<String>,
    pub playlist: Playlist,
    pub film: Option<Film>,
    /// Asked for, and not started yet.
    pub loading: Option<Film>,
    pub tracks: Vec<Track>,
    pub paused: bool,
    pub ended: bool,
    told_position: f64,
    remembered: Instant,
    pub audio_delay: f64,
    /// Where the subtitles are wanted, from 0 at the top to 100, and how much of the bottom is covered.
    pub subtitle_height: f64,
    pub covered: f64,
    /// How much later than mpv believes the picture is seen, in seconds.
    lag: f64,

    awake: Option<Awake>,
    pub capture: Option<PathBuf>,
    measure: Option<Measure>,
}

impl Director {
    /// All that goes before `VideoSurface`, which needs mpv running.
    pub fn set_up(mpv: &Mpv, options: &[(String, String)]) -> Result<Started, Box<dyn Error>> {
        let (ours, options): (Vec<_>, Vec<_>) =
            options.iter().partition(|(name, _)| [PRETEND_PEAK, SDR_GAMMA].contains(&name.as_str()));
        let ours = |wanted| ours.iter().rfind(|(name, _)| name == wanted).map(|(_, value)| value.as_str());
        let convert_gamma = match ours(SDR_GAMMA) {
            None => None,
            Some("keep") => Some(false),
            Some("convert") => Some(true),
            Some(other) => return Err(format!("{SDR_GAMMA}={other}: keep or convert").into()),
        };
        let settings = Store::load(folder("XDG_CONFIG_HOME", ".config").join("settings.toml"));
        let history = History::load(folder("XDG_STATE_HOME", ".local/state").join("history.json"));
        let volume = history.volume().to_string();
        let own = [
            ("vo", "libmpv"),
            ("config", "no"),
            ("idle", "yes"),
            ("terminal", "yes"),
            ("msg-level", "all=warn"),
            ("osc", "no"),
            ("osd-level", "0"),
            ("input-default-bindings", "no"),
            // The scripts that mpv has inside: here there is already an interface.
            ("load-stats-overlay", "no"),
            ("load-console", "no"),
            ("load-auto-profiles", "no"),
            ("load-select", "no"),
            ("load-positioning", "no"),
            ("load-commands", "no"),
            ("load-context-menu", "no"),
            ("ytdl", "no"),
            ("profile", "high-quality"),
            ("hwdec", "auto-safe"),
            ("video-sync", "display-resample"),
            ("keep-open", "yes"),
            // More than the film has would be cut.
            ("volume-max", "100"),
            ("volume", &volume),
            ("sub-auto", "fuzzy"),
            ("sub-file-paths", "subs:Subs:subtitles:Subtitles:subtítulos:Subtítulos"),
            // Whoever understands the film only wants the signs and the songs.
            ("subs-with-matching-audio", "forced"),
            ("screenshot-format", "png"),
            ("reset-on-next-file", OF_EACH_FILM),
        ];
        let chosen = settings.settings.mpv_options();
        let set = |name: &str, value: &str| mpv.set(name, value).map_err(|error| format!("{name}={value}: {error}"));
        for (name, value) in own {
            set(name, value)?;
        }
        for (name, value) in &chosen {
            // A mistake in the file must not leave anybody without a player.
            if let Err(error) = set(name, value) {
                eprintln!("mediaplayer: {error}");
            }
        }
        for (name, value) in &options {
            set(name, value)?;
        }
        mpv.initialize().map_err(|error| error.to_string())?;
        for property in SHOWN {
            mpv.observe(property).map_err(|error| format!("{property}: {error}"))?;
        }
        Ok(Started {
            pretended_peak: ours(PRETEND_PEAK).and_then(|peak| peak.parse().ok()),
            convert_gamma,
            usual: OutputColor::Sdr { curve: "" }.mpv_options().map(|(name, _)| mpv.get(name).unwrap_or_default()),
            settings,
            history,
            given: options.iter().map(|(name, _)| name.clone()).collect(),
        })
    }

    pub fn new(mpv: Arc<Mpv>, video: Arc<VideoSurface>, started: Started, tell: Box<dyn Fn(&Value) + Send>) -> Self {
        let awake = Awake::new(video.connection(), video.window())
            .inspect_err(|error| eprintln!("mediaplayer: the screen may go off: {error}"))
            .ok();
        Self {
            mpv,
            video,
            tell,
            display: DisplayColor::default(),
            pretended_peak: started.pretended_peak,
            convert_gamma: started.convert_gamma,
            color: None,
            output: None,
            usual: started.usual,
            held: false,
            keys: Keys::new(&started.settings.settings.keys),
            settings: started.settings,
            history: started.history,
            given: started.given,
            playlist: Playlist::default(),
            film: None,
            loading: None,
            tracks: Vec::new(),
            paused: false,
            ended: false,
            told_position: 0.0,
            remembered: Instant::now(),
            audio_delay: 0.0,
            subtitle_height: 100.0,
            covered: 0.0,
            lag: 0.0,
            awake,
            capture: None,
            measure: None,
        }
    }

    pub fn tell(&self, message: &Value) {
        (self.tell)(message);
    }

    /// Something that has just happened, and not how things are.
    pub fn event(&self, name: &str, mut more: Value) {
        more["event"] = name.into();
        (self.tell)(&more);
    }

    pub fn run(mut self, messages: &mpsc::Receiver<Message>) {
        self.tell_settings();
        self.tell(&json!({ "recent": self.history.recent() }));
        let actions = ACTIONS.iter().map(
            |action| json!({ "id": action.id, "group": action.group, "always": action.always, "window": action.of_window }),
        );
        self.tell(&json!({ "actions": actions.collect::<Value>() }));
        loop {
            let event = self.mpv.wait(if self.measure.is_some() { 0.1 } else { -1.0 });
            self.listen(event);
            for message in messages.try_iter() {
                match message {
                    Message::Quit => {
                        self.remember();
                        self.history.save();
                        return;
                    }
                    Message::Ask(request) => self.answer(request),
                    Message::Video(notice) => self.notice(notice),
                }
            }
            self.keep_measuring();
            self.stay_awake();
        }
    }

    fn stay_awake(&mut self) {
        // The cover of a song is not worth a screen.
        let picture = self.tracks.iter().any(|track| track.kind == "video" && track.selected);
        let going = self.film.is_some() && !self.paused && !self.ended && picture;
        if let Some(awake) = &mut self.awake {
            awake.keep(going);
        }
    }

    fn listen(&mut self, event: Event) {
        match event {
            Event::StartFile => {
                self.film = self.loading.take();
                self.ended = false;
                self.set_audio_delay(0.0);
                // Until it is known what this film is.
                self.color = None;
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
                if let Some(path) = self.film.as_mut().and_then(|film| film.pending_subtitle.take()) {
                    self.add_subtitle(&path);
                }
            }
            Event::EndFile { error } => {
                self.remember();
                self.film = None;
                if let Some(error) = error {
                    self.event("error", json!({ "kind": "film", "text": error, "path": self.playlist.current() }));
                }
            }
            Event::Property { name, value } => self.property(&name, value),
            Event::Reply { id, result } => self.reply(id, result),
            Event::Shutdown | Event::None => {}
        }
    }

    fn property(&mut self, name: &str, value: Value) {
        match name {
            "time-pos" => {
                let Some(position) = value.as_f64() else { return };
                if let Some(film) = &mut self.film {
                    film.position = position;
                }
                // It comes with each frame, and nobody reads that fast.
                if self.paused || !(0.0..TELL_EVERY).contains(&(position - self.told_position)) {
                    self.told_position = position;
                    self.tell(&json!({ "timePos": position }));
                }
                if self.remembered.elapsed() > REMEMBER_EVERY {
                    self.remember();
                    self.history.save();
                }
                return;
            }
            "duration" => {
                if let (Some(film), Some(duration)) = (&mut self.film, value.as_f64()) {
                    film.duration = duration;
                }
            }
            "pause" => {
                self.paused = value == true;
                if self.paused
                    && let Some(film) = &self.film
                {
                    self.tell(&json!({ "timePos": film.position }));
                    self.remember();
                    self.history.save();
                }
            }
            "volume" => {
                if let Some(volume) = value.as_f64() {
                    self.history.set_volume(volume);
                }
            }
            "eof-reached" if value == true => {
                self.ended = true;
                self.tell(&json!({ "eofReached": true }));
                self.after_the_end();
                return;
            }
            "eof-reached" => self.ended = false,
            "idle-active" => {
                if value == true && self.loading.is_none() {
                    self.tell(&json!({ "loaded": false, "recent": self.history.recent() }));
                }
                return;
            }
            "track-list" => {
                self.tracks = value.as_array().into_iter().flatten().filter_map(track).collect();
            }
            _ => {}
        }
        self.tell(&Value::Object(Map::from_iter([(camel(name), value)])));
    }

    fn notice(&mut self, notice: Notice) {
        match notice {
            Notice::Display(mut display) => {
                if let Some(peak) = self.pretended_peak {
                    display.reference = SDR_WHITE;
                    display.target_maximum = peak;
                }
                self.display = display;
                self.tell(&json!({ "display": describe(&display) }));
                self.agree_on_color();
            }
            Notice::RefreshRate(rate, late) => {
                // mpv cannot know it by itself, and without it there is no display-resample.
                if let Err(error) = self.mpv.set("display-fps-override", &format!("{rate:.6}")) {
                    eprintln!("mediaplayer: display-fps-override: {error}");
                }
                self.lag = late as f64 / rate;
                self.set_audio_delay(self.audio_delay);
                self.tell(&json!({ "refreshRate": rate }));
            }
            Notice::ColorRefused => self.tell(&json!({ "colorRefused": true })),
            Notice::Failed(error) => self.event("error", json!({ "kind": "video", "text": error })),
            Notice::Captured(pixels, size) => {
                if let Some(path) = self.capture.take() {
                    let result = write_ppm(&path, &pixels, size).err().map(|error| error.to_string());
                    self.event("captured", json!({ "error": result }));
                }
            }
        }
    }

    /// As the ear needs it: mpv does not know that there is a frame waiting.
    pub fn set_audio_delay(&mut self, delay: f64) {
        self.audio_delay = delay;
        if let Err(error) = self.mpv.set("audio-delay", &format!("{:.6}", delay + self.lag)) {
            eprintln!("mediaplayer: audio-delay: {error}");
        }
        self.tell(&json!({ "audioDelay": delay }));
    }

    /// Where they are wanted, or over the controls if they are there.
    pub fn place_subtitles(&mut self, height: f64) {
        self.subtitle_height = height;
        let height = height.min(100.0 - 100.0 * self.covered);
        if let Err(error) = self.mpv.set("sub-pos", &format!("{height:.1}")) {
            eprintln!("mediaplayer: sub-pos: {error}");
        }
        self.tell(&json!({ "subPos": self.subtitle_height }));
    }

    /// The settings that are of mpv, once it is running.
    pub fn apply_settings(&mut self, before: &Settings) {
        let mut color = before.sdr_gamma != self.settings.settings.sdr_gamma;
        let before = before.mpv_options();
        for (name, value) in self.settings.settings.mpv_options() {
            if self.given.contains(&name) || before.iter().any(|(other, old)| *other == name && *old == value) {
                continue;
            }
            // Those of the output wait for their turn, because sometimes it needs them otherwise.
            let place = OutputColor::Sdr { curve: "" }.mpv_options().iter().position(|(other, _)| *other == name);
            match place {
                Some(place) => {
                    self.usual[place] = value;
                    color = true;
                }
                None => {
                    if let Err(error) = self.mpv.set(&name, &value) {
                        eprintln!("mediaplayer: {name}={value}: {error}");
                    }
                }
            }
        }
        if color {
            self.output = None;
            self.look_at_the_film();
        }
    }

    fn look_at_the_film(&mut self) {
        let Some(transfer) = self.mpv.get("video-params/gamma") else { return };
        let number = |name: &str| self.mpv.number(&format!("video-params/{name}"));
        let point = |name: &str| Some([number(&format!("prim-{name}-x"))?, number(&format!("prim-{name}-y"))?]);
        let gamut = || Some([point("red")?, point("green")?, point("blue")?, point("white")?]);
        let convert_gamma = self.convert_gamma.unwrap_or(self.settings.settings.sdr_gamma == "convert");
        self.color = Some(FilmColor {
            hdr: matches!(transfer.as_str(), "pq" | "hlg"),
            curve: if convert_gamma { None } else { sdr_curve(&transfer) },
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
        let Some(film) = &self.color else { return };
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
        self.tell(&json!({ "output": output.describe() }));
    }

    pub fn start_measuring(&mut self, seconds: f64, path: PathBuf) {
        let start = Instant::now() + WARM_UP;
        let end = start + Duration::from_secs_f64(seconds.max(0.1));
        self.measure = Some(Measure { start, end, path, before: None });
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
        let mut counted = Map::new();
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
        self.event("measured", json!({ "error": result }));
    }

    pub fn remember(&mut self) {
        self.remembered = Instant::now();
        let title = self.film.as_ref().map(|film| crate::playlist::title(&film.path));
        if self.settings.settings.remember
            && let (Some(film), Some(title)) = (&self.film, title)
            && film.duration > 0.0
        {
            self.history.put(crate::history::Seen {
                path: film.path.clone(),
                title,
                position: film.position,
                duration: film.duration,
                audio: film.audio.clone(),
                subtitle: film.subtitle.clone(),
            });
        }
    }

    pub fn tell_settings(&self) {
        let changed = &self.settings.settings.keys;
        let keys = ACTIONS.iter().map(|action| (action.id.to_owned(), json!(self.keys.of(action.id, changed))));
        let settings = json!(self.settings.settings);
        let settings = settings.as_object().into_iter().flatten().map(|(name, value)| (camel(name), value.clone()));
        self.tell(&json!({
            "settings": settings.collect::<Map<_, _>>(),
            "shortcuts": keys.collect::<Map<_, _>>(),
            "settingsFile": self.settings.path(),
            "mistake": self.settings.mistake,
        }));
    }
}

/// `time-pos` → `timePos`.
pub fn camel(name: &str) -> String {
    let mut parts = name.split('-');
    let first = parts.next().unwrap_or_default().to_owned();
    parts.fold(first, |mut name, part| {
        let mut letters = part.chars();
        name.extend(letters.next().map(|letter| letter.to_ascii_uppercase()));
        name + letters.as_str()
    })
}

/// The other way round.
pub fn kebab(name: &str) -> String {
    name.chars().fold(String::new(), |mut name, letter| {
        if letter.is_ascii_uppercase() {
            name.push('-');
        }
        name.push(letter.to_ascii_lowercase());
        name
    })
}

fn track(track: &Value) -> Option<Track> {
    Some(Track {
        kind: track["type"].as_str()?.to_owned(),
        id: track["id"].as_i64()?,
        selected: track["selected"] == true && track["main-selection"] != 1 && track["albumart"] != true,
    })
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

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names_go_and_come_back() {
        assert_eq!(camel("ab-loop-a"), "abLoopA");
        for name in SHOWN {
            assert_eq!(kebab(&camel(name)), *name);
        }
    }

    /// QML does not see what is not there from the beginning.
    #[test]
    fn the_window_knows_what_it_is_told() {
        let window = include_str!("../../src/film.cpp");
        for name in SHOWN.iter().filter(|name| **name != "idle-active") {
            assert!(window.contains(&format!("{{u\"{}\"_s,", camel(name))), "{name}");
        }
    }
}

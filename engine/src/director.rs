// SPDX-License-Identifier: GPL-3.0-or-later
//! The thread that listens to mpv, to the video and to the interface, and keeps all of them in agreement.
//! What the interface asks for is in `control.rs`.

use crate::{
    actions::{ACTIONS, Keys},
    awake::Awake,
    fidelity::{Facts, Sound, bits, nits},
    history::History,
    mpv::{Event, Mpv},
    output::{DisplayColor, FilmColor, OutputColor, SDR_WHITE, sdr_curve},
    player::Message,
    playlist::Playlist,
    request::Request,
    screens::Screens,
    settings::{Settings, Store, folder},
    thumbnails::Thumbnails,
    video::{Notice, Size, VideoSurface},
};
use serde_json::{Map, Value, json};
use std::{
    collections::VecDeque,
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
/// From its first frame, if it is not seen.
const START_WITHIN: Duration = Duration::from_millis(500);
const JUDGE_EVERY: Duration = Duration::from_secs(1);
/// What the lost and late frames of the verdict are from.
const SECONDS_JUDGED: usize = 20;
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

/// Since it all started.
#[derive(Clone, Copy, Default)]
struct Counted {
    frames: u64,
    late: u64,
    lost: u64,
    commits: u64,
    direct: u64,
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
    /// If it has to be paused once the first frame has been seen.
    pub starting: Option<bool>,
    /// Then it starts, even if the first frame has not been seen.
    start_by: Option<Instant>,
    pub ended: bool,
    told_position: f64,
    remembered: Instant,
    pub audio_delay: f64,
    /// Where the subtitles are wanted, from 0 at the top to 100, and how much of the bottom is covered.
    pub subtitle_height: f64,
    pub covered: f64,
    /// How much later than mpv believes the picture is seen, in seconds.
    lag: f64,

    screens: Option<Screens>,
    refresh_rate: f64,
    refused: bool,
    /// In kelvin, if Plasma is making the screen warmer.
    pub night_light: Option<f64>,
    /// When it was, or `None` to do it now.
    pub judged: Option<Instant>,
    /// One for each of the last seconds.
    counted: VecDeque<Counted>,
    /// Until then the pace says nothing.
    settled: Instant,

    pub thumbnails: Thumbnails,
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
        let faces = folder("XDG_CACHE_HOME", ".cache").join("faces");
        let history = History::load(folder("XDG_STATE_HOME", ".local/state").join("history.json"), faces);
        let volume = history.volume().to_string();
        // Without it the first second of each film is lost compiling them.
        let shaders = folder("XDG_CACHE_HOME", ".cache").join("shaders");
        if let Err(error) = fs::create_dir_all(&shaders) {
            eprintln!("mediaplayer: {}: {error}", shaders.display());
        }
        let shaders = shaders.to_string_lossy();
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
            ("gpu-shader-cache-dir", &shaders),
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

    pub fn new(
        mpv: Arc<Mpv>,
        video: Arc<VideoSurface>,
        started: Started,
        thumbnails: Thumbnails,
        tell: Box<dyn Fn(&Value) + Send>,
    ) -> Self {
        let awake = Awake::new(video.connection(), video.window())
            .inspect_err(|error| eprintln!("mediaplayer: the screen may go off: {error}"))
            .ok();
        let screens = Screens::new(video.connection())
            .inspect_err(|error| eprintln!("mediaplayer: nothing is known of the screens: {error}"))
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
            starting: None,
            start_by: None,
            ended: false,
            told_position: 0.0,
            remembered: Instant::now(),
            audio_delay: 0.0,
            subtitle_height: 100.0,
            covered: 0.0,
            lag: 0.0,
            screens,
            refresh_rate: 0.0,
            refused: false,
            night_light: None,
            judged: None,
            counted: VecDeque::new(),
            thumbnails,
            settled: Instant::now(),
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
            let event = self.mpv.wait(match (&self.measure, &self.film) {
                (Some(_), _) => 0.1,
                (None, Some(_)) => JUDGE_EVERY.as_secs_f64(),
                (None, None) => -1.0,
            });
            self.listen(event);
            for message in messages.try_iter() {
                match message {
                    Message::Quit => {
                        self.remember();
                        self.history.save();
                        return;
                    }
                    Message::Ask(request) => {
                        // Whatever is changed, the verdict is seen at once. These come by the dozen.
                        if !matches!(request, Request::Seek { .. } | Request::Cover { .. } | Request::Peek { .. }) {
                            self.judged = None;
                        }
                        self.answer(request);
                    }
                    Message::Video(notice) => self.notice(notice),
                    Message::Face => self.tell_face(),
                }
            }
            if self.start_by.is_some_and(|by| Instant::now() > by) {
                self.start();
            }
            self.keep_measuring();
            self.stay_awake();
            self.keep_judging();
        }
    }

    /// The picture that a film is remembered with.
    fn make_face(&self) {
        let picture = self.tracks.iter().any(|track| track.kind == "video" && track.selected);
        if let Some(film) = &self.film
            && self.settings.settings.remember
            && picture
            && !film.path.contains("://")
        {
            let face = self.history.face(&film.path);
            if !face.exists() {
                self.thumbnails.face(face);
            }
        }
    }

    fn tell_face(&self) {
        let face = self.film.as_ref().map(|film| self.history.face(&film.path)).filter(|face| face.exists());
        self.tell(&json!({ "face": face }));
    }

    /// Once the first frame is there, the film goes.
    fn start(&mut self) {
        self.start_by = None;
        if self.starting.take() == Some(false)
            && let Err(error) = self.mpv.set("pause", "no")
        {
            eprintln!("mediaplayer: pause: {error}");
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
                self.thumbnails.of(self.film.as_ref().map(|film| film.path.as_str()));
                self.tell_face();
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
                self.settle();
                self.judged = None;
                self.make_face();
                if self.starting.is_some() {
                    self.start_by = Some(Instant::now() + START_WITHIN);
                }
                if self.held || self.starting.is_some() {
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
                if self.loading.is_none() {
                    self.start();
                    self.thumbnails.of(None);
                }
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
            "pause" if self.starting.is_some() => return,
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
                self.refresh_rate = rate;
                self.settle();
                self.set_audio_delay(self.audio_delay);
                self.tell(&json!({ "refreshRate": rate }));
            }
            Notice::ColorRefused => self.refused = true,
            Notice::Drawn => {
                if self.start_by.is_some() {
                    self.start();
                }
            }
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

    /// Once a second, and whenever something changes that may change the verdict.
    fn keep_judging(&mut self) {
        if self.film.is_none() || self.held || self.judged.is_some_and(|last| last.elapsed() < JUDGE_EVERY) {
            return;
        }
        self.judged = Some(Instant::now());
        let facts = self.facts();
        if facts.width > 0.0 {
            self.tell(&json!({ "fidelity": facts.report() }));
        }
    }

    /// What has happened since the pace was settled: after a jump or a pause nothing can be said of it. And
    /// the frames that have been lost from the beginning.
    fn count(&mut self, rate: f64) -> (Counted, u64) {
        let clock = self.video.clock();
        let (frames, late) = clock.frames(rate);
        let (commits, direct) = clock.commits();
        let dropped = ["frame-drop-count", "decoder-frame-drop-count"].map(|name| self.mpv.number(name).unwrap_or(0.0));
        let lost = dropped.iter().sum::<f64>() as u64;
        let now = Counted { frames, late, lost, commits, direct };
        if self.paused || self.ended {
            self.settle();
        } else if Instant::now() > self.settled {
            self.counted.push_back(now);
        }
        while self.counted.len() > SECONDS_JUDGED {
            self.counted.pop_front();
        }
        let first = self.counted.front().unwrap_or(&now);
        let recent = Counted {
            frames: frames.saturating_sub(first.frames),
            late: late.saturating_sub(first.late),
            lost: lost.saturating_sub(first.lost),
            commits: commits.saturating_sub(first.commits),
            direct: direct.saturating_sub(first.direct),
        };
        (recent, lost)
    }

    fn settle(&mut self) {
        self.counted.clear();
        self.settled = Instant::now() + WARM_UP;
    }

    fn facts(&mut self) -> Facts {
        let video = self.mpv.value("video-params");
        let track = self.mpv.value("current-tracks/video");
        let output = self.mpv.value("video-out-params");
        let frame = self.mpv.value("osd-dimensions");
        let number = |map: &Value, name: &str| map[name].as_f64().unwrap_or_default();
        let text = |map: &Value, name: &str| map[name].as_str().unwrap_or_default().to_owned();
        let get = |name: &str| self.mpv.get(name).unwrap_or_default();
        let is = |name: &str, usual: &str| !["", usual].contains(&get(name).as_str());
        let rate = [get("container-fps"), get("estimated-vf-fps")].iter().find_map(|rate| rate.parse().ok());
        let rate = rate.unwrap_or(0.0);
        let format =
            |map: &Value| ["hw-pixelformat", "pixelformat"].into_iter().find_map(|name| map[name].as_str().map(bits));
        let sound = |name: &str| {
            let sound = self.mpv.value(name);
            Some(Sound { rate: sound["samplerate"].as_f64()?, channels: sound["channel-count"].as_i64()? })
        };
        let passes = self.mpv.value("vo-passes");
        let time: f64 = passes["fresh"].as_array().into_iter().flatten().map(|pass| number(pass, "avg")).sum();
        let drawing = self.video.drawing();
        let interlaced = self.mpv.value("video-frame-info/interlaced") == true;
        let knobs = ["brightness", "contrast", "saturation", "gamma", "hue"];
        let decoder = Some(get("hwdec-current")).filter(|decoder| !["", "no"].contains(&decoder.as_str()));
        let hdr = self.color.is_some_and(|color| color.hdr);
        let (output_hdr, output_peak, untouched) = match self.output {
            Some(OutputColor::Hdr { peak, untouched, .. }) => (true, peak, untouched),
            _ => (false, SDR_WHITE, false),
        };
        let mut facts = Facts {
            codec: text(&track, "codec"),
            profile: text(&track, "codec-profile"),
            width: number(&video, "dw"),
            height: number(&video, "dh"),
            bits: format(&video).unwrap_or(8),
            transfer: text(&video, "gamma"),
            primaries: text(&video, "primaries"),
            film_peak: if hdr { self.color.and_then(|color| color.peak()).unwrap_or_default() } else { 0.0 },
            scene_peak: output["max-pq-y"].as_f64().map(nits).unwrap_or_default(),
            dolby_vision: track["dolby-vision-profile"].as_i64(),
            rate,
            interlaced,
            decoder,
            lost: 0,
            lost_in_all: 0,
            drawn_width: number(&frame, "w") - number(&frame, "ml") - number(&frame, "mr"),
            drawn_height: number(&frame, "h") - number(&frame, "mt") - number(&frame, "mb"),
            scaler: get("scale"),
            tone_mapping: get("tone-mapping"),
            milliseconds: time / 1e6,
            renderer: drawing.renderer,
            deinterlaced: get("deinterlace-active") == "yes",
            gamma_converted: !hdr && self.color.is_some_and(|color| color.curve.is_none()),
            adjusted: knobs.iter().any(|knob| self.mpv.number(knob).unwrap_or_default() != 0.0),
            debanded: is("deband", "no"),
            blended: is("interpolation", "no"),
            shaders: self.mpv.value("glsl-shaders").as_array().map_or(0, Vec::len),
            stretched: self.mpv.number("video-aspect-override").is_some_and(|aspect| aspect > 0.0),
            cropped: self.mpv.number("panscan").is_some_and(|part| part > 0.0),
            speed: self.mpv.number("speed").unwrap_or(1.0),
            output_bits: drawing.bits,
            output_hdr,
            output_peak,
            untouched,
            refused: self.refused,
            screen: self.screens.as_mut().and_then(|screens| screens.find(&drawing.screen)),
            night_light: self.night_light,
            refresh_rate: self.refresh_rate,
            frames: 0,
            late: 0,
            direct: false,
            sound: self.mpv.value("current-tracks/audio/codec").as_str().map(str::to_owned),
            sound_in: sound("audio-params"),
            sound_out: sound("audio-out-params"),
            passthrough: get("audio-out-params/format").starts_with("spdif"),
            sound_speed: self.mpv.number("audio-speed-correction").unwrap_or(1.0),
        };
        let (counted, lost) = self.count(rate * facts.speed);
        (facts.lost, facts.lost_in_all) = (counted.lost, lost);
        (facts.frames, facts.late) = (counted.frames, counted.late);
        facts.direct = counted.commits > 0 && counted.direct == counted.commits;
        facts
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
        self.refused = false;
        self.judged = None;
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
            "lostWhenOpening": before[0] + before[1],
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

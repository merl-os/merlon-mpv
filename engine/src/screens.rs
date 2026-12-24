// SPDX-License-Identifier: GPL-3.0-or-later
//! What Plasma knows of each screen and does with it: HDR, colour profile, refresh rates and bits.

use serde::Serialize;
use std::error::Error;
use wayland_client::{
    Connection, Dispatch, EventQueue, QueueHandle, WEnum, event_created_child,
    globals::{GlobalListContents, registry_queue_init},
    protocol::wl_registry,
};

/// From plasma-wayland-protocols 1.23. The ones of the crate do not have what KWin gives since 6.6.
#[allow(clippy::all, clippy::pedantic, unused)]
mod protocol {
    use wayland_client::{self, protocol::*};
    pub mod __interfaces {
        use wayland_client::protocol::__interfaces::*;
        wayland_scanner::generate_interfaces!("protocols/kde-output-device-v2.xml");
    }
    use self::__interfaces::*;
    wayland_scanner::generate_client_code!("protocols/kde-output-device-v2.xml");
}
use protocol::{
    kde_output_device_mode_v2::{self, KdeOutputDeviceModeV2},
    kde_output_device_registry_v2::{self, KdeOutputDeviceRegistryV2},
    kde_output_device_v2::{self, Capability, ColorProfileSource, KdeOutputDeviceV2},
};

#[derive(Clone, Copy, Debug, Default, PartialEq, Serialize)]
pub struct Mode {
    pub width: i32,
    pub height: i32,
    /// In Hz.
    pub rate: f64,
}

/// Where Plasma takes the colours of the screen from.
#[derive(Clone, Debug, Default, PartialEq, Serialize)]
#[serde(rename_all = "kebab-case")]
pub enum Profile {
    /// It takes it for a usual one, without knowing.
    #[default]
    Assumed,
    /// What the maker wrote in the screen.
    Maker,
    /// The one in this file.
    File(String),
}

#[derive(Clone, Debug, Default, PartialEq, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct Screen {
    pub name: String,
    pub model: String,
    pub mode: Mode,
    #[serde(skip)]
    pub modes: Vec<Mode>,
    pub can_hdr: bool,
    pub hdr: bool,
    /// For SDR and for HDR.
    pub profile: Profile,
    pub hdr_profile: Profile,
    /// In cd/m². The peak is what the screen says of itself, 0 if it does not; the white, that of SDR when it
    /// is in HDR.
    pub peak: f64,
    pub white: f64,
    /// The most that are sent to it for each colour, 0 if nobody has said.
    pub bits: u32,
}

#[derive(Default)]
struct State {
    screens: Vec<Known>,
    modes: Vec<(KdeOutputDeviceModeV2, Mode)>,
}

struct Known {
    device: KdeOutputDeviceV2,
    screen: Screen,
    modes: Vec<KdeOutputDeviceModeV2>,
    current: Option<KdeOutputDeviceModeV2>,
    source: [Option<ColorProfileSource>; 2],
    files: [String; 2],
}

pub struct Screens {
    queue: EventQueue<State>,
    state: State,
}

impl Screens {
    pub fn new(connection: &Connection) -> Result<Self, Box<dyn Error>> {
        let (globals, mut queue) = registry_queue_init::<State>(connection)?;
        let _: KdeOutputDeviceRegistryV2 = globals.bind(&queue.handle(), 21..=26, ())?;
        let mut state = State::default();
        // Which there are, and how they are.
        queue.roundtrip(&mut state)?;
        queue.roundtrip(&mut state)?;
        Ok(Self { queue, state })
    }

    /// As it is now, by its name of `wl_output`. It waits for nobody: the events of the connection are read by
    /// the window.
    pub fn find(&mut self, name: &str) -> Option<Screen> {
        let _ = self.queue.dispatch_pending(&mut self.state);
        let known = self.state.screens.iter().find(|known| known.screen.name == name)?;
        let mode = |mode: &KdeOutputDeviceModeV2| self.state.modes.iter().find(|(other, _)| other == mode).map(|m| m.1);
        let profile = |place: usize| match known.source[place] {
            Some(ColorProfileSource::ICC) => Profile::File(known.files[place].clone()),
            Some(ColorProfileSource::EDID) => Profile::Maker,
            _ => Profile::Assumed,
        };
        Some(Screen {
            mode: known.current.as_ref().and_then(mode).unwrap_or_default(),
            modes: known.modes.iter().filter_map(mode).collect(),
            profile: profile(0),
            hdr_profile: profile(1),
            ..known.screen.clone()
        })
    }
}

impl Dispatch<KdeOutputDeviceRegistryV2, ()> for State {
    fn event(
        state: &mut Self,
        _: &KdeOutputDeviceRegistryV2,
        event: kde_output_device_registry_v2::Event,
        (): &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        if let kde_output_device_registry_v2::Event::Output { output } = event {
            state.screens.push(Known {
                device: output,
                screen: Screen::default(),
                modes: Vec::new(),
                current: None,
                source: [None, None],
                files: Default::default(),
            });
        }
    }

    event_created_child!(State, KdeOutputDeviceRegistryV2, [
        kde_output_device_registry_v2::EVT_OUTPUT_OPCODE => (KdeOutputDeviceV2, ()),
    ]);
}

impl Dispatch<KdeOutputDeviceV2, ()> for State {
    fn event(
        state: &mut Self,
        device: &KdeOutputDeviceV2,
        event: kde_output_device_v2::Event,
        (): &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        use kde_output_device_v2::Event;
        if matches!(event, Event::Removed) {
            state.screens.retain(|known| known.device != *device);
            return device.release();
        }
        let Some(known) = state.screens.iter_mut().find(|known| known.device == *device) else { return };
        let screen = &mut known.screen;
        match event {
            Event::Name { name } => screen.name = name,
            Event::Geometry { make, model, .. } => screen.model = format!("{make} {model}").trim().to_owned(),
            Event::Mode { mode } => {
                state.modes.push((mode.clone(), Mode::default()));
                known.modes.push(mode);
            }
            Event::CurrentMode { mode } => known.current = Some(mode),
            Event::Capabilities { flags: WEnum::Value(flags) } => {
                screen.can_hdr = flags.contains(Capability::HighDynamicRange);
            }
            Event::HighDynamicRange { hdr_enabled } => screen.hdr = hdr_enabled != 0,
            Event::SdrBrightness { sdr_brightness } => screen.white = sdr_brightness.into(),
            Event::BrightnessMetadata { max_peak_brightness, .. } => screen.peak = max_peak_brightness.into(),
            Event::BrightnessOverrides { max_peak_brightness: 0.., .. } => {}
            Event::MaxBitsPerColor { max_bpc } => screen.bits = max_bpc,
            Event::ColorProfileSource { source: WEnum::Value(source) } => known.source[0] = Some(source),
            Event::HdrColorProfileSource { source: WEnum::Value(source) } => known.source[1] = Some(source),
            Event::IccProfilePath { profile_path } => known.files[0] = profile_path,
            Event::HdrIccProfilePath { profile_path } => known.files[1] = profile_path,
            _ => {}
        }
    }

    event_created_child!(State, KdeOutputDeviceV2, [
        kde_output_device_v2::EVT_MODE_OPCODE => (KdeOutputDeviceModeV2, ()),
    ]);
}

impl Dispatch<KdeOutputDeviceModeV2, ()> for State {
    fn event(
        state: &mut Self,
        mode: &KdeOutputDeviceModeV2,
        event: kde_output_device_mode_v2::Event,
        (): &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        use kde_output_device_mode_v2::Event;
        if matches!(event, Event::Removed) {
            state.modes.retain(|(other, _)| other != mode);
            state.screens.iter_mut().for_each(|known| known.modes.retain(|other| other != mode));
            return mode.release();
        }
        let Some((_, known)) = state.modes.iter_mut().find(|(other, _)| other == mode) else { return };
        match event {
            Event::Size { width, height } => (known.width, known.height) = (width, height),
            Event::Refresh { refresh } => known.rate = f64::from(refresh) / 1000.0,
            _ => {}
        }
    }
}

impl Dispatch<wl_registry::WlRegistry, GlobalListContents> for State {
    fn event(
        _: &mut Self,
        _: &wl_registry::WlRegistry,
        _: wl_registry::Event,
        _: &GlobalListContents,
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
    }
}

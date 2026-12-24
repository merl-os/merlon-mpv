// SPDX-License-Identifier: GPL-3.0-or-later
//! The colour of a Wayland surface: what its display wants and what its pixels are.

use crate::{
    output::{DisplayColor, OutputColor, SDR_WHITE},
    video::State,
};
use std::os::fd::OwnedFd;
use wayland_client::{
    Connection, Dispatch, DispatchError, EventQueue, QueueHandle, WEnum, delegate_noop, protocol::wl_surface::WlSurface,
};
use wayland_protocols::wp::color_management::v1::client::{
    wp_color_management_surface_feedback_v1::{self, WpColorManagementSurfaceFeedbackV1},
    wp_color_management_surface_v1::WpColorManagementSurfaceV1,
    wp_color_manager_v1::{self, Feature, Primaries, RenderIntent, TransferFunction, WpColorManagerV1},
    wp_image_description_creator_params_v1::WpImageDescriptionCreatorParamsV1,
    wp_image_description_info_v1::{self, WpImageDescriptionInfoV1},
    wp_image_description_v1::{self, WpImageDescriptionV1},
};

const CHROMATICITY_SCALE: f64 = 1_000_000.0;
const BLACK_SCALE: f64 = 10_000.0;

/// What the events leave for `ColorSurface`, which only works between dispatches.
#[derive(Default)]
pub struct Answers {
    features: Vec<Feature>,
    transfers: Vec<TransferFunction>,
    primaries: Vec<Primaries>,
    stale: bool,
    /// Of the description that is being waited for.
    accepted: Option<bool>,
    information: DisplayColor,
    informed: bool,
}

pub struct ColorSurface {
    manager: WpColorManagerV1,
    surface: WpColorManagementSurfaceV1,
    feedback: WpColorManagementSurfaceFeedbackV1,
    pub display: DisplayColor,
}

impl ColorSurface {
    pub fn new(
        manager: WpColorManagerV1,
        surface: &WlSurface,
        queue: &mut EventQueue<State>,
        state: &mut State,
    ) -> Result<Self, DispatchError> {
        let handle = queue.handle();
        let feedback = manager.get_surface_feedback(surface, &handle, ());
        let own = manager.get_surface(surface, &handle, ());
        queue.roundtrip(state)?;
        state.color.stale = true;
        Ok(Self { manager, surface: own, feedback, display: DisplayColor::default() })
    }

    /// Asks again if the compositor has said that something changed. True if the answer is another one.
    pub fn refresh(&mut self, queue: &mut EventQueue<State>, state: &mut State) -> Result<bool, DispatchError> {
        if !std::mem::take(&mut state.color.stale) || !state.color.features.contains(&Feature::Parametric) {
            return Ok(false);
        }
        let handle = queue.handle();
        let preferred = self.feedback.get_preferred_parametric(&handle, ());
        if !wait(queue, state)? {
            preferred.destroy();
            return Ok(false);
        }
        state.color.information = DisplayColor::default();
        state.color.informed = false;
        preferred.get_information(&handle, ());
        while !state.color.informed {
            queue.blocking_dispatch(state)?;
        }
        preferred.destroy();
        let changed = state.color.information != self.display;
        self.display = state.color.information;
        Ok(changed)
    }

    /// Takes effect with the next commit of the surface. False if the compositor does not accept it.
    pub fn describe(
        &self,
        output: &OutputColor,
        queue: &mut EventQueue<State>,
        state: &mut State,
    ) -> Result<bool, DispatchError> {
        let (transfer, primaries) = match output {
            OutputColor::Sdr { .. } => (TransferFunction::Gamma22, Primaries::Srgb),
            OutputColor::Hdr { .. } => (TransferFunction::St2084Pq, Primaries::Bt2020),
        };
        let can = |feature| state.color.features.contains(&feature);
        if !can(Feature::Parametric)
            || !state.color.transfers.contains(&transfer)
            || !state.color.primaries.contains(&primaries)
        {
            self.surface.unset_image_description();
            return Ok(false);
        }

        let handle = queue.handle();
        let creator = self.manager.create_parametric_creator(&handle, ());
        creator.set_tf_named(transfer);
        creator.set_primaries_named(primaries);
        let white = SDR_WHITE as u32;
        if can(Feature::SetLuminances) {
            // PQ always goes from 0 to 10000; what is said here is where its white is.
            let maximum = if matches!(output, OutputColor::Sdr { .. }) { white } else { 10_000 };
            creator.set_luminances(0, maximum, white);
        }
        if let OutputColor::Hdr { peak, film, .. } = output
            && can(Feature::SetMasteringDisplayPrimaries)
        {
            // mpv lowers the peak but not the gamut, so that is still the one of the film.
            if let Some(gamut) = film.gamut {
                let [red, green, blue, white] =
                    gamut.map(|point| point.map(|value| (value * CHROMATICITY_SCALE).round() as i32));
                creator.set_mastering_display_primaries(
                    red[0], red[1], green[0], green[1], blue[0], blue[1], white[0], white[1],
                );
            }
            let maximum = film.peak().map_or(*peak, |brightest| brightest.min(*peak));
            creator.set_mastering_luminance((film.minimum * BLACK_SCALE).round() as u32, maximum.round() as u32);
            // Each has to be within the one before.
            let max_cll = if film.max_cll > 0.0 { film.max_cll.min(maximum) } else { maximum };
            creator.set_max_cll(max_cll.round() as u32);
            if film.max_fall > 0.0 {
                creator.set_max_fall(film.max_fall.min(max_cll).round() as u32);
            }
        }
        let description = creator.create(&handle, ());
        let accepted = wait(queue, state)?;
        if accepted {
            self.surface.set_image_description(&description, RenderIntent::Perceptual);
        }
        description.destroy();
        Ok(accepted)
    }
}

impl Drop for ColorSurface {
    fn drop(&mut self) {
        self.feedback.destroy();
        self.surface.destroy();
        self.manager.destroy();
    }
}

/// For the description that has just been asked for. There is never more than one.
fn wait(queue: &mut EventQueue<State>, state: &mut State) -> Result<bool, DispatchError> {
    state.color.accepted = None;
    loop {
        if let Some(accepted) = state.color.accepted {
            return Ok(accepted);
        }
        queue.blocking_dispatch(state)?;
    }
}

impl Dispatch<WpColorManagerV1, ()> for State {
    fn event(
        state: &mut Self,
        _: &WpColorManagerV1,
        event: wp_color_manager_v1::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        use wp_color_manager_v1::Event;
        match event {
            Event::SupportedFeature { feature: WEnum::Value(feature) } => state.color.features.push(feature),
            Event::SupportedTfNamed { tf: WEnum::Value(transfer) } => state.color.transfers.push(transfer),
            Event::SupportedPrimariesNamed { primaries: WEnum::Value(primaries) } => {
                state.color.primaries.push(primaries);
            }
            _ => {}
        }
    }
}

impl Dispatch<WpColorManagementSurfaceFeedbackV1, ()> for State {
    fn event(
        state: &mut Self,
        _: &WpColorManagementSurfaceFeedbackV1,
        _: wp_color_management_surface_feedback_v1::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        state.color.stale = true; // its only events say that the preferred description is another one
    }
}

impl Dispatch<WpImageDescriptionV1, ()> for State {
    fn event(
        state: &mut Self,
        _: &WpImageDescriptionV1,
        event: wp_image_description_v1::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        if let wp_image_description_v1::Event::Failed { msg, .. } = &event {
            eprintln!("mediaplayer: colour description refused: {msg}");
        }
        state.color.accepted = Some(!matches!(event, wp_image_description_v1::Event::Failed { .. }));
    }
}

impl Dispatch<WpImageDescriptionInfoV1, ()> for State {
    fn event(
        state: &mut Self,
        _: &WpImageDescriptionInfoV1,
        event: wp_image_description_info_v1::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        use wp_image_description_info_v1::Event;
        let color = &mut state.color.information;
        match event {
            Event::Luminances { max_lum, reference_lum, .. } => {
                color.maximum = max_lum.into();
                color.reference = reference_lum.into();
            }
            Event::TargetLuminance { min_lum, max_lum } => {
                color.target_minimum = f64::from(min_lum) / BLACK_SCALE;
                color.target_maximum = max_lum.into();
            }
            Event::TargetPrimaries { r_x, r_y, g_x, g_y, b_x, b_y, w_x, w_y } => {
                color.gamut = Some(
                    [[r_x, r_y], [g_x, g_y], [b_x, b_y], [w_x, w_y]]
                        .map(|point| point.map(|value| f64::from(value) / CHROMATICITY_SCALE)),
                );
            }
            Event::IccFile { icc, .. } => drop::<OwnedFd>(icc),
            Event::Done => state.color.informed = true,
            _ => {}
        }
    }
}

delegate_noop!(State: ignore WpColorManagementSurfaceV1);
delegate_noop!(State: ignore WpImageDescriptionCreatorParamsV1);

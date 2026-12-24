// SPDX-License-Identifier: GPL-3.0-or-later
//! The window over the others. Wayland has no way of asking for it, and Plasma does, for those that say so
//! in their `.desktop` file (`X-KDE-Wayland-Interfaces`).

use std::error::Error;
use wayland_client::{
    Connection, Dispatch, Proxy, QueueHandle,
    globals::{GlobalListContents, registry_queue_init},
    protocol::wl_registry,
};
use wayland_protocols_plasma::plasma_window_management::client::{
    org_kde_plasma_window::{self, OrgKdePlasmaWindow},
    org_kde_plasma_window_management::{self, OrgKdePlasmaWindowManagement},
};

const KEEP_ABOVE: u32 = 0x10;
const KEEP_BELOW: u32 = 0x20;

#[derive(Default)]
struct Windows(Vec<Window>);

struct Window {
    window: OrgKdePlasmaWindow,
    process: u32,
    state: u32,
}

/// Turns it on or off, and says how it is left.
pub fn toggle(connection: &Connection) -> Result<bool, Box<dyn Error>> {
    let (globals, mut queue) = registry_queue_init::<Windows>(connection)?;
    let manager: OrgKdePlasmaWindowManagement = globals.bind(&queue.handle(), 13..=16, ())?;
    let mut windows = Windows::default();
    // Which there are, and then how they are.
    queue.roundtrip(&mut windows)?;
    queue.roundtrip(&mut windows)?;
    let ours = windows.0.iter().find(|window| window.process == std::process::id());
    let above = ours.map(|window| {
        let above = window.state & KEEP_ABOVE == 0;
        window.window.set_state(KEEP_ABOVE | KEEP_BELOW, if above { KEEP_ABOVE } else { 0 });
        above
    });
    windows.0.iter().for_each(|window| window.window.destroy());
    drop(manager);
    connection.flush()?;
    above.ok_or_else(|| "the window is not in the list of Plasma".into())
}

impl Dispatch<OrgKdePlasmaWindowManagement, ()> for Windows {
    fn event(
        windows: &mut Self,
        manager: &OrgKdePlasmaWindowManagement,
        event: org_kde_plasma_window_management::Event,
        (): &(),
        _: &Connection,
        handle: &QueueHandle<Self>,
    ) {
        if let org_kde_plasma_window_management::Event::WindowWithUuid { uuid, .. } = event {
            let window = manager.get_window_by_uuid(uuid, handle, ());
            windows.0.push(Window { window, process: 0, state: 0 });
        }
    }
}

impl Dispatch<OrgKdePlasmaWindow, ()> for Windows {
    fn event(
        windows: &mut Self,
        window: &OrgKdePlasmaWindow,
        event: org_kde_plasma_window::Event,
        (): &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        let Some(ours) = windows.0.iter_mut().find(|one| one.window.id() == window.id()) else { return };
        match event {
            org_kde_plasma_window::Event::PidChanged { pid } => ours.process = pid,
            org_kde_plasma_window::Event::StateChanged { flags } => ours.state = flags,
            _ => {}
        }
    }
}

impl Dispatch<wl_registry::WlRegistry, GlobalListContents> for Windows {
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

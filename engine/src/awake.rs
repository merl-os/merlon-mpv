// SPDX-License-Identifier: GPL-3.0-or-later
//! The screen does not go off, nor does the computer sleep, while a film goes on. The compositor only heeds
//! it if the window can be seen.

use std::error::Error;
use wayland_client::{
    Connection, Dispatch, EventQueue, QueueHandle, delegate_noop,
    globals::{GlobalListContents, registry_queue_init},
    protocol::{wl_registry, wl_surface::WlSurface},
};
use wayland_protocols::wp::idle_inhibit::zv1::client::{
    zwp_idle_inhibit_manager_v1::ZwpIdleInhibitManagerV1, zwp_idle_inhibitor_v1::ZwpIdleInhibitorV1,
};

struct Nothing;

pub struct Awake {
    connection: Connection,
    queue: EventQueue<Nothing>,
    manager: ZwpIdleInhibitManagerV1,
    /// The one of the window: those that are inside do not count for KWin.
    window: WlSurface,
    inhibitor: Option<ZwpIdleInhibitorV1>,
}

impl Awake {
    pub fn new(connection: &Connection, window: &WlSurface) -> Result<Self, Box<dyn Error>> {
        let (globals, queue) = registry_queue_init(connection)?;
        let manager = globals.bind(&queue.handle(), 1..=1, ())?;
        Ok(Self { connection: connection.clone(), queue, manager, window: window.clone(), inhibitor: None })
    }

    pub fn keep(&mut self, awake: bool) {
        if awake == self.inhibitor.is_some() {
            return;
        }
        if let Some(inhibitor) = self.inhibitor.take() {
            inhibitor.destroy();
        }
        if awake {
            self.inhibitor = Some(self.manager.create_inhibitor(&self.window, &self.queue.handle(), ()));
        }
        let _ = self.connection.flush();
    }
}

impl Drop for Awake {
    fn drop(&mut self) {
        self.keep(false);
        self.manager.destroy();
        let _ = self.connection.flush();
    }
}

impl Dispatch<wl_registry::WlRegistry, GlobalListContents> for Nothing {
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
delegate_noop!(Nothing: ZwpIdleInhibitManagerV1);
delegate_noop!(Nothing: ZwpIdleInhibitorV1);

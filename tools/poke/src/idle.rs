// SPDX-License-Identifier: GPL-3.0-or-later
//! Whether the screen would go off if nobody touched anything.

use std::time::{Duration, Instant};
use wayland_client::{
    Connection, Dispatch, QueueHandle, delegate_noop,
    globals::{GlobalListContents, registry_queue_init},
    protocol::{wl_registry, wl_seat::WlSeat},
};
use wayland_protocols::ext::idle_notify::v1::client::{
    ext_idle_notification_v1::{self, ExtIdleNotificationV1},
    ext_idle_notifier_v1::ExtIdleNotifierV1,
};

struct Idle(bool);

pub fn tell(connection: &Connection, after: u32) {
    let (globals, mut queue) = registry_queue_init::<Idle>(connection).unwrap();
    let handle = queue.handle();
    let seat: WlSeat = globals.bind(&handle, 1..=1, ()).unwrap();
    let notifier: ExtIdleNotifierV1 = globals.bind(&handle, 1..=1, ()).unwrap();
    let notification = notifier.get_idle_notification(after, &seat, &handle, ());
    let mut idle = Idle(false);
    let end = Instant::now() + Duration::from_millis(u64::from(after) + 300);
    while Instant::now() < end {
        queue.roundtrip(&mut idle).unwrap();
        std::thread::sleep(Duration::from_millis(20));
    }
    notification.destroy();
    println!("{}", if idle.0 { "goes idle" } else { "stays awake" });
}

impl Dispatch<ExtIdleNotificationV1, ()> for Idle {
    fn event(
        idle: &mut Self,
        _: &ExtIdleNotificationV1,
        event: ext_idle_notification_v1::Event,
        (): &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        idle.0 = matches!(event, ext_idle_notification_v1::Event::Idled);
    }
}
impl Dispatch<wl_registry::WlRegistry, GlobalListContents> for Idle {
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
delegate_noop!(Idle: ignore WlSeat);
delegate_noop!(Idle: ExtIdleNotifierV1);

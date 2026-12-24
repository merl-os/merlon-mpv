// SPDX-License-Identifier: GPL-3.0-or-later
//! A desktop of one colour, for the edges of the windows to be seen in the pictures.

use wayland_client::{
    Connection, Dispatch, QueueHandle, delegate_noop,
    globals::{GlobalListContents, registry_queue_init},
    protocol::{wl_buffer::WlBuffer, wl_compositor::WlCompositor, wl_registry, wl_surface::WlSurface},
};
use wayland_protocols::wp::{
    single_pixel_buffer::v1::client::wp_single_pixel_buffer_manager_v1::WpSinglePixelBufferManagerV1,
    viewporter::client::{wp_viewport::WpViewport, wp_viewporter::WpViewporter},
};
use wayland_protocols_wlr::layer_shell::v1::client::{
    zwlr_layer_shell_v1::{Layer, ZwlrLayerShellV1},
    zwlr_layer_surface_v1::{self, Anchor, ZwlrLayerSurfaceV1},
};

struct Backdrop {
    surface: WlSurface,
    viewport: WpViewport,
    buffer: WlBuffer,
}

impl Dispatch<ZwlrLayerSurfaceV1, ()> for Backdrop {
    fn event(
        backdrop: &mut Self,
        layer: &ZwlrLayerSurfaceV1,
        event: zwlr_layer_surface_v1::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        if let zwlr_layer_surface_v1::Event::Configure { serial, width, height } = event {
            layer.ack_configure(serial);
            backdrop.viewport.set_destination(width as i32, height as i32);
            backdrop.surface.attach(Some(&backdrop.buffer), 0, 0);
            backdrop.surface.damage(0, 0, i32::MAX, i32::MAX);
            backdrop.surface.commit();
        }
    }
}

impl Dispatch<wl_registry::WlRegistry, GlobalListContents> for Backdrop {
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
delegate_noop!(Backdrop: WlCompositor);
delegate_noop!(Backdrop: ignore WlSurface);
delegate_noop!(Backdrop: ignore WlBuffer);
delegate_noop!(Backdrop: WpSinglePixelBufferManagerV1);
delegate_noop!(Backdrop: WpViewporter);
delegate_noop!(Backdrop: WpViewport);
delegate_noop!(Backdrop: ignore ZwlrLayerShellV1);

pub fn show(connection: &Connection) -> ! {
    let (globals, mut queue) = registry_queue_init::<Backdrop>(connection).unwrap();
    let handle = queue.handle();
    let compositor: WlCompositor = globals.bind(&handle, 4..=4, ()).unwrap();
    let pixels: WpSinglePixelBufferManagerV1 = globals.bind(&handle, 1..=1, ()).unwrap();
    let viewporter: WpViewporter = globals.bind(&handle, 1..=1, ()).unwrap();
    let shell: ZwlrLayerShellV1 = globals.bind(&handle, 1..=1, ()).unwrap();
    let surface = compositor.create_surface(&handle, ());
    let layer = shell.get_layer_surface(&surface, None, Layer::Background, "desktop".into(), &handle, ());
    layer.set_anchor(Anchor::all());
    layer.set_exclusive_zone(-1);
    let part = |level: f64| (level * f64::from(u32::MAX)) as u32;
    let mut backdrop = Backdrop {
        viewport: viewporter.get_viewport(&surface, &handle, ()),
        buffer: pixels.create_u32_rgba_buffer(part(0.45), part(0.55), part(0.68), u32::MAX, &handle, ()),
        surface,
    };
    backdrop.surface.commit();
    loop {
        queue.blocking_dispatch(&mut backdrop).unwrap();
    }
}

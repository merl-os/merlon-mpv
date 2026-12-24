// SPDX-License-Identifier: GPL-3.0-or-later
//! The film, in a Wayland surface of its own between the window and its controls, so that the compositor
//! gets its pixels untouched and knows what they are. mpv draws on it from a thread that nothing else uses.

use crate::{
    clock::PresentClock,
    color::{Answers, ColorSurface},
    corners::Corners,
    mpv::{Mpv, check, sys},
    output::{DisplayColor, OutputColor},
};
use khronos_egl as egl;
use std::{
    collections::HashMap,
    error::Error,
    ffi::{CStr, CString, c_char, c_int, c_void},
    os::fd::{AsRawFd, FromRawFd, OwnedFd},
    ptr::null_mut,
    sync::{
        Arc, Mutex, MutexGuard, PoisonError,
        atomic::{AtomicBool, Ordering},
        mpsc,
    },
    thread::JoinHandle,
};
use wayland_backend::sys::client::{Backend, ObjectId};
use wayland_client::{
    Connection, Dispatch, EventQueue, Proxy, QueueHandle, WEnum, delegate_noop,
    globals::{GlobalListContents, registry_queue_init},
    protocol::{
        wl_compositor::WlCompositor,
        wl_output::{self, WlOutput},
        wl_region::WlRegion,
        wl_registry,
        wl_subcompositor::WlSubcompositor,
        wl_subsurface::WlSubsurface,
        wl_surface::{self, WlSurface},
    },
};
use wayland_egl::WlEglSurface;
use wayland_protocols::wp::{
    color_management::v1::client::wp_color_manager_v1::WpColorManagerV1,
    content_type::v1::client::{
        wp_content_type_manager_v1::WpContentTypeManagerV1,
        wp_content_type_v1::{Type as ContentType, WpContentTypeV1},
    },
    fifo::v1::client::{wp_fifo_manager_v1::WpFifoManagerV1, wp_fifo_v1::WpFifoV1},
    presentation_time::client::{
        wp_presentation::WpPresentation,
        wp_presentation_feedback::{self, Kind, WpPresentationFeedback},
    },
    viewporter::client::{wp_viewport::WpViewport, wp_viewporter::WpViewporter},
};

const EGL_PLATFORM_WAYLAND: egl::Enum = 0x31D8;
const EGL_COLOR_COMPONENT_TYPE_EXT: c_int = 0x3339;
const EGL_COLOR_COMPONENT_TYPE_FIXED_EXT: c_int = 0x333A;
const EGL_COLOR_COMPONENT_TYPE_FLOAT_EXT: c_int = 0x333B;
const GL_RGBA: u32 = 0x1908;
const GL_RGBA8: c_int = 0x8058;
const GL_RGB10_A2: c_int = 0x8059;
const GL_RGBA16F: c_int = 0x881A;
const GL_UNSIGNED_INT_2_10_10_10_REV: u32 = 0x8368;
const GL_RENDERER: u32 = 0x1F01;

/// Sizes in pixels.
pub type Size = (i32, i32);

#[derive(Clone, Copy, Debug)]
pub struct Geometry {
    /// In the window's coordinates.
    pub size: Size,
    pub pixels: Size,
    /// With a fractional scale, the size of a window that fills the screen does not say how many pixels the
    /// screen has: 1271 at 170 % are 2161, and there are 2160. Then `pixels` is what the screen says.
    pub full_screen: bool,
    /// Of its corners, in the window's coordinates. 0, square.
    pub radius: i32,
}

/// What the video tells to whoever controls it.
pub enum Notice {
    Display(DisplayColor),
    /// And how many refreshes later than mpv believes each frame is seen.
    RefreshRate(f64, usize),
    ColorRefused,
    /// The first frame after `release`.
    Drawn,
    /// 10 bits per channel in 16, RGB, from the top left corner.
    Captured(Vec<u16>, Size),
    Failed(String),
}

#[derive(Default)]
struct Changes {
    geometry: Option<Geometry>,
    output: Option<OutputColor>,
    held: bool,
    released: bool,
    redraw: bool,
    capture: bool,
}

/// How it is being drawn, and where it is seen.
#[derive(Clone, Default)]
pub struct Drawing {
    /// Bits of each colour that the compositor gets.
    pub bits: u32,
    pub renderer: String,
    /// The name of the screen for the compositor.
    pub screen: String,
}

struct Shared {
    changes: Mutex<Changes>,
    drawing: Mutex<Drawing>,
    clock: Mutex<PresentClock>,
    quit: AtomicBool,
    frame: AtomicBool,
    wakeup: OwnedFd,
}

impl Shared {
    fn wake(&self) {
        // SAFETY: the descriptor is ours. It can only fail if it is already full of wake-ups.
        unsafe { libc::eventfd_write(self.wakeup.as_raw_fd(), 1) };
    }
}

fn lock<T>(mutex: &Mutex<T>) -> MutexGuard<'_, T> {
    mutex.lock().unwrap_or_else(PoisonError::into_inner)
}

pub struct VideoSurface {
    shared: Arc<Shared>,
    /// Only the drawing thread waits for events on it. If two threads did, one could take what the other is
    /// about to wait for, and that one would wait forever: wayland-client looks at its queue first, and then
    /// gets ready to read.
    connection: Connection,
    /// The same one for the compositor, for the thread of the player.
    for_player: Connection,
    /// In that one.
    parent: WlSurface,
    subsurface: WlSubsurface,
    thread: Option<JoinHandle<()>>,
}

impl VideoSurface {
    /// # Safety
    /// `display` and `parent` must be a live `wl_display` and `wl_surface`, and outlive this.
    pub unsafe fn new(
        display: *mut c_void,
        parent: *mut c_void,
        mpv: Arc<Mpv>,
        notify: impl Fn(Notice) + Send + 'static,
    ) -> Result<Self, Box<dyn Error>> {
        // SAFETY: promised by the caller.
        let connect = || unsafe {
            let connection = Connection::from_backend(Backend::from_foreign_display(display.cast()));
            let parent = ObjectId::from_ptr(WlSurface::interface(), parent.cast())?;
            let parent = WlSurface::from_id(&connection, parent)?;
            Ok::<_, Box<dyn Error>>((connection, parent))
        };
        let (connection, parent) = connect()?;
        let (for_player, parent_for_player) = connect()?;
        let descriptor = unsafe { libc::eventfd(0, libc::EFD_CLOEXEC | libc::EFD_NONBLOCK) };
        if descriptor < 0 {
            return Err(std::io::Error::last_os_error().into());
        }
        let shared = Arc::new(Shared {
            changes: Mutex::default(),
            drawing: Mutex::default(),
            clock: Mutex::default(),
            quit: AtomicBool::new(false),
            frame: AtomicBool::new(false),
            // SAFETY: just created, and of nobody else.
            wakeup: unsafe { OwnedFd::from_raw_fd(descriptor) },
        });

        let (globals, mut queue) = registry_queue_init::<State>(&connection)?;
        let handle = queue.handle();
        let compositor: WlCompositor = globals.bind(&handle, 4..=4, ())?;
        let subcompositor: WlSubcompositor = globals.bind(&handle, 1..=1, ())?;
        let viewporter: WpViewporter = globals.bind(&handle, 1..=1, ())?;
        let presentation: WpPresentation = globals.bind(&handle, 1..=1, ())?;
        let surface = compositor.create_surface(&handle, ());
        // The mouse goes to the window.
        let nothing = compositor.create_region(&handle, ());
        surface.set_input_region(Some(&nothing));
        nothing.destroy();
        let subsurface = subcompositor.get_subsurface(&surface, &parent, &handle, ());
        subsurface.set_position(0, 0);
        subsurface.set_desync();
        let viewport = viewporter.get_viewport(&surface, &handle, ());
        if let Ok(types) = globals.bind::<WpContentTypeManagerV1, _, _>(&handle, 1..=1, ()) {
            types.get_surface_content_type(&surface, &handle, ()).set_content_type(ContentType::Video);
        }

        let fifo = globals
            .bind::<WpFifoManagerV1, _, _>(&handle, 1..=1, ())
            .ok()
            .map(|manager| manager.get_fifo(&surface, &handle, ()));

        let mut state = State {
            color: Answers::default(),
            shared: shared.clone(),
            context: null_mut(),
            refresh_rate: 0.0,
            new_rate: None,
            outputs: HashMap::new(),
            queued: 0,
            depth: if fifo.is_some() { 2 } else { 1 },
            owed: false,
            output: None,
            entered: false,
        };
        for global in globals.contents().clone_list() {
            if global.interface == WlOutput::interface().name {
                globals.registry().bind::<WlOutput, _, _>(global.name, global.version.min(4), &handle, ());
            }
        }
        // From version 2 on, identities come in two halves; nothing here needs them.
        let color = match globals.bind::<WpColorManagerV1, _, _>(&handle, 1..=1, ()) {
            Ok(manager) => Some(ColorSurface::new(manager, &surface, &mut queue, &mut state)?),
            Err(_) => None,
        };

        let (ready, started) = mpsc::channel();
        let video = Painter {
            mpv,
            notify: Box::new(notify),
            shared: shared.clone(),
            connection: connection.clone(),
            queue,
            state,
            compositor,
            presentation,
            surface,
            viewport,
            fifo,
            color,
            geometry: None,
            pixels: (0, 0),
            redraw: false,
            skipped: false,
        };
        let thread = std::thread::Builder::new().name("video".into()).spawn(move || video.run(&ready))?;
        let video =
            Self { shared, connection, for_player, parent: parent_for_player, subsurface, thread: Some(thread) };
        // Without its output, mpv would open a window of its own.
        started.recv()??;
        Ok(video)
    }

    pub fn resize(&self, geometry: Geometry) {
        lock(&self.shared.changes).geometry = Some(geometry);
        self.shared.wake();
    }

    /// `sibling`: another surface with the same parent, like that of the controls. Seen with the next
    /// commit of the parent.
    ///
    /// # Safety
    /// It must be a live `wl_surface` of the same connection.
    pub unsafe fn place_below(&self, sibling: *mut c_void) {
        // SAFETY: promised by the caller.
        let sibling = unsafe { ObjectId::from_ptr(WlSurface::interface(), sibling.cast()) };
        if let Ok(sibling) = sibling.and_then(|id| WlSurface::from_id(&self.connection, id)) {
            self.subsurface.place_below(&sibling);
            let _ = self.connection.flush();
        }
    }

    /// Until `release` nothing new is shown, so that no frame drawn for the old colour goes out with the
    /// new description, nor the other way round. mpv is given its options in between.
    pub fn hold(&self) {
        lock(&self.shared.changes).held = true;
    }

    /// `output`: `None` if it is the one it already had.
    pub fn release(&self, output: Option<OutputColor>) {
        let mut changes = lock(&self.shared.changes);
        changes.held = false;
        changes.released = true;
        changes.redraw = true;
        if output.is_some() {
            changes.output = output;
        }
        drop(changes);
        self.shared.wake();
    }

    /// The next frame as the compositor gets it comes in a `Notice::Captured`.
    pub fn capture(&self) {
        lock(&self.shared.changes).capture = true;
        self.shared.wake();
    }

    /// The connection for the thread of the player, and for nobody else.
    pub fn for_player(&self) -> &Connection {
        &self.for_player
    }

    /// The surface of the window, in that connection.
    pub fn window(&self) -> &WlSurface {
        &self.parent
    }

    pub fn drawing(&self) -> Drawing {
        lock(&self.shared.drawing).clone()
    }

    pub fn clock(&self) -> PresentClock {
        lock(&self.shared.clock).clone()
    }

    pub fn reset_clock(&self) {
        *lock(&self.shared.clock) = PresentClock::default();
    }
}

impl Drop for VideoSurface {
    fn drop(&mut self) {
        self.shared.quit.store(true, Ordering::Release);
        self.shared.wake();
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
        self.subsurface.destroy();
        let _ = self.connection.flush();
    }
}

/// What the events of Wayland change. It lives in the drawing thread.
pub struct State {
    pub color: Answers,
    shared: Arc<Shared>,
    context: *mut sys::mpv_render_context,
    refresh_rate: f64,
    new_rate: Option<f64>,
    /// The size of each screen as it is seen, and the one with the video.
    outputs: HashMap<ObjectId, Screen>,
    /// Commits that are not on the screen yet, and how many there have to be. The compositor may start with
    /// the next refresh as soon as anything changes, such as the controls, without waiting for a frame that
    /// takes some milliseconds to draw. With one ahead, that does not matter.
    queued: usize,
    depth: usize,
    /// The player waits to be told that it can give another frame.
    owed: bool,
    output: Option<ObjectId>,
    entered: bool,
}

#[derive(Clone, Default)]
struct Screen {
    name: String,
    mode: Size,
    on_its_side: bool,
}

impl State {
    fn ask_for_more(&mut self) {
        if self.queued < self.depth && !self.context.is_null() && std::mem::take(&mut self.owed) {
            // SAFETY: only the drawing thread gets here, while the context lives.
            unsafe { sys::mpv_render_context_report_swap(self.context) };
        }
    }
}

// SAFETY: the context is null until the drawing thread, the only one that uses it, creates it.
unsafe impl Send for State {}

/// Of a commit whose presentation is still to come.
struct Commit {
    /// It is a frame that the player asked for, and not one drawn again for a change of size.
    from_player: bool,
    repeat: bool,
}

struct Painter {
    mpv: Arc<Mpv>,
    notify: Box<dyn Fn(Notice) + Send>,
    shared: Arc<Shared>,
    connection: Connection,
    queue: EventQueue<State>,
    state: State,
    compositor: WlCompositor,
    presentation: WpPresentation,
    surface: WlSurface,
    viewport: WpViewport,
    /// Without it, a frame that comes before the previous one is seen takes its place.
    fifo: Option<WpFifoV1>,
    color: Option<ColorSurface>,
    geometry: Option<Geometry>,
    pixels: Size,
    redraw: bool,
    /// The player has given a frame while held.
    skipped: bool,
}

struct Graphics {
    egl: egl::Instance<egl::Static>,
    display: egl::Display,
    context: egl::Context,
    surface: egl::Surface,
    window: WlEglSurface,
    format: Format,
    corners: Option<Corners>,
}

/// Of the pixels that the compositor gets.
#[derive(Clone, Copy)]
struct Format {
    bits: c_int,
    float: bool,
    /// To which mpv dithers.
    depth: c_int,
    gl: c_int,
}

/// From best to worst. NVIDIA has no windows of 10 bits on Wayland, but half floats hold any value of 10
/// bits exactly enough to give it back.
const FORMATS: [Format; 3] = [
    Format { bits: 10, float: false, depth: 10, gl: GL_RGB10_A2 },
    Format { bits: 16, float: true, depth: 10, gl: GL_RGBA16F },
    Format { bits: 8, float: false, depth: 8, gl: GL_RGBA8 },
];

type Started = mpsc::Sender<Result<(), String>>;

impl Painter {
    fn run(mut self, started: &Started) {
        let graphics = match self.set_up() {
            Ok(graphics) => graphics,
            Err(error) => {
                let _ = started.send(Err(error.to_string()));
                return;
            }
        };
        let _ = started.send(Ok(()));
        if let Err(error) = self.paint(&graphics) {
            (self.notify)(Notice::Failed(error.to_string()));
        }

        // SAFETY: created in set_up, in this thread, and with its OpenGL context still current.
        unsafe { sys::mpv_render_context_free(self.state.context) };
        self.state.context = null_mut();
        let _ = graphics.egl.make_current(graphics.display, None, None, None);
        let _ = graphics.egl.destroy_surface(graphics.display, graphics.surface);
        let _ = graphics.egl.destroy_context(graphics.display, graphics.context);
        self.color = None;
        if let Some(fifo) = &self.fifo {
            fifo.destroy();
        }
        self.viewport.destroy();
        self.surface.destroy();
        let _ = self.connection.flush();
    }

    fn set_up(&mut self) -> Result<Graphics, Box<dyn Error>> {
        let graphics = Graphics::new(&self.connection, &self.surface)?;
        {
            let mut drawing = lock(&self.shared.drawing);
            drawing.bits = graphics.format.depth.unsigned_abs();
            drawing.renderer = graphics.renderer();
        }

        let mut gl =
            sys::mpv_opengl_init_params { get_proc_address: Some(get_proc_address), get_proc_address_ctx: null_mut() };
        let mut advanced: c_int = 1;
        let mut parameters = [
            parameter(sys::MPV_RENDER_PARAM_API_TYPE, sys::MPV_RENDER_API_TYPE_OPENGL.as_ptr().cast_mut()),
            parameter(sys::MPV_RENDER_PARAM_RENDERER, sys::MPV_RENDER_RENDERER_GPU_NEXT.as_ptr().cast_mut()),
            parameter(sys::MPV_RENDER_PARAM_OPENGL_INIT_PARAMS, &raw mut gl),
            parameter(sys::MPV_RENDER_PARAM_WL_DISPLAY, self.connection.backend().display_ptr()),
            parameter(sys::MPV_RENDER_PARAM_ADVANCED_CONTROL, &raw mut advanced),
            parameter(sys::MPV_RENDER_PARAM_INVALID, null_mut::<c_void>()),
        ];
        // SAFETY: the parameters are of the types that render.h asks for, and the OpenGL context is current.
        // The callback gets the shared state, which the painter keeps alive for longer than the context.
        unsafe {
            check(sys::mpv_render_context_create(&mut self.state.context, self.mpv.raw(), parameters.as_mut_ptr()))
                .map_err(|error| error.to_string())?;
            sys::mpv_render_context_set_update_callback(
                self.state.context,
                Some(frame_ready),
                Arc::as_ptr(&self.shared).cast_mut().cast(),
            );
            // Until the first one, mpv waits for no frame to be seen and sends hundreds per second.
            sys::mpv_render_context_report_swap(self.state.context);
        }
        Ok(graphics)
    }

    fn paint(&mut self, graphics: &Graphics) -> Result<(), Box<dyn Error>> {
        while !self.shared.quit.load(Ordering::Acquire) {
            self.wait()?;
            self.apply_changes(graphics)?;
            let mut draw = std::mem::take(&mut self.redraw);
            if self.shared.frame.swap(false, Ordering::AcqRel) {
                // SAFETY: from this thread only, as with the rest of the context.
                let flags = unsafe { sys::mpv_render_context_update(self.state.context) };
                draw |= flags & u64::from(sys::MPV_RENDER_UPDATE_FRAME) != 0;
            }
            if draw && self.pixels.0 > 0 && self.pixels.1 > 0 {
                self.draw(graphics)?;
            }
        }
        Ok(())
    }

    /// For an event of Wayland or for somebody to call `wake`.
    fn wait(&mut self) -> Result<(), Box<dyn Error>> {
        self.queue.dispatch_pending(&mut self.state)?;
        self.queue.flush()?;
        // Qt reads the same connection from its own thread. Whoever reads, each event goes to its queue.
        if let Some(guard) = self.queue.prepare_read() {
            let busy = self.redraw || self.shared.frame.load(Ordering::Acquire);
            let mut files = [guard.connection_fd().as_raw_fd(), self.shared.wakeup.as_raw_fd()]
                .map(|fd| libc::pollfd { fd, events: libc::POLLIN, revents: 0 });
            // SAFETY: an array of two, with descriptors that outlive the call.
            unsafe { libc::poll(files.as_mut_ptr(), 2, if busy { 0 } else { -1 }) };
            if files[0].revents != 0 {
                guard.read()?;
            }
            if files[1].revents != 0 {
                let mut count = 0;
                // SAFETY: the descriptor is an eventfd that does not block.
                unsafe { libc::eventfd_read(self.shared.wakeup.as_raw_fd(), &mut count) };
            }
        }
        self.queue.dispatch_pending(&mut self.state)?;
        Ok(())
    }

    fn apply_changes(&mut self, graphics: &Graphics) -> Result<(), Box<dyn Error>> {
        if let Some(rate) = self.state.new_rate.take() {
            (self.notify)(Notice::RefreshRate(rate, self.state.depth - 1));
        }
        if let Some(color) = &mut self.color
            && color.refresh(&mut self.queue, &mut self.state)?
        {
            (self.notify)(Notice::Display(color.display));
        }
        let (geometry, output) = {
            let mut changes = lock(&self.shared.changes);
            self.redraw |= changes.capture | std::mem::take(&mut changes.redraw);
            (changes.geometry.take(), changes.output.take())
        };
        let moved = std::mem::take(&mut self.state.entered);
        if moved {
            let screen = self.state.output.as_ref().and_then(|output| self.state.outputs.get(output));
            lock(&self.shared.drawing).screen = screen.map(|screen| screen.name.clone()).unwrap_or_default();
        }
        if let Some(geometry) = geometry.or(self.geometry.filter(|_| moved))
            && geometry.size.0 > 0
            && geometry.size.1 > 0
        {
            self.geometry = Some(geometry);
            let size = geometry.size;
            let screen = self.state.output.as_ref().and_then(|output| self.state.outputs.get(output));
            let pixels = match screen {
                Some(screen) if geometry.full_screen && screen.on_its_side => (screen.mode.1, screen.mode.0),
                Some(screen) if geometry.full_screen => screen.mode,
                _ => geometry.pixels,
            };
            self.pixels = pixels;
            graphics.window.resize(pixels.0, pixels.1, 0, 0);
            self.viewport.set_destination(size.0, size.1);
            // Without this the compositor would mix the two bits of alpha with what is behind.
            let opaque = self.compositor.create_region(&self.queue.handle(), ());
            let radius = geometry.radius;
            opaque.add(radius, 0, size.0 - 2 * radius, size.1);
            opaque.add(0, radius, size.0, size.1 - 2 * radius);
            self.surface.set_opaque_region(Some(&opaque));
            opaque.destroy();
            self.redraw = true;
        }
        if let Some(output) = output {
            let accepted = match &self.color {
                Some(color) => color.describe(&output, &mut self.queue, &mut self.state)?,
                None => false,
            };
            if !accepted {
                (self.notify)(Notice::ColorRefused);
            }
            self.redraw = true;
        }
        Ok(())
    }

    fn draw(&mut self, graphics: &Graphics) -> Result<(), Box<dyn Error>> {
        let context = self.state.context;
        let mut frame = sys::mpv_render_frame_info { flags: 0, target_time: 0 };
        let has = |frame: &sys::mpv_render_frame_info, flag: u32| frame.flags & u64::from(flag) != 0;
        let held = lock(&self.shared.changes).held;
        let mut target =
            sys::mpv_opengl_fbo { fbo: 0, w: self.pixels.0, h: self.pixels.1, internal_format: graphics.format.gl };
        let mut flip: c_int = 1;
        let mut depth = graphics.format.depth;
        let mut skip = c_int::from(held);
        let mut parameters = [
            parameter(sys::MPV_RENDER_PARAM_OPENGL_FBO, &raw mut target),
            parameter(sys::MPV_RENDER_PARAM_FLIP_Y, &raw mut flip),
            parameter(sys::MPV_RENDER_PARAM_DEPTH, &raw mut depth),
            parameter(sys::MPV_RENDER_PARAM_SKIP_RENDERING, &raw mut skip),
            parameter(sys::MPV_RENDER_PARAM_INVALID, null_mut::<c_void>()),
        ];
        // SAFETY: the types are those of render.h and render_gl.h; the context is current in this thread.
        unsafe {
            sys::mpv_render_context_get_info(context, parameter(sys::MPV_RENDER_PARAM_NEXT_FRAME_INFO, &raw mut frame));
            // It returns when the frame is due.
            sys::mpv_render_context_render(context, parameters.as_mut_ptr());
        }
        let from_player =
            has(&frame, sys::MPV_RENDER_FRAME_INFO_PRESENT) && !has(&frame, sys::MPV_RENDER_FRAME_INFO_REDRAW);
        // If held, it will be seen in the commit that comes with the release.
        self.skipped |= from_player;
        if held {
            return Ok(());
        }
        if std::mem::take(&mut lock(&self.shared.changes).capture) {
            (self.notify)(Notice::Captured(graphics.read(self.pixels), self.pixels));
        }
        if let (Some(corners), Some(Geometry { size, radius: 1.., .. })) = (&graphics.corners, self.geometry) {
            let radius = self.geometry.map_or(0, |geometry| geometry.radius);
            corners.cut(self.pixels, (f64::from(radius * self.pixels.0) / f64::from(size.0)).round() as i32);
        }
        let commit = Commit { from_player, repeat: has(&frame, sys::MPV_RENDER_FRAME_INFO_REPEAT) };
        self.presentation.feedback(&self.surface, &self.queue.handle(), commit);
        if let Some(fifo) = &self.fifo {
            fifo.set_barrier();
            fifo.wait_barrier();
        }
        graphics.egl.swap_buffers(graphics.display, graphics.surface)?;
        self.state.queued += 1;
        self.state.owed |= std::mem::take(&mut self.skipped);
        self.state.ask_for_more();
        if std::mem::take(&mut lock(&self.shared.changes).released) {
            (self.notify)(Notice::Drawn);
        }
        Ok(())
    }
}

impl Graphics {
    fn new(connection: &Connection, surface: &WlSurface) -> Result<Self, Box<dyn Error>> {
        let egl = egl::Instance::new(egl::Static);
        // SAFETY: the connection outlives the drawing thread. Qt has initialized this same EGL display, so
        // it is never terminated here.
        let display = unsafe {
            egl.get_platform_display(
                EGL_PLATFORM_WAYLAND,
                connection.backend().display_ptr().cast(),
                &[egl::ATTRIB_NONE],
            )?
        };
        egl.initialize(display)?;
        egl.bind_api(egl::OPENGL_API)?;
        let (config, format) = FORMATS
            .into_iter()
            .find_map(|format| Some((Self::config(&egl, display, format)?, format)))
            .ok_or("no format to draw the video")?;
        #[rustfmt::skip]
        let version = [
            egl::CONTEXT_MAJOR_VERSION, 4, egl::CONTEXT_MINOR_VERSION, 5,
            egl::CONTEXT_OPENGL_PROFILE_MASK, egl::CONTEXT_OPENGL_CORE_PROFILE_BIT, egl::NONE,
        ];
        let context = egl.create_context(display, config, None, &version)?;
        let window = WlEglSurface::new(surface.id(), 16, 16)?;
        // SAFETY: the window is kept next to its surface.
        let surface = unsafe {
            egl.create_platform_window_surface(display, config, window.ptr().cast_mut(), &[egl::ATTRIB_NONE])?
        };
        egl.make_current(display, Some(surface), Some(surface), Some(context))?;
        // The wait for the screen is done with the presentation times, not inside the driver.
        egl.swap_interval(display, 0)?;
        let corners = Corners::new(&|name| egl.get_proc_address(name));
        let graphics = Self { egl, display, context, surface, window, format, corners };
        eprintln!("mediaplayer: drawing with {} at {} bits in {}", graphics.renderer(), format.depth, format.bits);
        Ok(graphics)
    }

    /// With exactly these bits: EGL puts first those that have more, like half floats.
    fn config(egl: &egl::Instance<egl::Static>, display: egl::Display, format: Format) -> Option<egl::Config> {
        let Format { bits, float, .. } = format;
        // Not everybody knows this attribute, and without it they are all fixed.
        let kind = if float { EGL_COLOR_COMPONENT_TYPE_FLOAT_EXT } else { EGL_COLOR_COMPONENT_TYPE_FIXED_EXT };
        #[rustfmt::skip]
        let wanted = [
            egl::SURFACE_TYPE, egl::WINDOW_BIT, egl::RENDERABLE_TYPE, egl::OPENGL_BIT,
            egl::RED_SIZE, bits, egl::GREEN_SIZE, bits, egl::BLUE_SIZE, bits,
            if float { EGL_COLOR_COMPONENT_TYPE_EXT } else { egl::NONE }, kind, egl::NONE,
        ];
        let mut configs = Vec::with_capacity(64);
        egl.choose_config(display, &wanted, &mut configs).ok()?;
        let attribute = |config: &egl::Config, name| egl.get_config_attrib(display, *config, name).unwrap_or_default();
        configs.retain(|config| attribute(config, egl::RED_SIZE) == bits);
        // With some transparency, for the corners.
        let see_through = configs.iter().position(|config| attribute(config, egl::ALPHA_SIZE) > 0);
        configs.get(see_through.unwrap_or(0)).copied()
    }

    fn function<F: Copy>(&self, name: &str) -> F {
        let function = self.egl.get_proc_address(name).expect("a function of OpenGL 1");
        assert_eq!(size_of::<F>(), size_of_val(&function));
        // SAFETY: the callers below give the type that OpenGL documents for each name.
        unsafe { std::mem::transmute_copy(&function) }
    }

    fn renderer(&self) -> String {
        let get_string: extern "system" fn(u32) -> *const c_char = self.function("glGetString");
        // SAFETY: a static string of the driver, or null without a context.
        let name = get_string(GL_RENDERER);
        if name.is_null() { String::new() } else { unsafe { CStr::from_ptr(name) }.to_string_lossy().into_owned() }
    }

    fn read(&self, (width, height): Size) -> Vec<u16> {
        type ReadPixels = extern "system" fn(c_int, c_int, c_int, c_int, u32, u32, *mut c_void);
        let read_pixels: ReadPixels = self.function("glReadPixels");
        let line = width as usize;
        let mut packed = vec![0u32; line * height as usize];
        read_pixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_INT_2_10_10_10_REV, packed.as_mut_ptr().cast());
        // OpenGL starts at the bottom.
        packed
            .chunks_exact(line)
            .rev()
            .flatten()
            .flat_map(|pixel| [0, 10, 20].map(|shift| (pixel >> shift & 0x3ff) as u16))
            .collect()
    }
}

fn parameter<T>(kind: sys::mpv_render_param_type, data: *mut T) -> sys::mpv_render_param {
    sys::mpv_render_param { type_: kind, data: data.cast() }
}

/// The clock that KWin uses for the presentation times, in ns.
fn monotonic() -> i64 {
    let mut now = libc::timespec { tv_sec: 0, tv_nsec: 0 };
    // SAFETY: it only writes the structure.
    unsafe { libc::clock_gettime(libc::CLOCK_MONOTONIC, &mut now) };
    now.tv_sec * 1_000_000_000 + now.tv_nsec
}

unsafe extern "C" fn get_proc_address(_: *mut c_void, name: *const c_char) -> *mut c_void {
    // SAFETY: mpv gives the name of a function.
    let name: CString = unsafe { CStr::from_ptr(name) }.to_owned();
    let egl = egl::Instance::new(egl::Static);
    name.to_str()
        .ok()
        .and_then(|name| egl.get_proc_address(name))
        .map_or(null_mut(), |function| function as *mut c_void)
}

unsafe extern "C" fn frame_ready(shared: *mut c_void) {
    // SAFETY: what set_up gave, alive for as long as the context.
    let shared = unsafe { &*shared.cast::<Shared>() };
    shared.frame.store(true, Ordering::Release);
    shared.wake();
}

impl Dispatch<WpPresentationFeedback, Commit> for State {
    fn event(
        state: &mut Self,
        _: &WpPresentationFeedback,
        event: wp_presentation_feedback::Event,
        commit: &Commit,
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        use wp_presentation_feedback::Event;
        if matches!(event, Event::SyncOutput { .. }) {
            return;
        }
        // If it was discarded there is another one behind, that still counts.
        state.queued -= 1;
        state.ask_for_more();
        let mut clock = lock(&state.shared.clock);
        match event {
            Event::Presented { tv_sec_hi, tv_sec_lo, tv_nsec, refresh, flags, .. } => {
                let time = ((i64::from(tv_sec_hi) << 32) + i64::from(tv_sec_lo)) * 1_000_000_000 + i64::from(tv_nsec);
                clock.told(monotonic() - time);
                let direct = matches!(flags, WEnum::Value(flags) if flags.contains(Kind::ZeroCopy));
                if commit.from_player {
                    clock.presented(time, refresh.into(), commit.repeat, direct);
                }
                let rate = if refresh > 0 { 1e9 / f64::from(refresh) } else { 0.0 };
                if rate > 0.0 && (rate - state.refresh_rate).abs() > 0.001 {
                    state.refresh_rate = rate;
                    state.new_rate = Some(rate);
                }
            }
            Event::Discarded if commit.from_player => clock.discarded(),
            _ => {}
        }
    }
}

impl Dispatch<WlSurface, ()> for State {
    fn event(state: &mut Self, _: &WlSurface, event: wl_surface::Event, _: &(), _: &Connection, _: &QueueHandle<Self>) {
        // It comes once for each object that the program has for the screen, and Qt has its own.
        if let wl_surface::Event::Enter { output } = event
            && state.outputs.contains_key(&output.id())
        {
            state.output = Some(output.id());
            state.entered = true;
        }
    }
}

impl Dispatch<WlOutput, ()> for State {
    fn event(
        state: &mut Self,
        output: &WlOutput,
        event: wl_output::Event,
        _: &(),
        _: &Connection,
        _: &QueueHandle<Self>,
    ) {
        use wl_output::{Event, Mode, Transform};
        let screen = state.outputs.entry(output.id()).or_default();
        match event {
            Event::Mode { flags: WEnum::Value(flags), width, height, .. } if flags.contains(Mode::Current) => {
                screen.mode = (width, height);
                state.entered = true;
            }
            Event::Name { name } => {
                screen.name = name;
                state.entered = true;
            }
            Event::Geometry { transform: WEnum::Value(transform), .. } => {
                screen.on_its_side = matches!(
                    transform,
                    Transform::_90 | Transform::_270 | Transform::Flipped90 | Transform::Flipped270
                );
            }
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

delegate_noop!(State: WlCompositor);
delegate_noop!(State: WlSubcompositor);
delegate_noop!(State: WlSubsurface);
delegate_noop!(State: WlRegion);
delegate_noop!(State: WpViewporter);
delegate_noop!(State: WpViewport);
delegate_noop!(State: WpContentTypeManagerV1);
delegate_noop!(State: WpContentTypeV1);
delegate_noop!(State: WpFifoManagerV1);
delegate_noop!(State: WpFifoV1);
delegate_noop!(State: ignore WpPresentation);

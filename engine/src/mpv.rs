// SPDX-License-Identifier: GPL-3.0-or-later
//! The little of libmpv that is needed, with owned strings and without raw pointers.

use std::{
    ffi::{CStr, CString, c_char, c_int},
    fmt,
    ptr::null_mut,
};

#[allow(non_camel_case_types, non_upper_case_globals, non_snake_case, dead_code, unused_imports)]
#[allow(clippy::all)]
pub mod sys {
    include!(concat!(env!("OUT_DIR"), "/mpv.rs"));
}

pub struct Error(c_int);

impl fmt::Display for Error {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        // SAFETY: always gives a static string, also for unknown codes.
        f.write_str(&unsafe { CStr::from_ptr(sys::mpv_error_string(self.0)) }.to_string_lossy())
    }
}

pub(crate) fn check(code: c_int) -> Result<(), Error> {
    if code < 0 { Err(Error(code)) } else { Ok(()) }
}

/// Text that comes from outside may have a zero in the middle; it is cut there.
fn text(value: &str) -> CString {
    CString::new(value.split('\0').next().unwrap_or_default()).unwrap()
}

pub enum Event {
    None,
    Shutdown,
    StartFile,
    EndFile {
        error: Option<String>,
    },
    VideoReconfig,
    PlaybackRestart,
    /// `None` when the property has no value now.
    Property {
        name: String,
        value: Option<String>,
    },
}

/// One player. All of the client API can be used from any thread.
pub struct Mpv(*mut sys::mpv_handle);

unsafe impl Send for Mpv {}
unsafe impl Sync for Mpv {}

impl Mpv {
    pub fn new() -> Option<Self> {
        // SAFETY: no conditions. It gives null without memory or with a locale other than C for numbers.
        let handle = unsafe { sys::mpv_create() };
        (!handle.is_null()).then_some(Self(handle))
    }

    pub fn raw(&self) -> *mut sys::mpv_handle {
        self.0
    }

    pub fn initialize(&self) -> Result<(), Error> {
        check(unsafe { sys::mpv_initialize(self.0) })
    }

    /// Also for the options, before and after `initialize`.
    pub fn set(&self, name: &str, value: &str) -> Result<(), Error> {
        let (name, value) = (text(name), text(value));
        check(unsafe { sys::mpv_set_property_string(self.0, name.as_ptr(), value.as_ptr()) })
    }

    pub fn get(&self, name: &str) -> Option<String> {
        let name = text(name);
        // SAFETY: what it gives is ours until mpv_free, and may be null.
        unsafe {
            let value = sys::mpv_get_property_string(self.0, name.as_ptr());
            if value.is_null() {
                return None;
            }
            let copy = CStr::from_ptr(value).to_string_lossy().into_owned();
            sys::mpv_free(value.cast());
            Some(copy)
        }
    }

    pub fn number(&self, name: &str) -> Option<f64> {
        self.get(name)?.parse().ok()
    }

    pub fn command(&self, arguments: &[&str]) -> Result<(), Error> {
        let arguments: Vec<_> = arguments.iter().map(|argument| text(argument)).collect();
        let mut pointers: Vec<*const c_char> = arguments.iter().map(|argument| argument.as_ptr()).collect();
        pointers.push(null_mut());
        check(unsafe { sys::mpv_command(self.0, pointers.as_mut_ptr()) })
    }

    pub fn observe(&self, name: &str) -> Result<(), Error> {
        let name = text(name);
        check(unsafe { sys::mpv_observe_property(self.0, 0, name.as_ptr(), sys::MPV_FORMAT_STRING) })
    }

    /// Makes `wait` return in the thread that is in it.
    pub fn wake(&self) {
        unsafe { sys::mpv_wakeup(self.0) }
    }

    /// Only from one thread. `timeout` in seconds; negative, no limit.
    pub fn wait(&self, timeout: f64) -> Event {
        // SAFETY: the event and what hangs from it are valid until the next call, and all is copied here.
        unsafe {
            let event = &*sys::mpv_wait_event(self.0, timeout);
            match event.event_id {
                sys::MPV_EVENT_SHUTDOWN => Event::Shutdown,
                sys::MPV_EVENT_START_FILE => Event::StartFile,
                sys::MPV_EVENT_VIDEO_RECONFIG => Event::VideoReconfig,
                sys::MPV_EVENT_PLAYBACK_RESTART => Event::PlaybackRestart,
                sys::MPV_EVENT_END_FILE => {
                    let end = &*event.data.cast::<sys::mpv_event_end_file>();
                    let failed = end.reason == sys::MPV_END_FILE_REASON_ERROR;
                    Event::EndFile { error: failed.then(|| Error(end.error).to_string()) }
                }
                sys::MPV_EVENT_PROPERTY_CHANGE => {
                    let property = &*event.data.cast::<sys::mpv_event_property>();
                    let value = (property.format == sys::MPV_FORMAT_STRING)
                        .then(|| CStr::from_ptr(*property.data.cast::<*const c_char>()).to_string_lossy().into_owned());
                    Event::Property { name: CStr::from_ptr(property.name).to_string_lossy().into_owned(), value }
                }
                _ => Event::None,
            }
        }
    }
}

impl Drop for Mpv {
    fn drop(&mut self) {
        unsafe { sys::mpv_terminate_destroy(self.0) }
    }
}

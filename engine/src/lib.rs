// SPDX-License-Identifier: GPL-3.0-or-later
//! Everything of the player that is not its window. `include/engine.h` is what C++ sees.

// Of the functions for C, engine.h says what they need.
#![allow(clippy::missing_safety_doc)]

mod clock;
mod color;
mod mpv;
mod output;
mod player;
mod video;

use player::Player;
use std::{
    ffi::{CStr, CString, c_char, c_double, c_int, c_void},
    panic::{AssertUnwindSafe, catch_unwind},
    path::PathBuf,
    ptr::null_mut,
    time::Duration,
};
use video::Geometry;

type Tell = unsafe extern "C" fn(*mut c_void, *const c_char);

struct Listener(Tell, *mut c_void);

// SAFETY: engine.h warns that it is called from another thread.
unsafe impl Send for Listener {}

impl Listener {
    fn tell(&self, message: &str) {
        let message = CString::new(message).unwrap_or_default();
        // SAFETY: both come together from the same caller.
        unsafe { (self.0)(self.1, message.as_ptr()) }
    }
}

/// # Safety
/// A string that ends in zero.
unsafe fn string(text: *const c_char) -> String {
    unsafe { CStr::from_ptr(text) }.to_string_lossy().into_owned()
}

/// # Safety
/// An array of `count` strings.
unsafe fn strings(texts: *const *const c_char, count: usize) -> Vec<String> {
    (0..count).map(|i| unsafe { string(*texts.add(i)) }).collect()
}

/// A panic must not get into C++.
fn guard<T>(otherwise: T, work: impl FnOnce() -> T) -> T {
    catch_unwind(AssertUnwindSafe(work)).unwrap_or(otherwise)
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn engine_create(
    display: *mut c_void,
    parent: *mut c_void,
    options: *const *const c_char,
    count: usize,
    tell: Tell,
    data: *mut c_void,
) -> *mut Player {
    guard(null_mut(), || {
        let options: Vec<_> = unsafe { strings(options, count) }
            .into_iter()
            .map(|option| match option.split_once('=') {
                Some((name, value)) => (name.into(), value.into()),
                None => (option, "yes".into()),
            })
            .collect();
        let listener = Listener(tell, data);
        match unsafe { Player::new(display, parent, &options, move |message| listener.tell(&message.to_string())) } {
            Ok(player) => Box::into_raw(Box::new(player)),
            Err(error) => {
                eprintln!("mediaplayer: {error}");
                null_mut()
            }
        }
    })
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn engine_destroy(player: *mut Player) {
    if !player.is_null() {
        guard((), || drop(unsafe { Box::from_raw(player) }));
    }
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn engine_load(player: &Player, path: *const c_char) {
    guard((), || player.load(&unsafe { string(path) }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn engine_command(player: &Player, arguments: *const *const c_char, count: usize) {
    guard((), || {
        let arguments = unsafe { strings(arguments, count) };
        player.command(&arguments.iter().map(String::as_str).collect::<Vec<_>>());
    });
}

#[unsafe(no_mangle)]
pub extern "C" fn engine_resize(
    player: &Player,
    width: c_int,
    height: c_int,
    pixel_width: c_int,
    pixel_height: c_int,
    full_screen: bool,
) {
    guard((), || player.resize(Geometry { size: (width, height), pixels: (pixel_width, pixel_height), full_screen }));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn engine_place_below(player: &Player, sibling: *mut c_void) {
    guard((), || unsafe { player.place_below(sibling) });
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn engine_capture(player: &Player, path: *const c_char) {
    guard((), || player.capture(PathBuf::from(unsafe { string(path) })));
}

#[unsafe(no_mangle)]
pub unsafe extern "C" fn engine_measure(player: &Player, seconds: c_double, path: *const c_char) {
    guard((), || player.measure(Duration::from_secs_f64(seconds.max(0.1)), PathBuf::from(unsafe { string(path) })));
}

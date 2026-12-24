// SPDX-License-Identifier: GPL-3.0-or-later
//! mpv and its video, and the thread that directs them.

use crate::{
    director::Director,
    mpv::Mpv,
    request::Request,
    video::{Geometry, Notice, VideoSurface},
};
use serde_json::Value;
use std::{
    error::Error,
    ffi::c_void,
    sync::{Arc, mpsc},
    thread::JoinHandle,
};

pub enum Message {
    Video(Notice),
    Ask(Request),
    Quit,
}

pub struct Player {
    mpv: Arc<Mpv>,
    video: Arc<VideoSurface>,
    messages: mpsc::Sender<Message>,
    thread: Option<JoinHandle<()>>,
}

impl Player {
    /// `tell` gets what changes, as a JSON object, from a thread of the player.
    ///
    /// # Safety
    /// `display` and `parent` must be a live `wl_display` and `wl_surface`, and outlive the player.
    pub unsafe fn new(
        display: *mut c_void,
        parent: *mut c_void,
        options: &[(String, String)],
        tell: impl Fn(&Value) + Send + 'static,
    ) -> Result<Self, Box<dyn Error>> {
        let mpv = Arc::new(Mpv::new().ok_or("mpv does not start")?);
        let started = Director::set_up(&mpv, options)?;

        let (messages, received) = mpsc::channel();
        let notify = {
            let (mpv, messages) = (mpv.clone(), messages.clone());
            move |notice| {
                let _ = messages.send(Message::Video(notice));
                mpv.wake();
            }
        };
        // SAFETY: promised by the caller.
        let video = Arc::new(unsafe { VideoSurface::new(display, parent, mpv.clone(), notify)? });
        let director = Director::new(mpv.clone(), video.clone(), started, Box::new(tell));
        let thread = std::thread::Builder::new().name("player".into()).spawn(move || director.run(&received))?;
        Ok(Self { mpv, video, messages, thread: Some(thread) })
    }

    fn send(&self, message: Message) {
        let _ = self.messages.send(message);
        self.mpv.wake();
    }

    pub fn ask(&self, request: &str) {
        match serde_json::from_str(request) {
            Ok(request) => self.send(Message::Ask(request)),
            Err(error) => eprintln!("mediaplayer: {request}: {error}"),
        }
    }

    pub fn resize(&self, geometry: Geometry) {
        self.video.resize(geometry);
    }

    /// # Safety
    /// As in `VideoSurface::place_below`.
    pub unsafe fn place_below(&self, sibling: *mut c_void) {
        unsafe { self.video.place_below(sibling) }
    }
}

impl Drop for Player {
    fn drop(&mut self) {
        self.send(Message::Quit);
        if let Some(thread) = self.thread.take() {
            let _ = thread.join();
        }
        // The video, now without other owners, goes before mpv: it is what draws for it.
    }
}

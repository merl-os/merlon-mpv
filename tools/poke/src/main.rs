// SPDX-License-Identifier: GPL-3.0-or-later
//! Uses the program as a person would, through KWin. Only for `sandbox.sh`: it has a session of its own.
//!
//!     poke move 640 360 click key ctrl+o type hello wheel -1 drag 700 400 wait 500 shot /tmp/out/a.png
//!
//! `poke backdrop` is the desktop that is seen behind. The positions are in the coordinates of the screen, and the waits in ms.

mod backdrop;
mod idle;

use std::{process::Command, thread::sleep, time::Duration};
use wayland_client::{
    Connection, EventQueue, delegate_noop,
    globals::{GlobalListContents, registry_queue_init},
    protocol::{wl_pointer::Axis, wl_registry},
};
use wayland_protocols_plasma::fake_input::client::org_kde_kwin_fake_input::OrgKdeKwinFakeInput;

struct Nothing;

impl wayland_client::Dispatch<wl_registry::WlRegistry, GlobalListContents> for Nothing {
    fn event(
        _: &mut Self,
        _: &wl_registry::WlRegistry,
        _: wl_registry::Event,
        _: &GlobalListContents,
        _: &Connection,
        _: &wayland_client::QueueHandle<Self>,
    ) {
    }
}
delegate_noop!(Nothing: ignore OrgKdeKwinFakeInput);

const LEFT: u32 = 0x110;

/// Those of linux/input-event-codes.h, which are of an American keyboard.
fn code(key: &str) -> u32 {
    #[rustfmt::skip]
    let named = [
        ("esc", 1), ("minus", 12), ("equal", 13), ("backspace", 14), ("tab", 15), ("enter", 28), ("ctrl", 29),
        ("shift", 42), ("alt", 56), ("space", 57), (" ", 57), ("f1", 59), ("f2", 60), ("f5", 63), ("f11", 87),
        ("home", 102), ("up", 103), ("pageup", 104), ("left", 105), ("right", 106), ("end", 107), ("down", 108),
        ("pagedown", 109), ("delete", 111), (".", 52), (",", 51), ("/", 53), (";", 39), ("[", 26), ("]", 27),
        ("menu", 127),
    ];
    if let Some((_, code)) = named.iter().find(|(name, _)| *name == key) {
        return *code;
    }
    let rows = [("1234567890", 2), ("qwertyuiop", 16), ("asdfghjkl", 30), ("zxcvbnm", 44)];
    rows.iter().find_map(|(row, first)| Some(first + row.find(key)? as u32)).unwrap_or_else(|| panic!("{key}?"))
}

struct Hands {
    input: OrgKdeKwinFakeInput,
    queue: EventQueue<Nothing>,
}

impl Hands {
    fn wait(&mut self, ms: u64) {
        self.queue.roundtrip(&mut Nothing).unwrap();
        sleep(Duration::from_millis(ms));
    }

    fn button(&mut self, button: u32, down: bool) {
        self.input.button(button, down.into());
        self.wait(20);
    }

    fn click(&mut self, button: u32) {
        self.button(button, true);
        self.button(button, false);
    }

    fn keys(&mut self, keys: &str) {
        let codes: Vec<_> = keys.split('+').map(code).collect();
        for code in &codes {
            self.input.keyboard_key(*code, 1);
        }
        self.wait(20);
        for code in codes.iter().rev() {
            self.input.keyboard_key(*code, 0);
        }
        self.wait(20);
    }
}

fn main() {
    let connection = Connection::connect_to_env().expect("a Wayland session");
    let (globals, queue) = registry_queue_init::<Nothing>(&connection).unwrap();
    let input: OrgKdeKwinFakeInput = globals.bind(&queue.handle(), 4..=4, ()).expect("KWin lets it");
    input.authenticate("poke".into(), "tests".into());
    let mut hands = Hands { input, queue };
    let mut arguments = std::env::args().skip(1);
    if std::env::args().nth(1).as_deref() == Some("backdrop") {
        backdrop::show(&connection);
    }
    let mut place = (0.0, 0.0);
    while let Some(action) = arguments.next() {
        let mut next = || arguments.next().expect("something after it");
        match action.as_str() {
            "move" => {
                place = (next().parse().unwrap(), next().parse().unwrap());
                // In two steps: the first one may only be to come in.
                hands.input.pointer_motion_absolute(place.0 - 1.0, place.1);
                hands.wait(20);
                hands.input.pointer_motion_absolute(place.0, place.1);
                hands.wait(20);
            }
            "drag" => {
                let to: (f64, f64) = (next().parse().unwrap(), next().parse().unwrap());
                hands.button(LEFT, true);
                for step in 1..=20 {
                    let part = f64::from(step) / 20.0;
                    let at = (place.0 + (to.0 - place.0) * part, place.1 + (to.1 - place.1) * part);
                    hands.input.pointer_motion_absolute(at.0, at.1);
                    hands.wait(10);
                }
                hands.button(LEFT, false);
                place = to;
            }
            "press" => hands.button(LEFT, true),
            "release" => hands.button(LEFT, false),
            "click" => hands.click(LEFT),
            "right" => hands.click(0x111),
            "double" => {
                hands.click(LEFT);
                hands.wait(60);
                hands.click(LEFT);
            }
            "wheel" => {
                hands.input.axis(Axis::VerticalScroll as u32, next().parse::<f64>().unwrap() * 15.0);
                hands.wait(20);
            }
            "key" => hands.keys(&next()),
            "type" => next().chars().for_each(|letter| match letter {
                ':' => hands.keys("shift+;"),
                letter => hands.keys(&letter.to_string()),
            }),
            "wait" => hands.wait(next().parse().unwrap()),
            "shot" => {
                let status = Command::new("spectacle").args(["-b", "-n", "-f", "-o", &next()]).status();
                assert!(status.is_ok_and(|status| status.success()));
            }
            // Says if the screen would go off after this long.
            "idle" => idle::tell(&connection, next().parse().unwrap()),
            "run" => {
                Command::new("sh").args(["-c", &next()]).status().unwrap();
            }
            _ => panic!("{action}?"),
        }
    }
}

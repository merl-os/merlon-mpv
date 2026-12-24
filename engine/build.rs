// SPDX-License-Identifier: GPL-3.0-or-later

use std::{env, path::PathBuf};

fn main() {
    // 2.7 is the first libmpv that draws with gpu-next for others.
    let mpv = pkg_config::Config::new().atleast_version("2.7").probe("mpv").expect("libmpv 2.7 or newer");
    let mut builder = bindgen::Builder::default()
        .header_contents("mpv.h", "#include <mpv/client.h>\n#include <mpv/render_gl.h>\n")
        .allowlist_item("mpv_.*|MPV_.*")
        .prepend_enum_name(false)
        .layout_tests(false)
        // They have examples in C, which would be taken for tests.
        .generate_comments(false);
    for path in &mpv.include_paths {
        builder = builder.clang_arg(format!("-I{}", path.display()));
    }
    let out = PathBuf::from(env::var_os("OUT_DIR").unwrap()).join("mpv.rs");
    builder.generate().expect("bindings of libmpv").write_to_file(out).unwrap();
    println!("cargo:rerun-if-changed=build.rs");
}

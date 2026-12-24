// SPDX-License-Identifier: GPL-3.0-or-later
//! The round corners of a window: the compositor does not cut the film, so it comes with them already see-through.

use std::ffi::{CStr, c_char, c_int};

const GL_ZERO: u32 = 0;
const GL_TRIANGLES: u32 = 4;
const GL_SRC_ALPHA: u32 = 0x0302;
const GL_BLEND: u32 = 0x0BE2;
const GL_SCISSOR_TEST: u32 = 0x0C11;
const GL_FRAGMENT_SHADER: u32 = 0x8B30;
const GL_VERTEX_SHADER: u32 = 0x8B31;
const GL_LINK_STATUS: u32 = 0x8B82;
const GL_FRAMEBUFFER: u32 = 0x8D40;

const VERTEX: &CStr = c"#version 330 core
void main() {
    gl_Position = vec4(vec2(gl_VertexID & 1, gl_VertexID >> 1) * 4.0 - 1.0, 0.0, 1.0);
}";
/// How much of each pixel is inside. What there was is multiplied by it, colour and alpha.
const FRAGMENT: &CStr = c"#version 330 core
uniform vec3 shape; // width, height and radius
out vec4 inside;
void main() {
    vec2 corner = max(abs(gl_FragCoord.xy - shape.xy * 0.5) - (shape.xy * 0.5 - shape.z), 0.0);
    inside = vec4(clamp(shape.z - length(corner) + 0.5, 0.0, 1.0));
}";

macro_rules! functions {
    ($($field:ident = $name:literal: fn($($argument:ty),*) $(-> $result:ty)?;)*) => {
        struct Gl { $($field: extern "system" fn($($argument),*) $(-> $result)?),* }
        impl Gl {
            #[allow(clippy::missing_transmute_annotations)]
            fn load(get: &dyn Fn(&str) -> Option<extern "system" fn()>) -> Option<Self> {
                // SAFETY: the types are those that OpenGL documents for each name.
                Some(Self { $($field: unsafe { std::mem::transmute::<extern "system" fn(), _>(get($name)?) }),* })
            }
        }
    };
}

functions! {
    create_shader = "glCreateShader": fn(u32) -> u32;
    shader_source = "glShaderSource": fn(u32, c_int, *const *const c_char, *const c_int);
    compile_shader = "glCompileShader": fn(u32);
    delete_shader = "glDeleteShader": fn(u32);
    create_program = "glCreateProgram": fn() -> u32;
    attach_shader = "glAttachShader": fn(u32, u32);
    link_program = "glLinkProgram": fn(u32);
    get_program = "glGetProgramiv": fn(u32, u32, *mut c_int);
    use_program = "glUseProgram": fn(u32);
    uniform_location = "glGetUniformLocation": fn(u32, *const c_char) -> c_int;
    uniform = "glUniform3f": fn(c_int, f32, f32, f32);
    create_arrays = "glGenVertexArrays": fn(c_int, *mut u32);
    bind_array = "glBindVertexArray": fn(u32);
    bind_framebuffer = "glBindFramebuffer": fn(u32, u32);
    viewport = "glViewport": fn(c_int, c_int, c_int, c_int);
    scissor = "glScissor": fn(c_int, c_int, c_int, c_int);
    enable = "glEnable": fn(u32);
    disable = "glDisable": fn(u32);
    blend = "glBlendFunc": fn(u32, u32);
    draw = "glDrawArrays": fn(u32, c_int, c_int);
}

pub struct Corners {
    gl: Gl,
    program: u32,
    shape: c_int,
    array: u32,
}

impl Corners {
    /// With the context current, that has to outlive it. `None` if it cannot be: then they are square.
    pub fn new(get: &dyn Fn(&str) -> Option<extern "system" fn()>) -> Option<Self> {
        let gl = Gl::load(get)?;
        let program = (gl.create_program)();
        for (kind, code) in [(GL_VERTEX_SHADER, VERTEX), (GL_FRAGMENT_SHADER, FRAGMENT)] {
            let shader = (gl.create_shader)(kind);
            (gl.shader_source)(shader, 1, &code.as_ptr(), std::ptr::null());
            (gl.compile_shader)(shader);
            (gl.attach_shader)(program, shader);
            (gl.delete_shader)(shader);
        }
        (gl.link_program)(program);
        let (mut linked, mut array) = (0, 0);
        (gl.get_program)(program, GL_LINK_STATUS, &mut linked);
        (gl.create_arrays)(1, &mut array);
        let shape = (gl.uniform_location)(program, c"shape".as_ptr());
        (linked != 0).then_some(Self { gl, program, shape, array })
    }

    /// Over what has just been drawn. It leaves everything as mpv expects to find it.
    pub fn cut(&self, (width, height): (c_int, c_int), radius: c_int) {
        let gl = &self.gl;
        (gl.bind_framebuffer)(GL_FRAMEBUFFER, 0);
        (gl.viewport)(0, 0, width, height);
        (gl.use_program)(self.program);
        (gl.uniform)(self.shape, width as f32, height as f32, radius as f32);
        (gl.bind_array)(self.array);
        (gl.enable)(GL_BLEND);
        (gl.blend)(GL_ZERO, GL_SRC_ALPHA);
        (gl.enable)(GL_SCISSOR_TEST);
        for x in [0, width - radius] {
            for y in [0, height - radius] {
                (gl.scissor)(x, y, radius, radius);
                (gl.draw)(GL_TRIANGLES, 0, 3);
            }
        }
        (gl.disable)(GL_SCISSOR_TEST);
        (gl.disable)(GL_BLEND);
        (gl.bind_array)(0);
        (gl.use_program)(0);
    }
}

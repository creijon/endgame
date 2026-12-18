// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// ShaderDTS as VU1 and the GS will draw it ([t006]): (Diffuse * Texture) + Specular.
// - lit at the vertices, interpolated across the triangle
// - one directional light and an ambient colour, from the project's shader globals
// - colours are the GS's own numbers (0..1 for 0..255), not linear light
// EgMaterial.cs sets the uniforms. With parameters at zero it is the smaller shaders:
// - no texture: ShaderDS
// - specular_power 0: ShaderDT
// - both: ShaderD

shader_type spatial;
render_mode unshaded, cull_back;

global uniform vec3 eg_to_light;      // towards the light, world space, any length
global uniform vec4 eg_light_color;   // added in full where the surface faces the light
global uniform vec4 eg_ambient_color; // what a vertex turned away from the light gets

uniform sampler2D tex : filter_linear, repeat_enable, hint_default_white;
uniform bool textured = false;
uniform vec3 diffuse = vec3(1.0);
uniform float specular_power = 0.0;  // P: 0 for none, 1..255
uniform float fresnel_falloff = 0.0; // F: 0..1

const float ONE_BITS = 1065353216.0; // the bits of 1.0f, read as an integer
const float GATE = 8.0;              // as s04: no highlight where the light does not reach
const float TWICE = 255.0 / 128.0;   // the brightest vertex colour under a texture

varying vec3 vertex_rgb; // textured: 1.0 is the GS's 0x80. Untextured: 1.0 is 0xff
varying float vertex_a;  // the highlight, 1.0 is 0xff

// (R.L)^P * (N.V)^F by VU1's float-bits trick, both inputs in 0..1:
// 1. ITOF0: read each float's bits as an integer
// 2. bits(S) = P * bits(R.L) + F * bits(N.V) + (1 - P - F) * bits(1.0)
// 3. hold the sum at 0 or above
// 4. FTOI0: read the integer back as a float
float specular(
        float r_dot_l,
        float n_dot_v) {
    float sum = specular_power * float(floatBitsToInt(r_dot_l))
            + fresnel_falloff * float(floatBitsToInt(n_dot_v))
            + (1.0 - specular_power - fresnel_falloff) * ONE_BITS;
    return intBitsToFloat(int(max(sum, 0.0)));
}

// The display's curve undone: Godot applies it again to what a shader writes.
vec3 to_linear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c));
}

void vertex() 
{
    vec3 n = normalize(MODEL_NORMAL_MATRIX * NORMAL);
    vec3 l = normalize(eg_to_light);
    vec3 v = normalize(CAMERA_POSITION_WORLD - (MODEL_MATRIX * vec4(VERTEX, 1.0)).xyz);
    float n_dot_l = dot(n, l);
    float n_dot_v = dot(n, v);
    float r_dot_l = 2.0 * n_dot_v * n_dot_l - dot(v, l); // R = 2(N.V)N - V, never built

    float shine = 0.0;
    if (specular_power >= 1.0) {
        shine = specular(clamp(min(r_dot_l, GATE * n_dot_l), 0.0, 1.0), clamp(n_dot_v, 0.0, 1.0));
    }
    vec3 lit = diffuse * (eg_ambient_color.rgb + eg_light_color.rgb * max(n_dot_l, 0.0));

    // Textured: the GS adds the highlight after the texture. Untextured: VU1 adds it here.
    vertex_rgb = textured ? min(lit, vec3(TWICE)) : min(lit + shine, vec3(1.0));
    vertex_a = textured ? shine : 0.0;
}

void fragment()
{
    vec3 c = vertex_rgb;
    if (textured)
	{
        // The GS's HIGHLIGHT texture function: (Ct * Cf >> 7) + Af, clamped at each step.
        c = min(texture(tex, UV).rgb * c, vec3(1.0));
        c = min(c + vertex_a, vec3(1.0));
    }
    ALBEDO = to_linear(c);
}

// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// The GS blend lab's arithmetic (tickets/t008_lightmaps.md): up to four layers drawn one over the
// other into a simulated GS frame buffer, each with the GS's texture function and its blend
//
//     Cv = ((A - B) * C >> 7) + D        A, B, D: Cs, Cd or 0; C: As, Ad or FIX
//
// in 8-bit integers, as the GS User's Manual gives them. The picture is compared with what a
// colour-by-colour multiply of the two textures would give, which the GS cannot do.
//
// GsBlendLab.cs sets every uniform. A layer's four ivec4s:
//     lN_src    (enabled, source, stored colour, stored alpha)
//     lN_tfx    (texture function, alpha scale, ABE, FIX)
//     lN_blend  (A, B, C, D)
//     lN_mask   (write R, write G, write B, write A)       what FBMSK leaves writable
//     lN_vtx    (R, G, B, A of the vertex colour; 0x80 is 1.0)

shader_type canvas_item;
render_mode unshaded;

uniform sampler2D base_tex : repeat_enable, filter_linear;
uniform sampler2D light_tex : repeat_enable, filter_linear;
uniform vec2 base_tile = vec2(1.0);
uniform vec2 light_tile = vec2(1.0);
uniform bool base_nearest = false;
uniform bool light_nearest = false;
uniform vec3 base_mean = vec3(0.5); // the base texture's average colour

uniform int fb_format = 0;      // 0 PSMCT32, 1 PSMCT24, 2 PSMCT16
uniform bool colclamp = true;   // COLCLAMP: clamp to 0..255, or keep the low eight bits
uniform bool dthe = false;      // dither into a 16-bit frame buffer
uniform ivec4 clear_rgba = ivec4(0);

uniform int view_mode = 0;      // 0 result, 1 multiply, 2 difference, 3 signed, 4 alpha, 5 split
uniform float diff_gain = 4.0;
uniform float ref_gain = 1.0;   // the reference is base x light x this
uniform float split = 0.5;

uniform ivec4 l0_src = ivec4(0);
uniform ivec4 l0_tfx = ivec4(0);
uniform ivec4 l0_blend = ivec4(0);
uniform ivec4 l0_mask = ivec4(1);
uniform ivec4 l0_vtx = ivec4(128);
uniform ivec4 l1_src = ivec4(0);
uniform ivec4 l1_tfx = ivec4(0);
uniform ivec4 l1_blend = ivec4(0);
uniform ivec4 l1_mask = ivec4(1);
uniform ivec4 l1_vtx = ivec4(128);
uniform ivec4 l2_src = ivec4(0);
uniform ivec4 l2_tfx = ivec4(0);
uniform ivec4 l2_blend = ivec4(0);
uniform ivec4 l2_mask = ivec4(1);
uniform ivec4 l2_vtx = ivec4(128);
uniform ivec4 l3_src = ivec4(0);
uniform ivec4 l3_tfx = ivec4(0);
uniform ivec4 l3_blend = ivec4(0);
uniform ivec4 l3_mask = ivec4(1);
uniform ivec4 l3_vtx = ivec4(128);

const vec3 LUMA = vec3(0.299, 0.587, 0.114);

// A dither matrix in common use (DIMX): signed, added to the 8-bit colour before the low three
// bits are dropped.
const int DIMX[16] = int[16](-4, 2, -3, 3, 0, -2, 1, -1, -3, 3, -4, 2, 1, -1, 0, -2);

vec4 base_texel(vec2 uv)
{
    uv *= base_tile;
    if (base_nearest)
    {
        ivec2 size = textureSize(base_tex, 0);
        return texelFetch(base_tex, ivec2(floor(fract(uv) * vec2(size))), 0);
    }
    return texture(base_tex, uv);
}

vec4 light_texel(vec2 uv)
{
    uv *= light_tile;
    if (light_nearest)
    {
        ivec2 size = textureSize(light_tex, 0);
        return texelFetch(light_tex, ivec2(floor(fract(uv) * vec2(size))), 0);
    }
    return texture(light_tex, uv);
}

int to8(float v)
{
    return int(clamp(floor(v * 255.0 + 0.5), 0.0, 255.0));
}

ivec3 to8v(vec3 v)
{
    return ivec3(to8(v.r), to8(v.g), to8(v.b));
}

// The weight of the Criterion patent (US 7,230,619): between the smallest and the largest of the
// three channels, nearer the ones that carry the luminance.
float sigma(vec3 b)
{
    float d = dot(LUMA, b);
    return d > 0.0 ? dot(LUMA, b * b) / d : 0.0;
}

// What a layer's primitive sends to the blender: Cs and As, after the texture function.
void source(ivec4 src, ivec4 tfx, ivec4 vtx, vec2 uv, out ivec3 cs, out int a_s)
{
    if (src.y == 2) // no texture: the vertex colour alone
    {
        cs = vtx.rgb;
        a_s = vtx.a;
        return;
    }

    // The texel as the file has it, and then as the texture on the PS2 would store it: the
    // preprocessing a method asks for is done here.
    vec4 base = base_texel(uv);
    vec4 own = src.y == 0 ? base : light_texel(uv);
    float lum = dot(LUMA, own.rgb);

    vec3 stored = own.rgb;
    if (src.z == 1) stored = vec3(1.0) - own.rgb;                // a darkmap
    else if (src.z == 2) stored = vec3(lum);
    else if (src.z == 3) stored = vec3(1.0 - lum);
    else if (src.z == 4) stored = (vec3(1.0) - own.rgb) * base_mean;
    else if (src.z == 5) stored = (vec3(1.0) - own.rgb) * base.rgb;
    else if (src.z == 6) stored = own.rgb * 0.5;
    else if (src.z == 7) stored = vec3(1.0);
    else if (src.z == 8) stored = vec3(0.0);

    float value = 1.0;
    if (src.w == 2) value = sigma(own.rgb);
    else if (src.w == 3) value = max(own.r, max(own.g, own.b));
    else if (src.w == 4) value = lum;
    else if (src.w == 5) value = 1.0 - lum;
    else if (src.w == 6) value = own.r;
    else if (src.w == 7) value = own.g;
    else if (src.w == 8) value = own.b;
    else if (src.w == 9) value = 0.0;

    ivec3 ct = to8v(stored);
    int at = src.w == 0 ? to8(own.a) : clamp(int(floor(value * float(tfx.y) + 0.5)), 0, 255);

    // The texture function, with TCC = 1 (GS User's Manual, texture function).
    ivec3 cf = vtx.rgb;
    int af = vtx.a;
    if (tfx.x == 0) // MODULATE
    {
        cs = min((ct * cf) >> 7, ivec3(255));
        a_s = min((at * af) >> 7, 255);
    }
    else if (tfx.x == 1) // DECAL
    {
        cs = ct;
        a_s = at;
    }
    else // HIGHLIGHT and HIGHLIGHT2
    {
        cs = min(((ct * cf) >> 7) + ivec3(af), ivec3(255));
        a_s = tfx.x == 2 ? min(at + af, 255) : at;
    }
}

ivec3 pick(int which, ivec3 cs, ivec3 cd)
{
    return which == 0 ? cs : which == 1 ? cd : ivec3(0);
}

// A colour and an alpha into the frame buffer: dither, COLCLAMP, then the buffer's format. What is
// kept is what a later layer reads back as Cd and Ad.
ivec4 store(ivec4 fb, ivec3 c, int a, ivec4 mask, ivec2 pixel)
{
    if (fb_format == 2 && dthe)
        c += ivec3(DIMX[(pixel.y & 3) * 4 + (pixel.x & 3)]);
    c = colclamp ? clamp(c, ivec3(0), ivec3(255)) : c & ivec3(255);
    if (fb_format == 2)
    {
        c = c & ivec3(0xF8); // five bits a channel
        a = a & 0x80;        // and one of alpha, read back as 0 or 0x80
    }
    else if (fb_format == 1)
        a = 0x80;            // none of alpha: reads back as 0x80
    return ivec4(
        mask.r != 0 ? c.r : fb.r,
        mask.g != 0 ? c.g : fb.g,
        mask.b != 0 ? c.b : fb.b,
        mask.a != 0 ? a : fb.a);
}

void layer(inout ivec4 fb, ivec4 src, ivec4 tfx, ivec4 blend, ivec4 mask, ivec4 vtx, vec2 uv, ivec2 pixel)
{
    if (src.x == 0)
        return;
    ivec3 cs;
    int a_s;
    source(src, tfx, vtx, uv, cs, a_s);

    ivec3 cv = cs;
    if (tfx.z != 0) // ABE
    {
        ivec3 a = pick(blend.x, cs, fb.rgb);
        ivec3 b = pick(blend.y, cs, fb.rgb);
        ivec3 d = pick(blend.w, cs, fb.rgb);
        int c = blend.z == 0 ? a_s : blend.z == 1 ? fb.a : tfx.w;
        cv = (((a - b) * c) >> 7) + d;
    }
    fb = store(fb, cv, a_s, mask, pixel);
}

void fragment()
{
    ivec2 pixel = ivec2(FRAGCOORD.xy);

    ivec4 fb = store(ivec4(0), clear_rgba.rgb, clear_rgba.a, ivec4(1), pixel);
    layer(fb, l0_src, l0_tfx, l0_blend, l0_mask, l0_vtx, UV, pixel);
    layer(fb, l1_src, l1_tfx, l1_blend, l1_mask, l1_vtx, UV, pixel);
    layer(fb, l2_src, l2_tfx, l2_blend, l2_mask, l2_vtx, UV, pixel);
    layer(fb, l3_src, l3_tfx, l3_blend, l3_mask, l3_vtx, UV, pixel);

    vec3 result = vec3(fb.rgb) / 255.0;
    vec3 reference = clamp(base_texel(UV).rgb * light_texel(UV).rgb * ref_gain, 0.0, 1.0);
    vec3 difference = result - reference;

    vec3 shown = result;
    if (view_mode == 1)
        shown = reference;
    else if (view_mode == 2)
        shown = abs(difference) * diff_gain;
    else if (view_mode == 3) // too bright in red, too dark in blue
        shown = vec3(dot(max(difference, 0.0), vec3(1.0 / 3.0)), 0.0, dot(max(-difference, 0.0), vec3(1.0 / 3.0))) * diff_gain;
    else if (view_mode == 4)
        shown = vec3(float(fb.a) / 255.0);
    else if (view_mode == 5)
        shown = abs(UV.x - split) < 0.002 ? vec3(1.0, 1.0, 0.0) : UV.x < split ? result : reference;

    COLOR = vec4(shown, 1.0);
}

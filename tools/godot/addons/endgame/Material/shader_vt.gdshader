// Copyright (c) 2026 Jon Creighton
// SPDX-License-Identifier: AFL-3.0

// ShaderVT as the GS will draw it ([t006]): Vertex * Texture, unlit.
// - a vertex colour of 1.0 leaves the texture as it is (the GS's 0x80)
// - colours are the GS's own numbers (0..1 for 0..255), not linear light
// EgMaterial.cs sets the uniform. It is also the smaller shaders:
// - no texture: ShaderV
// - a mesh without vertex colours: ShaderT

shader_type spatial;
render_mode unshaded, cull_disabled;

uniform sampler2D tex : filter_linear, repeat_enable, hint_default_white;

// The display's curve undone: Godot applies it again to what a shader writes.
vec3 to_linear(vec3 c) {
    return mix(c / 12.92, pow((c + 0.055) / 1.055, vec3(2.4)), step(vec3(0.04045), c));
}

void fragment() {
    // The GS's MODULATE texture function: Ct * Cf >> 7, clamped.
    ALBEDO = to_linear(min(texture(tex, UV).rgb * COLOR.rgb, vec3(1.0)));
}

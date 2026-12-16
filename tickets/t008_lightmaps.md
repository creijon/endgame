[t008] Lightmaps

### Goal

A simple scene with prebaked lightmaps applied to the geometry.
See research_notes/PS2 lightmap blending techniques

### Status

### Related

### Claude

- **Blend lab** (2026-12-16): `tools/godot/labs/gs_blend/gs_blend_lab.tscn`, F6 in the Godot editor. For trying blend states before any PS2 code.
  - Why: user, 2026-12-16: Black probably did not use the RenderWare method below, it cost too much.
  - Outcome (user, 2026-12-16, after trying the lab): the sigma darkmap is the one to aim for.
  - Up to four layers, each one pass: source texture, how it is stored (darkmap, sigma in alpha, ...), texture function and vertex colour, ABE with A, B, C, D and FIX, FBMSK.
  - Frame buffer as PSMCT32, 24 or 16, COLCLAMP, dither. Views: result, true multiply, difference, split. The error against the multiply is measured.
  - 14 presets: the methods in the notes, and some with no source.
  - The arithmetic is a shader in 8-bit integers, exact against a separate Python model on 54 cases. Not checked against PCSX2 or a PS2.
  - Not modelled: alpha and destination alpha tests, FBA, PABE, CLUT and 16-bit textures, mipmaps, the patent's gamma step.
  - First numbers: mean error of 255 against the multiply, PSMCT32, brick texture, under white light / coloured light:
    - plain darkmap `Cd - Cs`: 22.5 / 24.7
    - sigma darkmap: 11.9 / 15.8
    - sigma darkmap reversed, `Cs - Cd x As`: the same, with no frame buffer alpha, so it holds in PSMCT16 (12.3 / 15.7 dithered)
    - monochrome lightmap as source alpha, `Cd x As`: 0.5 / 5.0, two passes, any frame buffer format
    - colour multiply in four passes with FBMSK: 0.5 / 0.5
- **Method** (user, 2026-12-16: the patent gives enough to go on): sigma-weighted darkmaps, Criterion patent US 7,230,619 B2, <https://patents.google.com/patent/US7230619B2/en>. RenderWare's PS2 lightmap pipeline is the same scheme.
  - Darkmap texel: `1 - light` for R, G and B; alpha 0.
  - Base texel alpha: sigma = `(0.299 R² + 0.587 G² + 0.114 B²) / (0.299 R + 0.587 G + 0.114 B)`, on every mip level; 0 for a black texel. The patent gamma-corrects the base texture first.
  - Pass 1: the base texture, drawn as usual, which leaves sigma in the frame buffer's alpha.
  - Pass 2: the darkmap, `frame = max(frame - sigma x darkmap, 0)`.
- **GS settings for pass 2**, from a researcher's disassembly of a RenderWare 3.5 PS2 library, not from documentation; they agree with the GS manual's bit layout:
  - `ALPHA` low byte 0x52: A = 0, B = Cs, C = Ad, D = Cd, so `Cd - Cs x Ad`.
  - `TEST` 0x51001: alpha test NEVER with AFAIL = FB_ONLY, so colour is written and Z is not; Z test GEQUAL.
  - The darkmap pass is drawn in GS context 2. The VU1 program has paired `XGKICK`s, read as both passes kicked from one transform; the VU1 code was not fully disassembled.
  - `COLCLAMP` = 1, so the subtraction stops at zero: this one is from the GS manual, not the disassembly.
- **Error against a true multiply** (patent, and the researchers' own derivation):
  - Exact for greys and for colours whose channels are each either 0 or the maximum.
  - Otherwise each channel is off by `(base - sigma) x (1 - light)`: saturated texels shift hue as they darken. The patent's example: base (0.2, 0.2, 0.8) under light (0.3, 0.7, 0.7) gives (0, 0.079, 0.679) where a multiply gives (0.06, 0.14, 0.56).
- **Frame buffers** (user, 2026-12-16): a 32-bit back buffer and a 16-bit front buffer.
  - Everything is drawn into the 32-bit buffer, which keeps sigma's 8 bits of alpha; the finished picture is copied into the 16-bit buffer, which is the one displayed. This replaces the Presenter's two 32-bit buffers and their flip.
  - Video memory at 640x512, in 8 KB pages of the 512: back 160, front 80, Z 160 as Z32 or Z24, leaving 112 pages, 0.875 MB. Today's three 32-bit buffers leave 32 pages, 0.25 MB.
  - A PSMZ16S Z buffer would take 80 pages and leave 1.5 MB. PSMCT32 pairs with Z32, Z24 and Z16S but not Z16 (`docs/notes/gs.md`, from the GS manual).
  - To work out: the copy (the back buffer drawn as a texture, in 32-pixel strips, with dithering), when in the frame it happens so the single front buffer does not tear, and whether the front is PSMCT16 or PSMCT16S.
- **Restrictions**:
  - Sigma needs 8 bits of frame buffer alpha: a 32-bit frame buffer. 16-bit has 1 bit and 24-bit none.
  - The base texture's alpha is taken by sigma, so it cannot carry transparency; RenderWare keeps alpha 0 texels as holes.
  - The second pass has to send exactly the same vertices: the GS has no Z test for equal.
- **Open**:
  - How sigma is scaled to the GS's 0x80 = 1.0 alpha; RenderWare stores `sigma x 251/255 + 4`, and what it does about the factor of two was not found.
  - Lightmap format and size: RenderWare recommends 8-bit palettised darkmaps; one 128x128 4-bit atlas is one 8 KB texture page.
  - Baking and the second UV set in Godot, and the `.etx` preprocessing step for sigma.
- **Not found**: how Black or Burnout lit their PS2 environments; any commercial figure for the cost of the second pass.
- Notes with sources: `research_notes/PS2 lightmap blending techniques/` (four files). The report that would join them was never written.

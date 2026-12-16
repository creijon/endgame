# PS2 GS blending hardware and lightmapping: register settings, pass orders, maths

Conventions used in these notes:

- "GS manual" = Sony *GS User's Manual* v6.0 (April 2002), read from the local copy `docs/manuals/GS_Users_Manual.pdf` (text in `docs/manuals/txt/GS_Users_Manual.layout.txt`); the link target is the public mirror the local copy was taken from. Section and page numbers are the manual's own.
- Local Sony/SCEE papers were read from `docs/papers/`; link targets are the public pages they were downloaded from.
- Anything under **Cited Findings** is stated by the linked source. Anything under **Inferences** is my own reasoning; items marked **Own derivation** are maths or register encodings I worked out from the manual's formulas and are stated by no source. Register encodings and the worked numbers were checked with a small integer model of the manual's formulas (texture function, blend, COLCLAMP).
- Colour symbols: Cs/As = source (post texture function) colour/alpha, Cd/Ad = frame-buffer colour/alpha, B = base texel, L = light (0..1), D = 1 - L (darkness).

## 1. Exact semantics of ALPHA, COLCLAMP, PABE, FBA, TEXA, TEST (ATE/DATE/DATM), TEX0.TFX/TCC and the 0x80 = 1.0 convention

### Takeaway
The GS blend is `Cv = (A - B) * C >> 7 + D` with A, B, D each one of {Cs, Cd, 0} and C one of {As, Ad, FIX}; 0x80 means 1.0 for alpha, for FIX and for the vertex colour in the texture function, so every multiply has a built-in 2x headroom. The only per-channel colour-by-colour multiply in the pipeline is the texture function (texel x Gouraud colour); the blender multiplies a colour only by one scalar.

### Cited Findings

Blend equation and ALPHA_1/ALPHA_2 (register 0x42/0x43):

- "The basic form of the blending function is as follows: Cv = (A-B)*C>>7 + D (Cv = Output Color Value) (A,B,D = Input Color Value) (C = Input Alpha Value)" — [GS manual, ALPHA_1/ALPHA_2 register page, p.100](https://github.com/ninjadynamics/PS2Docs)
- Field encodings: A bits 1:0, B bits 3:2, D bits 7:6, each `00 Cs` (source RGB), `01 Cd` (frame-buffer RGB), `10 0`, `11 Reserved`; C bits 5:4: `00 As` (source alpha), `01 Ad` (frame-buffer alpha), `10 FIX`, `11 Reserved`; FIX bits 39:32: "Fixed Alpha Value. Referred to when the value of C above is FIX. (The range is 0 - 255, and at the 128 position, 1.0 is indicated.)" — [GS manual, ALPHA_1/ALPHA_2 register page, p.100](https://github.com/ninjadynamics/PS2Docs)
- "Output Color = (A - B) * C + D. However, X * Y = (X x Y) >> 7"; selectable values A: Cs, Cd, 0; B: Cs, Cd, 0; C: As, Ad, FIX; D: Cs, Cd, 0 — [GS manual §3.8.1, p.69](https://github.com/ninjadynamics/PS2Docs)
- "When the Alpha value is 0x80, the multiplier to the source color becomes 1.0." Normal blending example: A=Cs, B=Cd, C=As, D=Cd, "Cs*As + Cd*(0x80 - As)" — [GS manual §3.8.1, p.69](https://github.com/ninjadynamics/PS2Docs)
- The manual's own table of other settings, headed "Additionally, various settings such as subtraction and brightness addition/decrease are possible": A=Cd, B=Cs, C=0x80, D=0 gives "Cd - Cs"; A=Cd, B=0, C=As, D=Cd gives "Cd*(0x80 + As)"; A=0, B=Cd, C=As, D=Cd gives "Cd*(0x80 - As)" — [GS manual §3.8.1, p.69](https://github.com/ninjadynamics/PS2Docs)
- Destination alpha by frame-buffer format: "In the RGBA16 mode, where Destination Alpha value is 1 bit only, Alpha is treated as 0 when A is 0 and as 0x80 when A is 1. In the RGB24 mode, Alpha is treated as 0x80." — [GS manual §3.8.1, p.69](https://github.com/ninjadynamics/PS2Docs)
- "The result of Alpha-blending is passed to the following Dithering processing as is, without being clamped." — [GS manual §3.8.1, p.69](https://github.com/ninjadynamics/PS2Docs)
- Blending acts on RGB only; alpha written to the frame buffer is the source alpha: "Calculation of RGB values is performed. With Alpha value A, the source Alpha value (As) is written in the frame buffer as is. However, when the FBA flag of the FBA register is set, a prescribed operation is performed." — [GS manual §3.8, p.69](https://github.com/ninjadynamics/PS2Docs)
- "Alpha-blending is set ON/OFF by the ABE flag of the PRIM or PRMODE register." (ABE is bit 6 of PRIM.) — [GS manual §3.8 p.69 and PRIM register page](https://github.com/ninjadynamics/PS2Docs)
- Third-party restatement: "Output = (((A - B) * C) >> 7) + D"; values 0 = source, 1 = framebuffer, 2 = 0 (A, B, D) or FIX (C); "Internally, alpha-blending treats each color component as 9-bit. The output is then clamped accordingly by COLCLAMP." — [ps2tek, GS Alpha Blending](https://israpps.github.io/ps2tek/PS2/GS/AlphaBlending.html). Note: this page lists FIX as bits "8-15"; the Sony manual says 39:32. Treat the manual as authoritative.
- Emulator reference implementation of the same arithmetic: `dc = A.sub16(B).mul16l(C).sra16<7>().add16(D); // (((A - B) * C) >> 7) + D, must use sra16 due to signed 16 bit values.` — [PCSX2 GSRendererHW.cpp (master, read 2026-12-16)](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/GS/Renderers/HW/GSRendererHW.cpp)

COLCLAMP (register 0x46):

- "Since the RGB value of a pixel occasionally exceeds the range of 0-255 after operations such as Alpha-blending, the result is stored with 9 bits for each RGB value. It is possible to select clamping to set this value within the range of 0-255, or to extract the lower 8 bits." — [GS manual §3.9.2, p.71](https://github.com/ninjadynamics/PS2Docs)
- Field CLAMP, bit 0: "0 MASK Lower 8 bits are enabled (wraps around.)"; "1 CLAMP Clamped in [0,255] range." — [GS manual, COLCLAMP register page, p.103](https://github.com/ninjadynamics/PS2Docs)
- "When COLCLAMP is 1, RGB components will be 0 if negative after alpha-blending or 0xFF if 0x100 or above. Otherwise, each color component will be ANDed with 0xFF." — [ps2tek, GS Alpha Blending](https://israpps.github.io/ps2tek/PS2/GS/AlphaBlending.html)
- PCSX2 applies it the same way: `if (COLCLAMP.CLAMP) dc = dc.clamp8(); // clamp(dc, 0, 255)` else `dc.sll16<8>().srl16<8>(); // Mask, lower 8 bits enabled per channel` — [PCSX2 GSRendererHW.cpp](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/GS/Renderers/HW/GSRendererHW.cpp)
- COLCLAMP is a single register, not per-context: the manual's list of two-context registers is XYOFFSET, TEX0, TEX1, TEX2, CLAMP, MIPTBP1, MIPTBP2, SCISSOR, ALPHA, TEST, FBA, FRAME, ZBUF (so COLCLAMP, PABE and TEXA are shared) — [GS manual, "The registers with two contexts are listed below", p.48](https://github.com/ninjadynamics/PS2Docs)
- A shipped technique that relies on wrap mode: "2.2 Disable color clamp ... 2.5 Enable color clamp" and "Note that all calculations are made using modulo by 256 on the GS with color clamping disabled." — [Mikkelsen, DOT3 Normal Mapping on the PS2, §3.1 and §3.3](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)

PABE (register 0x49):

- "When the PABE flag is 1, the value of MSB of the Source Alpha determines whether to perform Alpha-blending per pixel. Alpha-blending is ON when MSB is 1 and OFF when MSB is 0." — [GS manual §3.8.2, p.69](https://github.com/ninjadynamics/PS2Docs)

FBA_1/FBA_2 (register 0x4a/0x4b):

- "The OR of the fixed value set by this register and the most significant bit of the Alpha value of the pixel is written to the frame buffer." Field FBA bit 0: "RGBA32 Mode: A = As | (FBA<<7)"; "RGBA16 Mode: A = As | FBA&0x01" — [GS manual, FBA register page, p.106](https://github.com/ninjadynamics/PS2Docs)
- Purpose given: "It is possible to correct the pixel alpha value with the value previously set in the FBA register. This is done when reusing the image data in the frame buffer as a texture." — [GS manual §3.9.3, p.71](https://github.com/ninjadynamics/PS2Docs)

TEXA (register 0x3b):

- TA0 bits 7:0: "The 'As' value referred to when A field is 0 in RGBA16 format or when the format is RGB24"; AEM bit 15: "0 Processed normally even when R=G=B=0. 1 Treated as 'Transparent' (A=0) when R=G=B=0."; TA1 bits 39:32: "The 'As' value referred to when A field is 1 in RGBA16 format." — [GS manual, TEXA register page, p.129](https://github.com/ninjadynamics/PS2Docs)
- "When the TCC flag is RGBA and the texel format is TEX 24 or TEX16, the value set in the TEXA register is used as the Alpha value." — [GS manual §3.4.9, p.59](https://github.com/ninjadynamics/PS2Docs)

TEST_1/TEST_2 (register 0x47/0x48):

- ATE bit 0 (alpha test on/off); ATST bits 3:1: 000 NEVER, 001 ALWAYS, 010 LESS, 011 LEQUAL, 100 EQUAL, 101 GEQUAL, 110 GREATER, 111 NOTEQUAL (pixel A against AREF); AREF bits 11:4; AFAIL bits 13:12: "00 KEEP Neither frame buffer nor Z buffer is updated. 01 FB_ONLY Only frame buffer is updated. 10 ZB_ONLY Only Z buffer is updated. 11 RGB_ONLY Only frame-buffer RGB is updated."; DATE bit 14; DATM bit 15: "0 Pixels with destination alpha equal to 0 pass. 1 Pixels with destination alpha equal to 1 pass."; ZTE bit 16 ("Depth test OFF (not allowed)"); ZTST bits 18:17: 00 NEVER, 01 ALWAYS, 10 GEQUAL, 11 GREATER — [GS manual, TEST register page, p.124](https://github.com/ninjadynamics/PS2Docs)
- "RGB_ONLY is effective only when the color format is RGBA32. In other formats, operation is made with FB_ONLY." — [GS manual §3.7.2, p.67](https://github.com/ninjadynamics/PS2Docs)
- Destination alpha test is one bit: PSMCT32, "Pixels with bit 7 of A set to 0 pass" (DATM=0) / "set to 1 pass" (DATM=1); PSMCT16, the single A bit; PSMCT24, "Because the frame buffer does not have A value, all pixels pass regardless of the setting of DATE and DATM." — [GS manual §3.7.3, p.68](https://github.com/ninjadynamics/PS2Docs)
- The depth test has no EQUAL mode (only NEVER, ALWAYS, GEQUAL, GREATER) — [GS manual §3.7.4, p.68](https://github.com/ninjadynamics/PS2Docs)

TEX0.TFX (bits 36:35) and TCC (bit 34):

- TCC: "0 RGB; 1 RGBA (TEXA register value is At in RGB24/RGBA16)". TFX: "00 MODULATE, 01 DECAL, 10 HIGHLIGHT, 11 HIGHLIGHT2" — [GS manual, TEX0 register page, p.125](https://github.com/ninjadynamics/PS2Docs)
- Texture function table (t = texel, f = fragment/Gouraud colour, v = output):
  - MODULATE: Rv = Rt*Rf, Gv = Gt*Gf, Bv = Bt*Bf; Av = Af (TCC=RGB) or Av = At*Af (TCC=RGBA). "Adjusts the brightness of the texture color according to the fragment color. When the value of the fragment color is 0x80, the brightness of the output color is the same as that of the original texture."
  - DECAL: Rv = Rt, Gv = Gt, Bv = Bt; Av = Af (RGB) or Av = At (RGBA). "Outputs the texture color as is."
  - HIGHLIGHT: Rv = Rt*Rf + Af (same for G, B); Av = Af (RGB) or Av = At + Af (RGBA). "...adds a highlight in pure white based on the alpha value of the fragment color. Suitable for highlighting translucent polygons."
  - HIGHLIGHT2: Rv = Rt*Rf + Af; Av = Af (RGB) or Av = At (RGBA). "Similar to HIGHLIGHT, but stores the alpha value of the texture color. Suitable for highlighting opaque polygons."
  - "However, the operator * means A*B = (A x B) >> 7, and the calculation result is clamped between 0 and 0xff."
  — [GS manual §3.4.9, p.59](https://github.com/ninjadynamics/PS2Docs)
- Vertex alpha: RGBAQ.A is "Alpha value of vertex (0x80 = 1.0)" — [GS manual, RGBAQ register page, p.119](https://github.com/ninjadynamics/PS2Docs)
- Order of clamps: "On the GS clamping to 8 bit is performed once after the texture function operation and then clamping/wrapping is performed at the end of the blend mode operation." — [Mikkelsen §3.2](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- Passing texture alpha straight to frame-buffer alpha: "Set vertex alpha to 128 so the texture alpha ... may be passed to the frame buffer alpha (set TCC=RGBA and use MODULATE)." — [Mikkelsen §3.5](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- Sony's statement of the alpha range: "The GS alpha value range is between 0-255 with 1.0 represented by 128 so that the alpha channel can be used to over saturate the scene with values greater than 128." — [SCEE, Special Effects (Z-buffer fog) paper](https://lukasz.dk/playstation-2-programming/archive/)
- A developer's view of the same convention: the PS2's "idea of 'multiplying' two values together is actually (x * y) >> 7 — that is, the result is double the value you'd expect ... This 'feature' allows you to brighten things by up to 2 times during lighting (for mock specular effects), but actually throws one bit of accuracy each multiply." — [Matt Godbolt, Rendering in SWAT: PlayStation 2 (2010)](https://www.xania.org/201003/swat-ps2-renderer)

Frame-buffer write mask (needed by every multi-pass scheme below):

- FRAME.FBMSK bits 63:32: "0 The corresponding bit in the frame buffer is updated. 1 The corresponding bit in the frame buffer is not updated." — [GS manual, FRAME register page, p.110](https://github.com/ninjadynamics/PS2Docs)
- PSMCT32 pixel layout: R bits 7:0, G 15:8, B 23:16, A 31:24 — [GS manual §3.9.4, p.71](https://github.com/ninjadynamics/PS2Docs)

### Inferences

- **Own derivation, ALPHA register encodings** (value = A | B<<2 | C<<4 | D<<6 | FIX<<32, from the manual's bit layout):

  | Result | A | B | C | D | ALPHA low byte |
  |---|---|---|---|---|---|
  | Cs*As + Cd*(1 - As), normal blend | Cs (0) | Cd (1) | As (0) | Cd (1) | 0x44 |
  | Cd - Cs, the manual's subtract (FIX = 0x80) | Cd (1) | Cs (0) | FIX (2) | 0 (2) | 0xA1 |
  | Cd - Cs*FIX | 0 (2) | Cs (0) | FIX (2) | Cd (1) | 0x62 |
  | Cd - Cs*As | 0 (2) | Cs (0) | As (0) | Cd (1) | 0x42 |
  | Cd - Cs*Ad | 0 (2) | Cs (0) | Ad (1) | Cd (1) | 0x52 |
  | Cs - Cd*As | 0 (2) | Cd (1) | As (0) | Cs (0) | 0x06 |
  | Cd*As | Cd (1) | 0 (2) | As (0) | 0 (2) | 0x89 |
  | Cd*(1 - As), manual example | 0 (2) | Cd (1) | As (0) | Cd (1) | 0x46 |
  | Cd*(1 + As), manual example | Cd (1) | 0 (2) | As (0) | Cd (1) | 0x49 |
  | Cs*Ad | Cs (0) | 0 (2) | Ad (1) | 0 (2) | 0x98 |
  | Cd*Ad | Cd (1) | 0 (2) | Ad (1) | 0 (2) | 0x99 |
  | Cd*FIX | Cd (1) | 0 (2) | FIX (2) | 0 (2) | 0xA9 |
  | Cd + Cs*As, additive | Cs (0) | 0 (2) | As (0) | Cd (1) | 0x48 |
  | Cd + Cs*FIX, additive | Cs (0) | 0 (2) | FIX (2) | Cd (1) | 0x68 |

- The blender's C term is always a scalar (As, Ad or FIX), so the blender can scale a colour by one number per pixel but can never multiply Cd by Cs per channel. This is the structural reason a coloured lightmap cannot be multiplied in one pass.
- Because the texture function clamps to 0..0xFF before blending and the blend result is clamped (or wrapped) again afterwards, intermediate overbright values cannot survive between passes; anything above 1.0 in a pass is lost unless the stored values are pre-scaled.
- Because the depth test has no EQUAL, a second pass over the same surface must use GEQUAL with bit-identical vertices (the rasteriser then regenerates the same Z, which passes GEQUAL).
- FBA=1 forces bit 7 of every alpha written, i.e. alpha >= 0x80 (>= 1.0); it must be 0 in any pass that writes a lighting or weighting value into frame-buffer alpha.
- DATE/DATM gives only a 1-bit test (bit 7 of Ad in PSMCT32), so it works as a stencil-like mask, not as a graded light value; if Ad holds a light intensity on the 0x80 = 1.0 scale, bit 7 means "intensity >= 1.0".

### Gaps

- The manual does not say how the `>> 7` rounds when (A - B) is negative. PCSX2 uses an arithmetic shift (floor toward minus infinity); I found no hardware test report confirming that this matches the real GS.
- The manual says the blend result has "9 bits" per channel but does not describe the sign handling; ps2tek and PCSX2 both treat negative results as clamping to 0 under COLCLAMP=1, which I take as correct but could not check against hardware documentation.

## 2. Subtractive ("dark map") lightmapping: what is stored, which ALPHA setting, COLCLAMP, pass order

### Takeaway
The one fully documented production scheme is Criterion's RenderWare PS2 lightmap pipeline: the lightmap is inverted to a darkmap (D = 1 - L per channel), each base texture is preprocessed so its alpha channel holds a per-texel scalar weight sigma, the base texture is drawn first (leaving sigma in frame-buffer alpha), and the darkmap is then subtracted scaled by that alpha, with saturation at zero: `dst = max(B - sigma * D, 0)`. No source gives the GS register values; mapping the patent's equation onto the manual gives ALPHA A=0, B=Cs, C=Ad, D=Cd with COLCLAMP=1.

### Cited Findings

RenderWare Graphics PS2 lightmap toolkit (RtLtMap, "Sky" = PS2), documentation built 12 Feb 2004:

- "The proprietary two-pass algorithm used for lightmap rendering on PlayStation 2 (much more efficient than typical four-pass solutions for full-color lightmapping) has certain requirements and restrictions." — [RenderWare RtLtMap PlayStation 2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- "Firstly, lightmaps must be inverted to 'darkmaps', (see RtLtMapLightingSessionLightMapProcess and RtLtMapSkyLightMapMakeDarkMap)." — [RenderWare RtLtMap PlayStation 2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- "Secondly, base textures must be pre-processed ... This has the restriction that base textures may not contain alpha - the pre-processing stage overwrites the alpha channel. Material alpha will, however, give the expected result. A full 8 bits of alpha are required, by the pre-processing, in base textures, so 16-bit textures will be converted to a 32-bit texel format. Palettised textures are fully supported and alpha-masking will also work (i.e base texture texels whose alpha is zero will produces holes in the texture). Lightmap rendering performed with base textures which have not been pre-processed will tend to look 'dirty' or 'burned'." — [RenderWare RtLtMap PlayStation 2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- What the preprocess writes: the callback "is called for each span of a full color image, or for the CLUT in a palettised image, to compute the luminance and stores it in the alpha component of the texel." Default `RtLtMapSkyLumCalcSigmaCallBack`: "The luminance is calculated from the vector product of the RGB vector and the RGB co-efficient vector. This is the default callback used." Alternative `RtLtMapSkyLumCalcMaxCallBack`: "The luminance value is computed from the maximum of the RGB component." — [RenderWare RtLtMap PlayStation 2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- `RtLtMapSkyLumResetCallBack`: "At present, only the PlayStation 2 requires a luminance value to be present in the alpha channel of the base texture. If this base texture is used on other platform, background color leakage will occur ... This callback function resets the luminance value for each texels back to 255." — [RenderWare RtLtMap PlayStation 2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- Gamma: "It is necessary to account for the gamma of the display device when performing this pre-processing. Use RwImageSetGamma for this purpose." — [RenderWare RtLtMap PlayStation 2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- "Thirdly, only tristrip rendering is currently supported by the lightmap vector code pipelines." — [RenderWare RtLtMap PlayStation 2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- Recommended lightmap raster format on PS2: "rwRASTERTYPETEXTURE | rwRASTERFORMAT8888 | rwRASTERFORMATPAL8" (8-bit palettised with a 32-bit palette; other platforms use 888 or 565 with mipmaps). — [RenderWare RpLtMap docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rpltmap.html)
- "The supplied lightmap rendering pipelines will take into account dynamic vertex lighting correctly on all platforms (this will be added to the light in the lightmaps)." — [RenderWare RpLtMap docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rpltmap.html)

Criterion Software patent US 7,230,619 B2, "Use of sigma-weighted darkmaps for texture map processing" (inventor Jean-Christophe Leprevost; priority GB0223049.8, 4 Oct 2002; filed 10 Jan 2003; granted 12 Jun 2007). It never names the PlayStation 2; it describes "a game platform equipped with hardware to carry out scalar multiplication and vector subtraction of values in the frame buffer and darkmap values":

- The hardware constraint: "not all hardware platforms support vector-modulating multiplication to the frame buffer; some only support vector subtraction and scalar multiplication. In this case, the lightmap is inverted (to give what is known as a 'darkmap') and the inverted lightmap (darkmap) is subtracted from the rendered texture map values in the frame buffer, for example as suggested in the article 'Lightmapping' at http://www.delphi3d.net/articles/printarticle.php?article=lightmapping.htm." — [US7230619B2, Background](https://patents.google.com/patent/US7230619B2/en)
- The known defect of plain subtraction: "One problem, however, with the subtraction of darkmaps from textured images is that the resulting images often have undesirable visual properties, a particular one being that they may appear very dark." — [US7230619B2, Background](https://patents.google.com/patent/US7230619B2/en)
- Darkmap contents: lumels are normalised to 0..1 and "D_r = 1 - L_r (1), D_g = 1 - L_g (2), D_b = 1 - L_b (3), D_a = 0 (4)"; "darkmap generator 50 sets the value in the alpha channel of the darkmap element to be zero." — [US7230619B2, step S4-2](https://patents.google.com/patent/US7230619B2/en)
- Base texture preprocess, step 1, gamma: "B_r = T_r^(1/gamma)" (same for g, b), gamma being "the gamma-response of the display device". — [US7230619B2, step S4-4](https://patents.google.com/patent/US7230619B2/en)
- Base texture preprocess, step 2, weight stored in texel alpha: sigma = (W_r*B_r^2 + W_g*B_g^2 + W_b*B_b^2) / (W_r*B_r + W_g*B_g + W_b*B_b), with W_r = 0.299, W_g = 0.587, W_b = 0.114 (CIE 1931 luminance weights); "sigma is defined to be zero for any black texel." Claim 8 states the same formula (the Google Patents rendering of eq. (8) shows "W_g + B_g" in the denominator; claim 8 confirms it is a product). — [US7230619B2, step S4-6, eq. (8)-(11), claim 8](https://patents.google.com/patent/US7230619B2/en)
- Pass 1: the polygon is rendered "with texture data applied ... in a conventional way ... using a Z-buffer algorithm", after which "pixel values comprising rendered texture map values are stored in frame buffer 106, together with a respective texel weighting value for each pixel, which is stored as an alpha value in the corresponding alpha channel for the pixel." — [US7230619B2, steps S5-2/S5-4](https://patents.google.com/patent/US7230619B2/en)
- Pass 2: "the texel weighting value for the pixel is read from the alpha channel, the respective R, G and B values of the corresponding darkmap element for the pixel are multiplied by the texel weighting value, and the resulting weighted R, G and B values are subtracted from the pixel R, G and B values previously stored in the frame buffer". — [US7230619B2, step S5-6](https://patents.google.com/patent/US7230619B2/en)
- Resulting equation: "DST_col <- B_col (-) [sigma x DARKMAP_col] (15)", where (-) "denotes saturating vector subtraction, such that [X_r, X_g, X_b] (-) [Y_r, Y_g, Y_b] = [max(X_r - Y_r, 0), max(X_g - Y_g, 0), max(X_b - Y_b, 0)]". — [US7230619B2, eq. (15)](https://patents.google.com/patent/US7230619B2/en)
- Order of work is per polygon, base then darkmap, repeated: "steps S5-2 to S5-8 are repeated until all polygons have been rendered". — [US7230619B2, step S5-8](https://patents.google.com/patent/US7230619B2/en)

GS-side facts that the mapping below relies on:

- The manual lists subtraction as a supported blend: A=Cd, B=Cs, C=0x80, D=0 gives "Cd - Cs". — [GS manual §3.8.1, p.69](https://github.com/ninjadynamics/PS2Docs)
- Saturation at zero needs clamp mode: CLAMP=1 "Clamped in [0,255] range"; CLAMP=0 "Lower 8 bits are enabled (wraps around.)". — [GS manual, COLCLAMP register page, p.103](https://github.com/ninjadynamics/PS2Docs)
- PCSX2's blend analysis documents the same family of settings: "CLAMP 1, negative result will be clamped to 0. Condition 1: (0 - Cs)*Alpha + 0, (0 - Cd)*Alpha + 0. Condition 2: Alpha is either As or F higher than 1.0f: (0 - Cd)*Alpha + Cd, (0 - Cs)*F + Cs". — [PCSX2 GSRendererHW.cpp, EmulateBlending](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/GS/Renderers/HW/GSRendererHW.cpp)
- Subtractive blending was used in shipped PS2 code for other purposes: "the PS2 supported subtractive blending, so we could threshold the brightest pixels." — [Godbolt, Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)
- A second documented GS subtract-from-frame-buffer pass with alpha passed through: "Pass 2: Render the triangles again but use the negative palette and enable alpha blending to do a subtraction of the source from the frame buffer." — [Mikkelsen §3.5](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- Two drawing contexts let one transformed vertex stream be drawn twice with different texture and blend state: Okre "used this to perform lighting and texturing at the same time for dynamic objects: one context had the settings for the texture of an object, the other had the lighting settings ... we could transform and clip all the triangles, and then just submit it to the rendering hardware twice, once per context." — [Godbolt, Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)

### Inferences

- The RenderWare PS2 pipeline and the Criterion patent describe the same method. Evidence: same company; the RenderWare default callback is literally named "Sigma" and the patent's weight is sigma; both invert lightmaps to "darkmaps"; both store a luminance-like value in base-texture alpha; both gamma-correct the base texture; both are two-pass. Neither document says so explicitly, and the patent does not name the PS2.
- **Own derivation, GS register mapping of patent eq. (15)** (not stated by any source):
  - Pass 1 (base): TEX0 TCC=1 (RGBA), TFX=MODULATE, vertex colour 0x80 for unlit; ABE=0 for opaque surfaces; frame buffer PSMCT32 with alpha writes enabled (FBMSK alpha byte = 0), FBA=0. Result: Cd = B, Ad = At*Af>>7 = sigma (on the 0x80 = 1.0 scale when vertex alpha = 0x80).
  - Pass 2 (darkmap): ABE=1, ALPHA A=2 (0), B=0 (Cs), C=1 (Ad), D=1 (Cd), i.e. low byte 0x52: Cv = (0 - Cs)*Ad>>7 + Cd = Cd - D*sigma. COLCLAMP CLAMP=1. ZTST=GEQUAL with the same vertices; Z writes can be masked.
  - Vertex colours in pass 2 scale the darkmap per channel (Cs = Dt*Cf>>7), so 0x80 leaves it unchanged.
- COLCLAMP must be 1 (clamp). With CLAMP=0 a negative difference wraps: 0x10 - 0x20 gives 0xF0, i.e. over-dark texels turn bright.
- Pass order must be base first for the frame-buffer-alpha form, because C=Ad has to be present before the subtract. **Own derivation:** the reverse order also works without any destination alpha: draw the darkmap first (opaque), then the base texture with sigma in its texel alpha and ALPHA A=2 (0), B=1 (Cd), C=0 (As), D=0 (Cs), low byte 0x06, giving Cv = Cs - Cd*As = B - D*sigma. That form would run in a PSMCT24 or PSMCT16 frame buffer. No source describes it.
- The plain darkmap (the patent's "prior art", from the Delphi3D article) maps to the manual's own "Cd - Cs" row: A=Cd, B=Cs, C=FIX=0x80, D=0 (0xA1 with FIX=0x80). Using A=0, B=Cs, C=FIX, D=Cd (0x62) instead lets FIX fade or strengthen the darkening globally (FIX=0x40 halves it; FIX=0xFF nearly doubles it).
- The patent sets darkmap alpha to 0 without giving a reason. Since the GS writes source alpha to the frame buffer in every pass, a darkmap alpha of 0 leaves frame-buffer alpha cleared after the pass unless FBMSK protects it; that may be the purpose (my guess).
- "Material alpha will, however, give the expected result" is consistent with the maths: if the base pass is alpha-blended with vertex alpha a, then Cd = a*B + (1-a)*bg and Ad = sigma*a, and the darkmap pass yields a*(B - sigma*D) + (1-a)*bg, the lit surface blended over the background (own derivation).
- "A full 8 bits of alpha are required" plus the patent's use of frame-buffer alpha implies the method needs a PSMCT32 frame buffer: in PSMCT16 Ad is 1 bit (0 or 0x80) and in PSMCT24 it is always 0x80, per the manual.
- "Typical four-pass solutions for full-color lightmapping" most likely means one base pass plus three single-channel multiply passes (see section 5, variant E); the RenderWare page does not define it.
- The "experienced PS2 developer" statement in the brief (lightmaps preprocessed so that a subtractive blend approximates the multiply) matches this scheme: the lightmap is preprocessed (inverted) and, in the RenderWare version, so is the base texture.

### Gaps

- No source gives actual GS register values (ALPHA, TEST, FRAME, COLCLAMP) for a darkmap pass; the RenderWare PS2 pipeline source (VU1 code and GS setup) was not found online. The mapping above is mine.
- I found no source describing a darkmap premultiplied by the base colour (D' = base*(1 - light)); the only stored forms documented are D = 1 - L per channel with alpha 0, plus sigma (weighted) or max(R,G,B) in base-texture alpha.
- The Delphi3D "Lightmapping" article cited by the patent could not be retrieved (the archived print page returns a referrer-block stub; the archive refused further fetches), so its exact wording on inverted lightmaps is unverified.
- How RenderWare scales sigma into GS alpha (255 = 1.0 in its RGBA data versus 0x80 = 1.0 on the GS) is not documented in the pages read.
- How RenderWare "adds" dynamic vertex lighting to a subtractive darkmap on PS2 is not explained.
- Which shipped games used the RenderWare PS2 lightmap pipeline was not established.
- A Beyond3D forum post by a self-described PS2 engine developer reportedly discusses GS multipass lightmapping, but the forum returned HTTP 403; only search-engine excerpts were seen (quoted in section 5).

## 3. Mathematical error of subtracting (dest - dark) versus a true multiply (dest * light)

### Takeaway
Plain subtraction is too dark by exactly (1 - B)(1 - L) per channel, so it is exact only for a white base or full light and clamps to black whenever B + L <= 1. Scaling the darkness by a per-texel scalar sigma changes the error to (B_c - sigma)(1 - L_c): exact for grey and for fully saturated primary/secondary colours under any coloured light, wrong in hue and black level for other coloured texels.

### Cited Findings

- Plain darkmap subtraction "often" gives images that "may appear very dark". — [US7230619B2, Background](https://patents.google.com/patent/US7230619B2/en)
- Unprocessed base textures "will tend to look 'dirty' or 'burned'"; results "may look normal (depending on the brightness of lighting in the scene)". — [RenderWare RtLtMap PlayStation 2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- Bounds on the weight: "min(B_r, B_g, B_b) <= sigma <= max(B_r, B_g, B_b) (12)". — [US7230619B2, eq. (12) and Appendix](https://patents.google.com/patent/US7230619B2/en)
- "Because the texel weighting value is less than or equal to the largest R, G, B value, it provides a measure of the amount of light which can be subtracted from each colour component of a pixel in the frame buffer whilst keeping the maximum R, G, B value of the pixel non-negative." — [US7230619B2](https://patents.google.com/patent/US7230619B2/en)
- "Thus, during rendering with high darkmap values, only the largest R, G, B value of a pixel will be able to survive, but then the final colour displayed to the user should be close to black anyway." — [US7230619B2](https://patents.google.com/patent/US7230619B2/en)
- Exactness case: for any texel of the form "[U or 0, U or 0, U or 0] where U = max(B_r, B_g, B_b)", sigma = U and "B_col (-) [sigma x DARKMAP_col] = [U x L_r or 0, U x L_g or 0, U x L_b or 0] = [B_r, B_g, B_b] (x) [L_r, L_g, L_b]", so "the scalar multiplication and vector subtraction of the darkmap colour values ... yields the same result as conventional vector multiplication with lightmaps". These are the grey diagonal, the R, G, B axes and the face diagonals (yellow, cyan, magenta) of the RGB cube. — [US7230619B2, eq. (13)-(18)](https://patents.google.com/patent/US7230619B2/en)
- Hue behaviour elsewhere: sigma "will become lower when the blue value of the texel dominates ... higher when the green value of the texel dominates ... middling when the red value of the texel dominates". Table: B = (0.8, 0.2, 0.2) gives sigma = 0.578; (0.2, 0.8, 0.2) gives 0.710; (0.2, 0.2, 0.8) gives 0.404. — [US7230619B2](https://patents.google.com/patent/US7230619B2/en)
- Acknowledged residual: for blue-dominant texels the low sigma "can leave an excess in the blue component compared to standard lightmapping"; for green-dominant texels the high sigma "tends to eliminate any red or blue component when the darkmap is subtracted even for smaller darkmap values". — [US7230619B2](https://patents.google.com/patent/US7230619B2/en)
- Worked example 1: lumel (0.3, 0.7, 0.7), darkmap (0.7, 0.3, 0.3), texel (0.2, 0.2, 0.8), sigma 0.404. True multiply: "[0.06, 0.14, 0.56] with luminance Y = 0.164". Darkmap method: "[0, 0.079, 0.679] with luminance Y = 0.124". "The red component is, however, destroyed in the darkmap method. The blue value remains noticeably larger". — [US7230619B2, eq. (19)-(20)](https://patents.google.com/patent/US7230619B2/en)
- Worked example 2: same lumel, texel (0.2, 0.8, 0.2), sigma 0.710. True multiply: "[0.06, 0.56, 0.14] with luminance Y = 0.363". Darkmap method: "[0, 0.587, 0] with luminance Y = 0.329". "the high texel weighting value destroys the red and blue components". — [US7230619B2, eq. (21)-(22)](https://patents.google.com/patent/US7230619B2/en)
- Variants allowed: other weight equations may be used "provided that ... the green texel value is given more weight than the red texel value, the red texel value is given more weight than the blue texel value, and the respective weight applied to each ... is non-zero"; RenderWare also ships a max(R,G,B) callback. — [US7230619B2, Modifications](https://patents.google.com/patent/US7230619B2/en); [RenderWare RtLtMap PlayStation 2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)
- Arithmetic precision of the hardware: products are `>> 7` with 0x80 = 1.0, so one bit of an 8-bit factor is spent on headroom ("throws one bit of accuracy each multiply"). — [Godbolt, Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)

### Inferences

All of the following is **own derivation** (normalised values, per channel c; T = B*L is the true result, R the GS result, D = 1 - L).

Plain darkmap, R = max(B - D, 0):

- R - T = B - (1 - L) - B*L = -(1 - B)(1 - L). Always too dark or equal.
- Exact only when B = 1 (white texel channel) or L = 1 (fully lit). The error is largest for dark texels in dark light.
- Clamps to 0 when B <= 1 - L, i.e. B + L <= 1. A mid-grey texel (0.5) is black at half light (true value 0.25).
- Equivalent view: it behaves like a multiply by L_eff = 1 - (1 - L)/B, so shading gradients are steeper by 1/B than they should be (harsh shadow edges on dark textures).
- Coloured texel, white light: each channel loses the same absolute amount (1 - L), so weaker channels vanish first; hue moves to the dominant channel and saturation rises as light falls.
- Coloured light: channel c reaches zero when B_c <= 1 - L_c regardless of the other channels, so a light with one weak channel deletes that channel from every texel darker than the deficit.
- Table, white light, "GS result / true":

  | B \ L | 1.00 | 0.75 | 0.50 | 0.25 | 0.00 |
  |---|---|---|---|---|---|
  | 1.00 | 1.000 / 1.000 | 0.750 / 0.750 | 0.500 / 0.500 | 0.250 / 0.250 | 0 / 0 |
  | 0.75 | 0.750 / 0.750 | 0.500 / 0.562 | 0.250 / 0.375 | 0 / 0.188 | 0 / 0 |
  | 0.50 | 0.500 / 0.500 | 0.250 / 0.375 | 0 / 0.250 | 0 / 0.125 | 0 / 0 |
  | 0.25 | 0.250 / 0.250 | 0 / 0.188 | 0 / 0.125 | 0 / 0.062 | 0 / 0 |

Scalar-weighted darkmap (RenderWare/patent), R_c = max(B_c - s*D_c, 0):

- R_c - T_c = (B_c - s)(1 - L_c) before clamping. Exact for any channel with B_c = s, and for any L_c = 1.
- Grey texel (B_r = B_g = B_b = s): exact for every light colour. This is the important case: a scalar weight is enough to make coloured light exact on unsaturated textures.
- s = max(B) (RenderWare "Max" callback): error <= 0 in every channel; the dominant channel is exact; weaker channels are too dark by (max - B_c)(1 - L_c) and clamp when B_c < max*(1 - L_c); the texel reaches true black at L = 0. Hue shifts toward the dominant channel in shadow.
- s = sigma (default): sigma is the mean of the channel values weighted by W_c*B_c, since sigma = sum(W_c*B_c * B_c) / sum(W_c*B_c). That one observation gives all the patent's properties: it lies between min and max, zero channels carry no weight, and it equals U for "U or 0" colours. It is also the value of s that minimises sum_c W_c*B_c*(B_c - s)^2.
- With sigma < max, channels above sigma are too bright by (B_c - sigma)(1 - L_c) and never reach black: residual at L = 0 is B_c - sigma. Examples: (0.2, 0.2, 0.8) leaves blue 0.396; (0.6, 0.4, 0.2) leaves red 0.128. Channels below sigma are too dark and clamp.
- Luminance under white light, before clamping: Y_R - Y_T = (Y - sigma)(1 - L), where Y = sum W_c*B_c. Since sigma = E[B^2]/E[B] >= E[B] = Y, the result is never brighter in luminance than the true multiply; the shortfall is Var_W(B)/Y * (1 - L), zero for greys. Clamping of negative channels reduces the shortfall.
- Brown texel (0.6, 0.4, 0.2), white light, sigma = 0.472:

  | L | sigma method | max method | true |
  |---|---|---|---|
  | 0.75 | 0.482, 0.282, 0.082 | 0.450, 0.250, 0.050 | 0.450, 0.300, 0.150 |
  | 0.50 | 0.364, 0.164, 0 | 0.300, 0.100, 0 | 0.300, 0.200, 0.100 |
  | 0.25 | 0.246, 0.046, 0 | 0.150, 0, 0 | 0.150, 0.100, 0.050 |
  | 0.00 | 0.128, 0, 0 | 0, 0, 0 | 0, 0, 0 |

- Recomputing the patent's examples with its own weights: example 1 reproduces (0, 0.079, 0.679), Y = 0.124. Example 2 reproduces (0, 0.587, 0), but its luminance is 0.587 * 0.587 = 0.345, not the printed 0.329 (0.329 is the luminance of green 0.56). The qualitative claim (slightly darker than the true 0.363) still holds. For comparison, the plain darkmap gives (0, 0, 0.5) Y = 0.057 and (0, 0.5, 0) Y = 0.293 on the same two cases, which shows what sigma buys.

Darkmap premultiplied by base colour (the "base*(1 - light)" idea in the brief; not found in any source):

- If the darkmap stores D'_c = Bbar_c * (1 - L_c), where Bbar is the base colour averaged over the lumel's footprint (or per material), then R_c = B_c - Bbar_c*(1 - L_c) and R_c - T_c = (B_c - Bbar_c)(1 - L_c).
- Exact wherever the texel equals the average; exact everywhere only if the base texture is flat over each lumel (or the darkmap has the base texture's resolution and mapping, which defeats the purpose).
- The error is zero-mean over the footprint and per-channel, so average colour and hue are right; what is wrong is contrast: texture detail keeps its full amplitude (B - Bbar) in shadow instead of being scaled by L, and texels darker than Bbar*(1 - L) clamp.
- It needs no base-texture alpha, no destination alpha and works with the manual's plain Cd - Cs blend in any frame-buffer format. The same effect is available at run time by modulating the darkmap pass with a per-vertex colour equal to the material's average colour (Cs = D_t * Bbar_f >> 7).
- Relation between the two approximations: sigma is per base texel but a scalar (blind to which channel); the premultiplied map is per channel but only at lumel resolution.

Integer effects (own derivation, assuming PCSX2's arithmetic shift matches hardware):

- With A=0, B=Cs the product is negative, and floor rounding makes the pass subtract ceil(Cs*C/128), up to 1 LSB darker than the exact value; the manual's A=Cd, B=Cs, C=0x80 form is exact (Cd - Cs).
- sigma on the 0x80 = 1.0 scale has 129 levels (0..0x80); the darkmap has 256. An integer check of grey texels (base 96, 192, 255; light 255, 128, 64, 0) gave results within 1 LSB of base*light.
- A darkmap can only darken: light values above 1.0 (overbright) cannot be represented, unlike the alpha-multiply schemes in sections 4 and 5.

### Gaps

- No source states the error formulas; they are derived here.
- No measurements or screenshots comparing darkmap output with a true multiply on PS2 hardware were found.
- The hardware's rounding of negative blend products is unconfirmed (see section 1 gaps).

## 4. Destination-alpha modulation (light intensity in frame-buffer alpha, then Cs * Ad)

### Takeaway
The blender can use frame-buffer alpha as its scalar (C = Ad), so a monochrome light value written to alpha in one pass can scale the base texture in the next: A=Cs, B=0, C=Ad, D=0 gives Cs*Ad>>7, with Ad = 0x80 meaning 1.0 and up to about 1.99x at 0xFF. It needs a PSMCT32 frame buffer (8-bit alpha); PSMCT16 gives only 0 or 1.0 and PSMCT24 always reads 1.0. Sony's own papers and Mikkelsen's paper document destination alpha used this way for fog, depth of field and per-pixel lighting layers; I found no source that documents it specifically for baked lightmaps.

### Cited Findings

- C can be the frame-buffer alpha: "01 Ad Alpha in the frame buffer is used." — [GS manual, ALPHA register page, p.100](https://github.com/ninjadynamics/PS2Docs)
- Precision by format when Ad is the blend coefficient: RGBA16, "Alpha is treated as 0 when A is 0 and as 0x80 when A is 1"; RGB24, "Alpha is treated as 0x80". PSMCT32 stores 8 bits of A (bits 31:24). — [GS manual §3.8.1 p.69 and §3.9.4 p.71](https://github.com/ninjadynamics/PS2Docs)
- The same rule in the display circuit: "PSMCT32: 8-bit alpha value in 32-bit color is used. PSMCT24: 0x80 is used. PSMCT16: 0x80 is used if 1-bit alpha value in 16-bit color is 1. 0x00 is used if 1-bit alpha value in 16-bit color is 0." — [GS manual, PCRTC "Data Format and Alpha Value"](https://github.com/ninjadynamics/PS2Docs)
- Emulator agreement: "24 bits doesn't have an alpha channel so use 128 (1.0f) fix factor as equivalent" (C=Ad replaced by FIX=128); the software rasteriser expands 16-bit destination alpha as `(fd & 0x8000) << 8` (0 or 0x80) and skips the multiply for 24-bit with C=Ad. — [PCSX2 GSRendererHW.cpp](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/GS/Renderers/HW/GSRendererHW.cpp); [PCSX2 GSDrawScanline.cpp](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/GS/Renderers/SW/GSDrawScanline.cpp)
- 0x80 is 1.0 for Ad too: PCSX2 notes that host-GPU blending gets this wrong, "Ad blends are completely wrong without sw blend (Ad is 0.5 not 1 for 128)". — [PCSX2 GSRendererHW.cpp](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/GS/Renderers/HW/GSRendererHW.cpp)
- What lands in frame-buffer alpha: "the source Alpha value (As) is written in the frame buffer as is", ORed with FBA<<7 in RGBA32. — [GS manual §3.8 p.69, FBA page p.106](https://github.com/ninjadynamics/PS2Docs)
- Getting a texture's alpha into the frame buffer unchanged: vertex alpha 128, TCC=RGBA, MODULATE. — [Mikkelsen §3.5](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- Writing only alpha, or protecting it: FBMSK bit = 1 means "not updated"; AFAIL=RGB_ONLY updates only RGB on alpha-test failure (RGBA32 only). — [GS manual, FRAME page p.110, §3.7.2 p.67](https://github.com/ninjadynamics/PS2Docs)
- Sony-documented use of destination alpha as the blend coefficient of a later pass (fog): "Another function is used to draw one fog pass over the draw buffer using destination alpha values ... The alpha input value comes from the Alpha channel in the Draw Buffer ... A non-textured sprite is finally alpha blended over the Draw Buffer at a fixed Z range in 32 pixel wide strips." Same paper, depth of field: "bilinear super sample the off screen buffer onto the current Draw Buffer using destination alpha values". — [SCEE, Special Effects paper](https://lukasz.dk/playstation-2-programming/archive/)
- Overbright through alpha: "1.0 represented by 128 so that the alpha channel can be used to over saturate the scene with values greater than 128." — [SCEE, Special Effects paper](https://lukasz.dk/playstation-2-programming/archive/)
- Lighting layers kept in spare alpha channels and applied later: "use a single light and save the dot product layer in a free alpha channel like the one in the display buffer. The intensities may be applied once it seems convenient"; "copy the red, green, and blue to the free alphas and render the unlit diffuse buffer. Afterwards ... apply the LAB by using these alphas." — [Mikkelsen §3.1](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- The RenderWare/patent darkmap method is itself a destination-alpha method: the per-pixel weight "is stored as an alpha value in the corresponding alpha channel for the pixel" and modulates the next pass. — [US7230619B2](https://patents.google.com/patent/US7230619B2/en)
- Practitioner summary of the limit (seen only as a search-engine excerpt; the page itself returned HTTP 403): lightmapping is listed as a GS multipass setup using two UV sets, and "the GS can only do monochrome multiplication". — [Beyond3D forum post 2233088, thread "handing out free advice for everyone making their own PlayStation 2 game engines"](https://forum.beyond3d.com/goto/post?id=2233088)

### Inferences

- **Own derivation, register recipe** (no source gives it for lightmaps):
  - Pass 1 (light to alpha): lightmap texture whose alpha holds intensity on the 0x80 = 1.0 scale (for example PSMT8 or PSMT8H with a CLUT whose alpha ramps with the index; TCC=RGBA; vertex alpha 0x80; MODULATE or DECAL). FRAME.FBMSK = 0x00FFFFFF so only alpha is written; FBA=0; ABE=0; Z test and Z write as for an opaque surface.
  - Pass 2 (base): ABE=1, ALPHA A=0 (Cs), B=2 (0), C=1 (Ad), D=2 (0), low byte 0x98: Cv = Cs*Ad>>7. FBMSK = 0xFF000000 if the alpha must survive. ZTST=GEQUAL with identical vertices. COLCLAMP=1.
  - Blended instead of replaced: A=Cs, B=Cd, C=Ad, D=Cd (0x54) gives Cs*Ad + Cd*(1 - Ad).
- Overbright: Ad = 0xFF gives Cs*255>>7, about 1.99x, clamped at 0xFF under COLCLAMP=1 (for example Cs = 0xC0, Ad = 0xFF gives 0xFF). The price is resolution: only 128 steps cover 0..1.0. If no overbright is wanted, values above 0x80 are simply unused.
- The vertex colour of the base pass still multiplies per channel (Cs = Bt*Cf>>7), so the final colour is B * vertexRGB * Ad: a coloured per-vertex term times a monochrome per-texel term.
- Limits:
  - Monochrome only: Ad is one scalar per pixel.
  - Needs PSMCT32. In PSMCT16 the light is 1 bit (0 or 1.0), usable only as a hard shadow mask; in PSMCT24 Ad is constant 1.0 and the method does nothing.
  - The blender has a single C. A surface that also needs its own texture alpha for translucency cannot use As and Ad in the same pass.
  - Frame-buffer alpha is a shared resource: any later effect that relies on destination alpha (DATE masks, alpha-coverage tricks, post effects reading alpha) must be ordered around it.
  - DATE tests only bit 7, so with a light value in alpha it means "light >= 1.0".
- The mirror image avoids destination alpha altogether (see section 5, variant B): base first, then the lightmap as source alpha with Cd*As. It is exact for monochrome light, has the same 2x headroom and works in any frame-buffer format, so for baked lightmaps destination alpha is only needed when the scalar must come from the first pass (as with RenderWare's sigma).

### Gaps

- No source was found that describes a shipped PS2 game or engine doing baked lightmaps specifically via Cs*Ad; the documented destination-alpha uses are fog, depth of field, normal-map lighting layers and the RenderWare sigma weight.
- The Beyond3D post could not be read in full (HTTP 403); its details on monochrome multiplication are known only from excerpts.

## 5. Other variants: additive passes, "modulate 2x", base-as-alpha, FIX, per-vertex modulation, per-channel passes, screen-space light buffers

### Takeaway
Besides darkmaps and destination alpha, the documented or derivable options are: baked vertex colours through MODULATE (inherently 2x); a monochrome lightmap as source alpha with Cd*As; additive light passes; a true coloured multiply in three extra channel-masked passes (probably RenderWare's "typical four-pass" case); and a screen-space light buffer multiplied onto the scene by reading it one channel at a time as an 8-bit palettised texture (documented for SWAT and for Mikkelsen's normal mapping).

### Cited Findings

Cost of passes:

- "GS Alpha Blend operation is free! Maximum textured fill rate is 1.2G Pixels/Sec – Limit number of passes (4 passes = 300M P/S)". — [George Bain (SCEE), PS2 Programming Optimisations, AGDC 2002, "Multi-Pass Rendering" slide](https://lukasz.dk/playstation-2-programming/archive/)
- "The RMW penalty occurs regardless of whether Alpha-blending is set on or off." — [GS User's Manual Supplement §1.3](https://github.com/ninjadynamics/PS2Docs)
- "the GS only supports single-pass texturing and is entirely fixed-unit. The combination of these factors led developers to find creative ways to make their games look good". — [ps2tek, GS Special Effects and Optimizations](https://israpps.github.io/ps2tek/PS2/GS/sfx_and_optimizations.html)
- "The weakness of the GS is that it can only read 1 texture and it has a very limited blend equation" (search-engine excerpt only; page returned 403). — [Beyond3D forum post 2233088](https://forum.beyond3d.com/goto/post?id=2233088)

Vertex colour as the light carrier (MODULATE, built-in 2x):

- MODULATE multiplies texel by fragment colour per channel with `>> 7`, clamped to 0xFF; fragment colour 0x80 leaves the texture unchanged. — [GS manual §3.4.9, p.59](https://github.com/ninjadynamics/PS2Docs)
- In production: "The rendering hardware then looked up the texture per pixel, and multiplied it by the vertex colour giving a final attenuated colour ... All this could be precalculated for static scenery and lights." — [Godbolt, Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)
- HIGHLIGHT adds vertex alpha to RGB after the modulate (Rv = Rt*Rf + Af). Documented use to apply a per-vertex scale to an offset-encoded texture: "by setting red, green, and blue of the vertex color to scale*128 and then (1 - scale)*128 in the vertex color alpha and by using a HIGHLIGHT texture function during first pass, per vertex attenuation is possible." — [GS manual §3.4.9](https://github.com/ninjadynamics/PS2Docs); [Mikkelsen §3.6](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)

Scalar multiplies of the frame buffer that the manual lists:

- "Cd*(0x80 + As)" (A=Cd, B=0, C=As, D=Cd) and "Cd*(0x80 - As)" (A=0, B=Cd, C=As, D=Cd), described as "brightness addition/decrease". — [GS manual §3.8.1, p.69](https://github.com/ninjadynamics/PS2Docs)
- "the PS2 doesn't have a multiplicative blending mode: the best it can do is multiply textures by a constant value and by either alpha or (1-alpha)." — [Godbolt, Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)

Additive light accumulation:

- "the PS2 could only sample a single texture, and either add or alpha blend with the screen." — [Godbolt, Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)
- Light buffer built additively in a second context: "The lighting context was set to add to a different buffer, so by the end of the texturing and lighting pass we would have two screen-size buffers: one would have the unlit, textured scene, and the other with the lighting." — [Godbolt, Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)
- Same structure in Mikkelsen's method: a "32 bit light accumulation buffer (LAB)"; "The look-up is finally multiplied by the color of the light and added to the LAB." — [Mikkelsen §3.1](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- PCSX2 names the class: "blending accumulation: Cs*As + Cd or Cs*Af + Cd". — [PCSX2 GSRendererHW.cpp](https://github.com/PCSX2/pcsx2/blob/master/pcsx2/GS/Renderers/HW/GSRendererHW.cpp)

True coloured multiply, one channel per pass (palette puts the channel value in alpha, FBMSK selects the channel):

- Full-screen version, SWAT: "By pointing the texture unit at the 32bpp light buffer, but saying 'hey, it's an 8bpp palettized texture', it was possible to read just one component out (i.e. either red, green or blue). Setting an appropriate palette of (1 in either red, green or blue as appropriate, and index/2 in alpha) would then look up the 8-bit value and get a neutral colour with an alpha value of the 'actual' amount. This would be used by the hardware as the value to multiply with, and so you'd get a single component multiplication. Repeat this for green and blue and you've done a full screen multiply." — [Godbolt, Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)
- Same final step in Mikkelsen: "3. ... render all objects unlit with its diffuse texture. 4. Multiply the buffer (unsigned) of the diffuse layer with the LAB: (red_diff * red_light, green_diff * green_light, blue_diff * blue_light)". — [Mikkelsen §3.1](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- Per-object, per-channel passes with palettes and a channel mask are documented for normal maps: "Pass 2: Render the triangles again but use palette for X, set mask to affect red only and use the blend mode above ... Pass 3: Same as pass 2 but use palette for Y and affect green only. Pass 4: Same as pass 2 but use palette for Z and affect blue only." The blend mode there is "(normalmap_rgb - framebuffer_rgb) * normalmap_a + framebuffer_rgb", with the value "passed through via alpha, so 3 palettes have to be used". — [Mikkelsen §3.6](https://mmikk.github.io/papers3d/ps2_normalmapping.pdf)
- Generic description of the technique ("channel shuffle"): draw 8x2 sprites that read the 32-bit buffer as 8-bit, "read from a palette which applies the effect, then FBMASK is used to restrict the draw to a single channel. This must be repeated for every channel". — [ps2tek, GS Special Effects and Optimizations](https://israpps.github.io/ps2tek/PS2/GS/sfx_and_optimizations.html)
- RenderWare contrasts its two-pass darkmap with "typical four-pass solutions for full-color lightmapping". — [RenderWare RtLtMap PlayStation 2 docs](https://opendbo.github.io/OpenDBO-3rdParty/rwdocs/topics/group__rtltmapps2.html)

### Inferences

Catalogue of variants with register values. Everything in this list is **own derivation** from the manual unless a citation above covers it; none is documented by a source specifically as a lightmap recipe.

- **A. Vertex-baked lighting only (no second texture).** One pass, TFX=MODULATE, vertex RGB = light on the 0x80 = 1.0 scale. Coloured, exact, up to 1.99x overbright, clamped at 0xFF by the texture function. Resolution is per vertex. This is the baseline the other variants compete with.
- **B. Monochrome lightmap as source alpha, Cd*As.** Pass 1 base (opaque). Pass 2 lightmap with intensity in texel alpha, TCC=RGBA, ABE=1, ALPHA A=1 (Cd), B=2 (0), C=0 (As), D=2 (0), low byte 0x89: Cv = Cd*As>>7. Exact monochrome multiply, 0x80 = 1.0, up to 1.99x, any frame-buffer format, no preprocessing beyond putting intensity in alpha. Vertex alpha scales the light per vertex (As = At*Af>>7), which gives day/night fades or a dynamic term for free. This is the simplest correct scheme and is what "monochrome multiplication" refers to.
- **C. Monochrome darkness as source alpha, Cd*(1 - As).** The manual's "Cd*(0x80 - As)" row, low byte 0x46, with As = darkness. Exact; cannot overbright; As above 0x80 goes negative and clamps to 0. The companion "Cd*(0x80 + As)" row (0x49) brightens up to about 3x.
- **D. Destination-alpha form, Cs*Ad** (section 4), low byte 0x98.
- **E. Coloured multiply in 1 + 3 passes.** Pass 1 base. Passes 2 to 4 draw the lightmap as an 8-bit palettised texture with three CLUTs, CLUT_c alpha = that entry's channel-c light value on the 0x80 = 1.0 scale, ALPHA 0x89 (Cd*As), and FRAME.FBMSK = 0xFFFFFF00 (red only), 0xFFFF00FF (green only), 0xFF00FFFF (blue only). Exact per-channel multiply with 2x headroom. Four passes over the surface; switching CLUTs costs a CLUT load each pass. I believe this is the "typical four-pass" solution RenderWare mentions, by analogy with the documented normal-map and full-screen versions.
- **F. Screen-space version of E.** Render lit colour (lightmaps drawn as plain textures, plus additive dynamic lights) into a second buffer, render unlit albedo into the first, then multiply the buffers with three full-screen channel-shuffle passes. Cost is fixed per frame instead of per surface; it needs a second 32-bit buffer and the swizzle-aware sprite lists. Documented for SWAT and Mikkelsen (cited above); using it to carry baked lightmaps is my extension.
- **G. Darkmaps** (sections 2 and 3): plain (0xA1 with FIX=0x80), FIX-scaled (0x62), source-alpha-scaled (0x42), destination-alpha-scaled sigma method (0x52), reversed order with sigma in base alpha (0x06).
- **H. Base as alpha under a coloured light.** Pass 1 draws the coloured lightmap as an ordinary opaque texture. Pass 2 draws the base texture's luminance from its alpha with Cd*As (0x89): result = L_rgb * B_mono. Coloured light on a greyscale base, the mirror of D; a per-vertex colour on pass 1 can tint it. Usable for stone, concrete, metal.
- **I. Hue per vertex, intensity per texel.** Combine A with B or D: base pass modulated by vertex RGB = light colour (hue, low frequency), lightmap pass supplies monochrome intensity (high frequency). Final = B * C_vertex * L_texel. Two passes, exact when the light's colour varies slowly.
- **J. Additive lightmap or light pool.** ALPHA A=0 (Cs), B=2 (0), C=0 (As) or 2 (FIX), D=1 (Cd), low byte 0x48 or 0x68: Cv = Cd + Cs*C. Not a multiply: it adds light regardless of albedo, so it washes out dark textures. Suited to glows, specular, caustics, projected spots; with the base drawn at ambient level by vertex colour it gives "ambient*B + light" rather than "light*B".
- **K. Constant-scalar multiply with FIX.** Cd*FIX (0xA9) or Cs*FIX scales a whole pass by one number (0..1.99); useful for global exposure or fading a lightmap pass, not for per-texel light.
- "Modulate 2x" needs no trick on the GS: every multiply (texture function, As, Ad, FIX) already treats 0x80 as 1.0. To use it, store light/2. The cost is one bit of precision per multiply.
- With two contexts, variants B, D, E and G can submit each transformed primitive twice from VU1 (context 1 = base state, context 2 = light state) instead of transforming twice, as SWAT did for texture plus lighting.

### Gaps

- The Mark Breugelmans SCEE papers that Mikkelsen cites ("PS2 Bump mapping", January 2002, and "32bit Colour Channel Shifting using 8bit and 16bit texture formats", October 2001) were not found online, so their exact register settings for the channel multiply are not quoted.
- No GDC or Gamasutra article describing PS2 lightmap passes at register level was found; Robin Green's "Procedural Rendering on PlayStation 2" (local copy) contains nothing on lightmaps or blending, and none of the local Sony manuals or papers contains the words lightmap, light map, dark map or multitexture.
- No homebrew write-up implementing lightmaps on the GS (gsKit, ps2sdk, Quake ports) was found.
- What RenderWare means by "typical four-pass solutions" is not defined in its documentation; variant E is my reading.
- No source quantifies the fill-rate cost of these schemes on real scenes beyond Bain's rule of thumb.

## 6. Does the GS's lack of a colour-by-colour multiply have exceptions?

### Takeaway
Yes, one: the texture function multiplies the texel by the interpolated vertex (Gouraud) colour per channel. Nothing in the pipeline multiplies a texel colour by the frame-buffer colour or by a second texture's colour; every other multiply uses a single scalar (As, Ad, FIX, fog coefficient), and a per-channel multiply against the frame buffer has to be assembled from one pass per channel.

### Cited Findings

- Texture function, per channel: "Rv = Rt * Rf, Gv = Gt * Gf, Bv = Bt * Bf" (MODULATE; HIGHLIGHT/HIGHLIGHT2 add Af), where (Rf, Gf, Bf, Af) are "the colors ... of the fragment obtained from the primitive by the DDA". — [GS manual §3.4.9, p.59](https://github.com/ninjadynamics/PS2Docs)
- Alpha also multiplies in the texture function: Av = At*Af (MODULATE, TCC=RGBA). — [GS manual §3.4.9, p.59](https://github.com/ninjadynamics/PS2Docs)
- Blender: A, B, D are colours, "C = Input Alpha Value"; the only multiplier is As, Ad or FIX. — [GS manual, ALPHA register page, p.100](https://github.com/ninjadynamics/PS2Docs)
- Fog is a scalar blend toward a constant colour: "R = F * Rv + (0xff - F) * Rfc" (same for G, B), "A*B = (A x B) >> 8", with F interpolated per vertex and (Rfc, Gfc, Bfc) from FOGCOL. — [GS manual §3.5, p.64](https://github.com/ninjadynamics/PS2Docs)
- The display merge circuit is also scalar: "Ro = Rs x A + Rd x (0xff - A)". — [GS manual, PCRTC section](https://github.com/ninjadynamics/PS2Docs)
- Practitioners agree: "the best it can do is multiply textures by a constant value and by either alpha or (1-alpha)"; a per-component multiply was obtained by reading one channel at a time through a palette into alpha and repeating for each channel. — [Godbolt, Rendering in SWAT: PlayStation 2](https://www.xania.org/201003/swat-ps2-renderer)
- "the GS can only do monochrome multiplication" (search-engine excerpt only). — [Beyond3D forum post 2233088](https://forum.beyond3d.com/goto/post?id=2233088)
- "the GS only supports single-pass texturing and is entirely fixed-unit". — [ps2tek, GS Special Effects and Optimizations](https://israpps.github.io/ps2tek/PS2/GS/sfx_and_optimizations.html)
- A CLUT turns any 8-bit channel into an arbitrary function of itself, including a multiply by a constant colour or a move into alpha: the channel shuffle "uses a texture's 32-bit RGBA channels as 8-bit palette indices to apply an effect on the texture, such as gamma correction or a brightness effect". — [ps2tek, GS Special Effects and Optimizations](https://israpps.github.io/ps2tek/PS2/GS/sfx_and_optimizations.html)

### Inferences

- The colour-by-colour multiply that exists (texel x vertex colour) is against a value interpolated across the triangle, so it carries only per-vertex information. It can hold baked vertex lighting, a per-material average colour (to premultiply a darkmap at run time), or a light hue, but never a second texture.
- A pass's source colour is therefore at most texel x vertex colour (+ vertex alpha with HIGHLIGHT), then fogged; the frame buffer can then be combined with it only through add, subtract and one scalar. Every lightmap scheme on the GS is some arrangement of: put one of the two textures into a scalar (alpha), or replace the multiply by a subtraction, or split the multiply into one scalar multiply per channel.
- FBMSK is what makes the per-channel split possible: with a channel mask, a scalar multiply acts on one channel only, so three passes with three different scalars amount to a colour multiply.
- The 0x80 = 1.0 scale applies to each of these multiplies independently, so a chain of n multiplies has up to 2^n headroom but loses n bits of precision.

### Gaps

- I found no Sony statement that explicitly says "the GS cannot multiply frame-buffer colour by texture colour"; it follows from the blend equation's definition (C is an alpha value) and is asserted by practitioners.
- Whether any shipped title used fog (a per-channel lerp toward a constant colour with a per-vertex scalar) as part of a lighting scheme was not investigated.

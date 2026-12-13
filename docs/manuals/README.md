# PS2 hardware manuals

Sony's PlayStation 2 technical reference manuals, as shipped with the PS2 Linux
Kit (SCPH-10350/10400), plus a few supporting references. Collected for study.
They carry an "SCE Confidential" marking but have been mirrored publicly for
two decades; these copies are byte-identical to the two GitHub mirrors below.

Downloaded 2026-12-12 from:

- https://github.com/ninjadynamics/PS2Docs (Sony manuals, vu-instruction-manual)
- https://github.com/DarrenRainey/PS2-Programming-Docs (TX79, MIPS calling conventions)

| File | Pages | Covers |
|---|---:|---|
| `EE_Overview_Manual.pdf` | 64 | System architecture tour: EE core, VU0/VU1, VIF, GIF, DMAC, IPU, SIF and how they connect. Start here. |
| `EE_Users_Manual.pdf` | 218 | EE peripherals: DMAC (channels, chain mode, tags), VIF0/VIF1 (VIFcode, unpack), GIF (PACKED/REGLIST/IMAGE), timers, INTC, scratchpad, memory map. |
| `EE_Core_Users_Manual.pdf` | 180 | The R5900 CPU core: pipeline, caches, MMU/TLB, COP0, exceptions, 128-bit registers. |
| `EE_Core_Instruction_Set_Manual.pdf` | 408 | R5900 instruction set including the MMI multimedia instructions and COP2 (VU0 macro mode) instructions. |
| `VU_Users_Manual.pdf` | 368 | VU0/VU1 architecture: registers, upper/lower pipelines, flags, hazards, micro and macro mode, XGKICK, instruction reference. |
| `vu-instruction-manual.pdf` | 128 | Community (Bigboss) VU micro-instruction reference, converted to PDF by lukasz.dk. Per-instruction latency and flag detail. |
| `GS_Users_Manual.pdf` | 176 | Graphics Synthesizer: drawing pipeline, primitives, texture mapping, pixel formats, local memory layout, all privileged and general registers, GIF packet formats, display (PCRTC). |
| `GS_Users_Manual_Supplement.pdf` | 22 | GS errata and additions. |
| `SPU2_Overview_Manual.pdf` | 80 | Sound processor. Not needed for the rendering goal. |
| `tx79architecture.pdf` | 727 | Toshiba TX79 (TMPR4901) core manual. Same core family as the EE's R5900; useful for pipeline and cache detail. |
| `MIPS_Calling_Conventions_Summary.pdf` | 13 | o32/n32/n64 calling conventions summary. |

`txt/` holds `pdftotext` output for grep: `<name>.txt` (reading order) and
`<name>.layout.txt` (column layout preserved, better for register tables).

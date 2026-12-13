# EE DMAC, VIF and GIF — reference notes

Source: Sony "EE User's Manual" v6.0 (April 2002), 218 PDF pages. Citations are PDF page
numbers, written (EE p.NN); they coincide with the printed page numbers in this scan.
Chapters covered: 1 (overview), 2 (memory/register map), 5 (DMAC), 6 (VPU/VIF), 7 (GIF),
9.1 (data-flow appendix). INTC/TIMER/IPU get a one-paragraph mention only.

Conventions used below:
- **word** = 32 bits, **dword** = 64 bits, **qword** = 16 bytes / 128 bits. DMA, VIF and GIF
  count in qwords unless stated.
- Bit fields are written `NAME[hi:lo]`. Multi-word structures number bits 0..127 from the
  least-significant word upward (word 0 = bits 31:0).
- "Manual wins": where the manual disagrees with the brief that produced this file, the manual
  text is quoted and the disagreement is flagged with **NB**.
- Things not in this manual (EE Core cache/TLB/scratchpad virtual addressing, VU instruction
  set, GS register semantics) are pointed at the sibling manuals rather than guessed.

---

## 1. EE memory map and register map (ch. 2)

### 1.1 Physical address space (EE p.20)

| Physical range | Contents |
|---|---|
| 0x0000_0000 – 0x0FFF_FFFF | Main memory (max 256 MB) |
| 0x1000_0000 – 0x11FF_FFFF | EE registers (I/O, FIFOs, VU memories — see 1.3, 1.4) |
| 0x1200_0000 – 0x13FF_FFFF | GS privileged registers (see 1.5) |
| 0x1400_0000 – 0x1FBF_FFFF | Reserved |
| 0x1FC0_0000 – 0x1FFF_FFFF | Boot ROM (max 4 MB) |
| 0x2000_0000 – 0x3FFF_FFFF | "NO Mount / System" — **bus error on access** |
| 0x4000_0000 – 0x7FFF_FFFF | "Extend Main Memory (max 1 GB)" (not populated on PS2) |
| 0x8000_0000 – 0xFFFF_FFFF | "NO Mount" — **bus error on access** |

Kernel-mode virtual windows shown on the same figure: KSEG0 at 0x8000_0000 and KSEG1 at
0xA000_0000 (each mapping physical 0 upward), 0xC000_0000+ "System". The usual MIPS rule
applies (KSEG0 cached, KSEG1 uncached) but **this manual does not describe the uncached or
uncached-accelerated (UCAB, 0x3000_0000) windows, nor the scratchpad's 0x7000_0000 virtual
mapping; those live in the EE Core User's Manual.** The only mention of UCAB here is a box in
the block diagram (EE p.15).

Bus error (BUSERR*) is asserted when (EE p.20):
- an EE register address with no register allocated is accessed (areas marked "Bus error"),
- 0x2000_0000–0x3FFF_FFF0 or 0x8000_0000–0xFFFF_FFF0 (physical) is accessed,
- an SBUS access gets no RDY for 2048 bus clocks (147.456 MHz).

### 1.2 Register access rules (EE p.21)

- All I/O registers in the table are **32 bits and word-accessible only** unless stated.
- FIFOs are **128 bits and qword-accessible only**.
- "(Reserved)": writes ignored, reads return indeterminate values. "Image of X": mirror of X.
  "(Reserved) Bus error": access raises a bus error.

### 1.3 EE register addresses (EE p.21–24)

| Module | Address | Register | Note |
|---|---|---|---|
| TIMER | 0x1000_0000 / 0800 / 1000 / 1800 | T0..T3 _COUNT (+0x00), _MODE (+0x10), _COMP (+0x20); T0/T1 also _HOLD (+0x30) | |
| IPU | 0x1000_2000 / 2010 / 2020 / 2030 | IPU_CMD, IPU_CTRL, IPU_BP, IPU_TOP | |
| GIF | 0x1000_3000 | GIF_CTRL | w |
| | 0x1000_3010 | GIF_MODE | w |
| | 0x1000_3020 | GIF_STAT | r |
| | 0x1000_3040 / 3050 / 3060 / 3070 | GIF_TAG0..3 (GIFtag bits 31:0 / 63:32 / 95:64 / 127:96 of the tag just read) | r, only while paused |
| | 0x1000_3080 | GIF_CNT | r, only while paused |
| | 0x1000_3090 | GIF_P3CNT | r, only while paused |
| | 0x1000_30A0 | GIF_P3TAG | r, only while paused |
| VIF0 / VIF1 | base 0x1000_3800 (VIF0) / 0x1000_3C00 (VIF1) | +0x00 STAT, +0x10 FBRST, +0x20 ERR, +0x30 MARK, +0x40 CYCLE, +0x50 MODE, +0x60 NUM, +0x70 MASK, +0x80 CODE, +0x90 ITOPS, +0xA0 BASE (VIF1 only), +0xB0 OFST (VIF1 only), +0xC0 TOPS (VIF1 only), +0xD0 ITOP, +0xE0 TOP (VIF1 only), +0x100/+0x110/+0x120/+0x130 R0..R3, +0x140/+0x150/+0x160/+0x170 C0..C3 | e.g. VIF1_STAT = 0x1000_3C00, VIF1_TOP = 0x1000_3CE0, VIF0_R0 = 0x1000_3900, VIF1_C3 = 0x1000_3D70; VIF0's +0xA0/+0xB0/+0xC0/+0xE0 slots are reserved |
| FIFO | 0x1000_4000 | VIF0_FIFO (write) | mirrored through 0x1000_4FF0 |
| | 0x1000_5000 | VIF1_FIFO (read/write) | mirrored through 0x1000_5FF0 |
| | 0x1000_6000 | GIF_FIFO (write) | mirrored through 0x1000_6FF0 |
| | 0x1000_7000 / 7010 | IPU_out_FIFO (read) / IPU_in_FIFO (write) | |
| DMAC ch | base + 0x00 CHCR, +0x10 MADR, +0x20 QWC, +0x30 TADR, +0x40 ASR0, +0x50 ASR1, +0x80 SADR | bases: ch0 0x1000_8000, ch1 0x1000_9000, ch2 0x1000_A000, ch3 0x1000_B000, ch4 0x1000_B400, ch5 0x1000_C000, ch6 0x1000_C400, ch7 0x1000_C800, ch8 0x1000_D000, ch9 0x1000_D400 | only the registers that exist per channel (see 2.3) |
| DMAC common | 0x1000_E000 D_CTRL, E010 D_STAT, E020 D_PCR, E030 D_SQWC, E040 D_RBSR, E050 D_RBOR, E060 D_STADR | |
| | 0x1000_F520 D_ENABLER (r), 0x1000_F590 D_ENABLEW (w) | |
| INTC | 0x1000_F000 I_STAT, 0x1000_F010 I_MASK | |
| SIF | 0x1000_F230 SB_SMFLG | |

FIFO depths (block diagram, EE p.15, "numbers show sizes in qwords"): VIF0 FIFO 8 qwords,
VIF1 FIFO 16, GIF FIFO 16, IPU 8, SIF 8/8. These match the FQC ranges in the status registers.

### 1.4 VU memories as seen from the EE (EE p.25, p.84–85)

| Address | Size | Contents |
|---|---|---|
| 0x1100_0000 – 0x1100_0FF0 | 4 KB | MicroMem0 (VU0 instruction memory, 512 dwords) |
| 0x1100_1000 – 0x1100_3FF0 | 12 KB | reserved, image of MicroMem0 |
| 0x1100_4000 – 0x1100_4FF0 | 4 KB | VU Mem0 (VU0 data memory, 256 qwords) |
| 0x1100_5000 – 0x1100_7FF0 | 12 KB | reserved, image of VU Mem0 |
| 0x1100_8000 – 0x1100_BFF0 | 16 KB | MicroMem1 (VU1 instruction memory, 2048 dwords) |
| 0x1100_C000 – 0x1100_FFF0 | 16 KB | VU Mem1 (VU1 data memory, 1024 qwords) |
| 0x1101_0000 – 0x11FF_FFF0 | | reserved, **bus error** |

Access restrictions: VU Mem0 / MicroMem0 are accessible from the EE Core only while **both VU0
and VIF0 are stopped**; VU Mem1 / MicroMem1 only while **VU1, VIF1 and GIF are all stopped**
(EE p.84–85). The DMAC can also target these addresses (fromSPR/toSPR ↔ VU memory, Normal mode
only, EE p.42).

VU0's own data-address space continues beyond its 4 KB (EE p.84): 0x0000–0x0FF0 real memory,
0x1000–0x3FF0 three mirrors, then **VU1 registers mapped at 0x4000+** (not visible from main
memory): 0x4000–0x41F0 VU1 VF00–VF31 (128-bit), 0x4200–0x42F0 VU1 VI00–VI15 (low 16 bits
effective), 0x4300 VU1 status flag, 0x4310 MAC flag, 0x4320 clipping flag, 0x4340 R, 0x4350 I,
0x4360 Q, 0x4370 P, 0x43A0 TPC.

VU Mem addresses in VIFcodes are **qword indices (byte address / 16)**; MicroMem addresses are
**dword indices (byte address / 8)** (EE p.84–85).

### 1.5 GS privileged registers (EE p.26)

Must be accessed with **LD/SD (64-bit)**. Any EE Core access in 0x1200_0000–0x13FF_FFFF is
recognised by the GIF as a GS privileged-register access; address bits [12] and [9:4] are output
as GA[6:0]. Not routed through PATH1-3; if the GS does not answer (hardware fault) a bus error
follows a 1024-cycle stall (EE p.149).

| Address | Register | | Address | Register |
|---|---|---|---|---|
| 0x1200_0000 | PMODE | | 0x1200_00B0 | EXTBUF |
| 0x1200_0010 | SMODE1 | | 0x1200_00C0 | EXTDATA |
| 0x1200_0020 | SMODE2 | | 0x1200_00D0 | EXTWRITE |
| 0x1200_0030 | SRFSH | | 0x1200_00E0 | BGCOLOR |
| 0x1200_0040 | SYNCH1 | | 0x1200_1000 | CSR |
| 0x1200_0050 | SYNCH2 | | 0x1200_1010 | IMR |
| 0x1200_0060 | SYNCV | | 0x1200_1040 | BUSDIR |
| 0x1200_0070 | DISPFB1 | | 0x1200_1080 | SIGLBLID |
| 0x1200_0080 | DISPLAY1 | | 0x1200_0400–0FF0 | images of 0000–03F0 |
| 0x1200_0090 | DISPFB2 | | 0x1200_1400–1FF0 | images of 1000–13F0 |
| 0x1200_00A0 | DISPLAY2 | | 0x1201_0000–13FF_FFF0 | bus error |

Writing BUSDIR is watched by the GIF, which flips its own transfer direction accordingly
(EE p.149); GIF_STAT.DIR and VIF1_STAT.FDR / D1_CHCR.DIR are the EE-side halves of a GS→EE
readback (EE p.42 refers to GS User's Manual 4.2.2).

### 1.6 INTC, TIMER, IPU in three lines each

- **INTC** (ch. 3, EE p.28–29): I_STAT/I_MASK, 15 INT0 sources: 0 GS, 1 SBUS, 2 VB_ON, 3 VB_OFF,
  4 VIF0, 5 VIF1, 6 VU0, 7 VU1, 8 IPU, 9–12 TIMER0–3, 13 SFIFO, 14 VU0 watchdog. VIFn interrupts
  = VIFcode with i-bit or VIF exception (VIF stalls); VUn = microinstruction with interrupt bit.
  **DMAC interrupts are not routed through INTC: they arrive on the separate INT1 line.**
- **TIMER** (ch. 4, EE p.34): four 16-bit timers, clocked by BUSCLK, BUSCLK/16, BUSCLK/256 or
  H-BLANK, gated by H/V-BLANK; compare/overflow interrupts; T0/T1 have hold registers.
- **IPU** (ch. 8, EE p.174): MPEG2 bitstream/macroblock decoder with CSC, dither, VQ; fed by DMA
  ch4 (toIPU) and drained by ch3 (fromIPU); no motion compensation (done on the EE Core).

---

## 2. DMAC (ch. 5)

### 2.1 Fundamentals (EE p.41)

- Transfers are in **qword units; buffers must be qword-aligned**.
- Addresses are **physical**; the TLB is not consulted. **No bus snooping**: the D-cache is
  neither written back nor invalidated by DMA — do it yourself (or use uncached accesses).
- Peripheral channels move data in **8-qword slices**, releasing the bus after each slice so that
  other channels and the CPU interleave.
- Chain mode lets packets in memory carry their own routing (DMAtags) so devices talk to each
  other via memory without CPU intervention.

### 2.2 The ten channels (EE p.42, p.51, p.73)

| ID | Name | Dir | Prio | Physical | Stall role | MFIFO | SrcChain | DstChain | Interleave | ASR depth | TADR | ASR | SADR |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|
| 0 | VIF0 | to | A | Slice | – | – | yes | – | – | 2 | yes | yes | no |
| 1 | VIF1 | both | C | Slice | drain | drain | yes | – | – | 2 | yes | yes | no |
| 2 | GIF | to | C | Slice | drain | drain | yes | – | – | 2 | yes | yes | no |
| 3 | fromIPU | from | C | Slice | source | – | – | – | – | – | no | no | no |
| 4 | toIPU | to | C | Slice | – | – | yes | – | – | – | yes | no | no |
| 5 | SIF0 | from | C | Slice | source | – | – | yes | – | – | no | no | no |
| 6 | SIF1 | to | C | Slice | drain | – | yes | – | – | – | yes | no | no |
| 7 | SIF2 | both | B | Slice | – | – | – | – | – | – | no | no | no |
| 8 | fromSPR | from | C | Burst | source | source | – | yes | yes | – | no | no | yes |
| 9 | toSPR | to | C | Burst | – | – | yes | – | yes | – | yes | no | yes |

"to" = memory → peripheral, "from" = peripheral → memory. Group C channels arbitrate round-robin
among themselves; A > B > C (EE p.51). The EE Core's own bus requests are highest priority when
cycle stealing is on (D_CTRL.RELE=1), lowest otherwise.

Any channel whose memory side is "memory" may pick main RAM or SPR via the SPR bit of
MADR/TADR/ASR (except ch8/ch9, whose SPR side is addressed by SADR and whose MADR.SPR is
fixed 0). ch8/ch9 may also move SPR ↔ VU Mem0/VU Mem1 (via the 0x1100_xxxx mapping) but
**only in Normal mode** (EE p.42).

### 2.3 Channel registers (EE p.73–79)

**Dn_CHCR** (r/w) — EE p.74

| Field | Bits | Meaning |
|---|---|---|
| DIR | 0 | 0 = to memory, 1 = from memory. Only VIF1 (ch1) and SIF2 (ch7). |
| MOD | 3:2 | 00 Normal, 01 Chain (source or destination chain is implied by the channel direction), 10 Interleave |
| ASP | 5:4 | call-stack pointer: 00 none, 01 one address pushed, 10 two pushed |
| TTE | 6 | 1 = transfer the DMAtag qword itself to the device. Source Chain only. |
| TIE | 7 | 1 = honour the IRQ bit of DMAtags |
| STR | 8 | 1 = start / running; cleared to 0 by hardware when the transfer ends |
| TAG | 31:16 | bits 31:16 (IRQ/ID/PCE) of the most recently read DMAtag (chain mode) |

Fields other than STR may be written **only while the channel is stopped**. The TAG field must be
restored when resuming a suspended chain (see 2.14).

**Dn_MADR** (EE p.75): ADDR[30:0] qword-aligned memory address (low 4 bits 0), SPR[31] 1 = address is
in scratchpad. **Dn_TADR** (EE p.76): next tag address, same layout. **Dn_ASR0/1** (EE p.77): saved tag
addresses for `call`, same layout; two registers ⇒ nesting depth 2. **Dn_SADR** (EE p.78):
ADDR[13:0] scratchpad-side address for ch8/ch9 (qword aligned). **Dn_QWC** (EE p.79): QWC[15:0]
qwords remaining (max 65535 per packet).

### 2.4 Common registers (EE p.63–72)

**D_CTRL** (EE p.64)

| Field | Bits | Meaning |
|---|---|---|
| DMAE | 0 | 1 = all DMA enabled |
| RELE | 1 | 1 = cycle stealing on |
| MFD | 3:2 | MFIFO drain channel: 00 off, 01 reserved, 10 VIF1 (ch1), 11 GIF (ch2) |
| STS | 5:4 | stall source: 00 none (D_STADR not updated), 01 SIF0 (ch5), 10 fromSPR (ch8), 11 fromIPU (ch3) |
| STD | 7:6 | stall drain: 00 none, 01 VIF1 (ch1), 10 GIF (ch2), 11 SIF1 (ch6) |
| RCYC | 10:8 | release cycle when cycle stealing: 000=8, 001=16, 010=32, 011=64, 100=128, 101=256 bus cycles |

**D_STAT** (EE p.65)

| Field | Bits | Meaning / write behaviour |
|---|---|---|
| CIS0–9 | 9:0 | channel n interrupt status (set when channel n's transfer ends). **Write 1 clears**, writing 0 ignored |
| SIS | 13 | stall interrupt status (DMA does not stop). Write 1 clears |
| MEIS | 14 | MFIFO-empty interrupt status (DMA does not stop). Write 1 clears |
| BEIS | 15 | bus-error interrupt status. Write 1 clears |
| CIM0–9 | 25:16 | channel interrupt masks (1 = enabled). **Write 1 toggles** |
| SIM | 29 | stall interrupt mask. Write 1 toggles |
| MEIM | 30 | MFIFO-empty interrupt mask. Write 1 toggles |

`INT1 = OR_n(CISn && CIMn) || (SIS && SIM) || (MEIS && MEIM) || BEIS` — note BEIS is unmaskable.
Because mask bits toggle on write-1, "set CIMn" means: read, and only write 1 to the bit if it is
currently 0. A common idiom is to write `(status_bits_to_clear) | (mask_bits_to_flip)`.

**D_PCR** (EE p.66)

| Field | Bits | Meaning |
|---|---|---|
| CPC0–9 | 9:0 | 1 = include channel n's completion in CPCOND[0] |
| CDE0–9 | 25:16 | channel DMA enable (0 = low priority/disabled while PCE is in force) |
| PCE | 31 | 1 = CDEn bits are honoured; 0 = all CDEn treated as 1 |

`CPCOND[0] = AND_n(!CPCn || CISn)` — true when all CPC-selected channels have finished; usable with
BC0F/BC0T. A channel actually runs when `D_CTRL.DMAE && (!D_PCR.PCE || D_PCR.CDEn) && Dn_CHCR.STR`.

**D_SQWC** (EE p.67): SQWC[7:0] qwords skipped, TQWC[23:16] qwords transferred per row (interleave).
**D_RBOR** (EE p.68): ADDR[30:0] MFIFO ring start; must satisfy `ADDR & RMSK == 0`. **D_RBSR**
(EE p.69): RMSK[30:4] = ring size in qwords minus 1, size must be a power of two (so RMSK is
all-ones below the size bit). **D_STADR** (EE p.70): ADDR[30:0] stall address.
**D_ENABLEW** (EE p.71, write-only) / **D_ENABLER** (EE p.72, read-only): CPND[16] 1 = all channels held.
Do not change D_RBOR/D_RBSR while the drain channel is transferring (EE p.57, 68, 69).

### 2.5 Physical transfer modes: Burst vs Slice (EE p.43–44)

| Physical mode | Channels | Cycle stealing off | Cycle stealing on |
|---|---|---|---|
| Burst | toSPR, fromSPR | whole transfer with the bus held | pauses on each 128-byte boundary (or each TQWC qwords in interleave) to let the EE Core in |
| Slice | all others | split into 8-qword slices **aligned to 8-qword boundaries in main memory**; arbitration at each slice boundary | additionally yields to the EE Core at slice boundaries |

Slices are address-aligned blocks: a 20-qword transfer takes 3 slices if it starts 8-qword
aligned, 4 otherwise (EE p.44). After the bus is returned to the EE Core the DMAC waits RCYC bus
cycles before re-requesting. Bus release points: slice boundary (slice channels), packet boundary
(chain mode), interleave boundary (EE p.51).

### 2.6 Logical modes (EE p.43–50)

| MOD | Mode | Direction | Summary |
|---|---|---|---|
| 00 | Normal | either | MADR/QWC describe one contiguous block |
| 01 | Source Chain | memory → peripheral | follow DMAtags starting at TADR |
| 01 | Destination Chain | peripheral → memory | DMAtags arrive in the data stream and set MADR |
| 10 | Interleave | SPR ↔ main memory only | rectangular sub-block copy using D_SQWC |

**Normal** (EE p.44): set MADR, QWC, write STR=1; STR clears when QWC reaches 0. On slice channels
MADR/QWC are updated after every slice and the channel waits for the device's next DREQ. **QWC=0
at kick = failed transfer** (EE p.79, p.80).

**Source Chain** (EE p.45–47): the DMAC first transfers QWC qwords from MADR (so set QWC=0 to start
straight at the tag). When QWC reaches 0 it reads 1 qword at TADR as a DMAtag, loads MADR/QWC
from it, transfers that packet, updates TADR as the tag's ID dictates, and repeats. Ends when a tag with an end
instruction (`end`, `refe`, `ret` on empty stack) completes; STR → 0. Transfers are still sliced
on slice channels. With TTE=1 the tag qword is sent to the device **before** the packet it
describes (17 qwords on the bus for a 16-qword packet; EE p.45 Fig 5-3).

**Destination Chain** (EE p.48–49): the leading qword of each incoming packet is a DMAtag giving
the destination ADDR and QWC; the tag itself is **not** written to memory. Only SIF0 and fromSPR
support it.

**Interleave** (EE p.50): transfer TQWC qwords, skip SQWC qwords, repeat until Dn_QWC is exhausted.
Dn_QWC must be a multiple of TQWC. To cut a TW×TH block from an FW-wide image:
`Dn_QWC = TW*TH, D_SQWC.TQWC = TW, D_SQWC.SQWC = FW - TW`, MADR = top-left of the block.

### 2.7 DMAtag format (EE p.58–61)

The tag is one qword; **only the low 64 bits are interpreted by the DMAC**. Bits 127:64 are free
and, when TTE=1, are what the device sees as the start of its data (the VIF treats them as the
first two VIFcode words; EE p.86).

| Field | Bits | Meaning |
|---|---|---|
| QWC | 15:0 | packet size in qwords |
| – | 25:16 | unused |
| PCE | 27:26 | priority control: 00 nothing, 01 reserved, 10 disable (D_PCR.PCE←0), 11 enable (D_PCR.PCE←1) |
| ID | 30:28 | tag id (tables below) |
| IRQ | 31 | 1 = interrupt after this packet (only if CHCR.TIE=1) |
| ADDR | 62:32 | qword-aligned address (low 4 bits implied 0) |
| SPR | 63 | 1 = ADDR is in scratchpad |

**Source Chain tag IDs** (EE p.46, p.59–60)

| ID | Name | Data transferred from | Next tag read from | Notes |
|---|---|---|---|---|
| 000 | refe | ADDR, QWC qwords | none | transfer, then STR←0, end |
| 001 | cnt | qword following the tag | qword following that data | |
| 010 | next | qword following the tag | ADDR | |
| 011 | ref | ADDR, QWC qwords | qword following the tag | |
| 100 | refs | ADDR, QWC qwords, **with stall control** | qword following the tag | VIF1, GIF, SIF1 channels only |
| 101 | call | qword following the tag | ADDR; the address of the qword after this packet is **pushed** to ASR0/ASR1 | VIF0/VIF1/GIF only; depth 2 |
| 110 | ret | qword following the tag | **popped** from ASR; if stack empty: STR←0, end | VIF0/VIF1/GIF only |
| 111 | end | qword following the tag | none | transfer, then STR←0, end |

So the next-TADR rule is: cnt → TADR = MADR_after_data; next/call → TADR = ADDR; ref/refs →
TADR = tag address + 1 qword; ret → TADR = pop(ASR); refe/end → stop. For `call`, "the next
field" (the qword after the inline packet, i.e. where a `cnt` would have continued) is pushed.
QWC counts the data qwords only, never the tag. QWC=0 is legal in chain mode (a bare `cnt` with
QWC=0 is explicitly used as a dummy tag in the MFIFO section, EE p.57).

**Destination Chain tag IDs** (EE p.48, p.61)

| ID | Name | Destination | Next tag | Notes |
|---|---|---|---|---|
| 000 | cnts | ADDR | qword after the data in the stream | also copies MADR to D_STADR as it goes (stall source). SIF0 / fromSPR only |
| 001 | cnt | ADDR | qword after the data | |
| 111 | end | ADDR | none | STR←0 |

Any other ID → "undefined tag" interrupt and the channel stops (EE p.55).

### 2.8 TTE: what reaches the device (EE p.45, p.86)

With CHCR.TTE=1 (source chain only) the whole tag qword goes to the device ahead of the packet.
For VIF channels the DMAtag occupies bits 63:0 and the VIF packet starts at bit 64: the manual's
figure (EE p.86) shows the first qword as `[data][VIFcode0][DMAtag lo64]` and lists the VIF
packets as beginning with "VIFcode0, data". **So put two VIFcode words (or one VIFcode and one
word of its payload) in bits 127:64 of every tag when TTE=1**, e.g. `VIF NOP, VIF NOP` or
`STCYCL, UNPACK`. If TTE=0 the tag is skipped and the device sees only the data. The VIF has an
"ER0 DMAtag mismatch" detector for a DMAtag appearing where VIF data is expected, but the manual
says it is broken and must be masked (see 3.12).

### 2.9 Arbitration (EE p.51)

Priority A (VIF0) > B (SIF2) > C (everything else, round robin). The EE Core is above all when
RELE=1, below all otherwise. A channel yields at slice/packet/interleave boundaries and the
arbiter then serves the highest-priority pending request.

### 2.10 Stall control (EE p.51–54)

Purpose: keep a drain channel (memory → device) from overrunning a source channel (device →
memory) that is filling the same buffer. Exactly one source and one drain may be configured at a
time, chosen independently from: sources = fromIPU (ch3), fromSPR (ch8), SIF0 (ch5); drains =
VIF1 (ch1), SIF1 (ch6), GIF (ch2); any combination except SIF0→SIF1 (EE p.51). Mechanism:
- Source channel: after each packet that is "subject to stall control" — all data in Normal mode,
  or `cnts` packets in Destination Chain — its MADR (end address) is copied into D_STADR.
- Drain channel: for data subject to stall control — all data in Normal mode, or `refs` packets
  in Source Chain — before each slice it checks `Dd_MADR + 8 > D_STADR` and if true the request is
  ignored (held) and D_STAT.SIS is set. STR stays 1; the transfer resumes by itself when the
  source catches up.
- Granularity is 8 qwords: a final fragment smaller than 8 qwords delivered by the source is
  **not** released to the drain (EE p.52).
- When the source is in Destination Chain mode you must seed D_STADR with the buffer start
  before starting (EE p.53–54 examples). With a Normal-mode source it is enough to set STS/STD
  and start the source then the drain.

### 2.11 Priority by tag — PCE (EE p.54, p.66)

Clear D_PCR.CDEn for every channel allowed to be paused; then a tag with PCE=11 sets D_PCR.PCE=1
(those channels stop requesting) for the duration of that packet, and PCE=10 clears it. Cannot be
used to prioritise among SIF0/1/2 (shared FIFO → deadlock).

### 2.12 MFIFO (EE p.57, p.68–69)

Memory FIFO: a power-of-two ring in main memory fed by **fromSPR (ch8, Normal mode)** and drained
by **VIF1 (ch1) or GIF (ch2) in Source Chain mode** with the drain selected by D_CTRL.MFD.
- D_RBOR = ring start (aligned to ring size), D_RBSR.RMSK = size-1 (qwords).
- The drain's MADR/TADR wrap inside the ring automatically.
- The drain holds when `Dd_TADR == D8_MADR` (nothing new has been written past the tag it is
  reading) and D_STAT.MEIS is set; STR stays 1 and it resumes when ch8 writes more.
- Allowed tags on the drain: cnt, ref, refs, refe, end only (no next/call/ret).
- The source side writes in units equal to whole drain packets after checking for space.
- **Restriction:** never end a source write with a ref/refs/refe tag: the drain reads that tag,
  immediately satisfies TADR==D8_MADR and hangs **without** raising MEIS. Follow ref/refs with a
  dummy `cnt QWC=0`, and use `ref` + `end` instead of `refe`.
- Do not touch D_RBOR/D_RBSR while the drain is active.

### 2.13 Interrupts (EE p.55–56)

INT1 is asserted per the D_STAT formula. CISn is set, and STR cleared, on:

| Event | Mode | Extra state kept |
|---|---|---|
| QWC reached 0 | Normal / Interleave | – |
| `end` or `refe` tag's packet finished | Chain | CHCR.TAG = tag[31:16] |
| `call` read with ASP=10 (stack overflow) | Source Chain, VIF0/VIF1/GIF | packet **not** transferred; TADR = address of the call tag |
| `ret` read with ASP=00 (underflow), its packet finished | Source Chain | CHCR.TAG |
| undefined ID | Chain | TADR = address of the bad tag (source chain), CHCR.TAG |
| IRQ=1 tag read with TIE=1, its packet finished | Chain | TADR = next tag address, CHCR.TAG (so the chain can be continued by re-writing CHCR incl. TAG with STR=1 — implied, not stated) |
| bus error (address outside memory) | any | BEIS also set; CHCR.TAG = last tag |

SIS (stall) and MEIS (MFIFO empty) are informational: the channel keeps STR=1 and resumes
automatically; the bits are not cleared by the resume. Table on EE p.56 gives the decode matrix
(MOD/ID/ASP/IRQ) for distinguishing causes; a call-tag with IRQ=1 and ASP=10 needs TADR/MADR
inspection to tell overflow from tag interrupt.

### 2.14 Starting, polling, suspending (EE p.44, p.62, p.71–74)

Start: write MADR/QWC (Normal) or TADR + QWC=0 (Source Chain), set the other CHCR fields, then
write CHCR with STR=1 **as the last write** (other fields are only writable while stopped).
Done: poll `Dn_CHCR.STR == 0`, or wait for D_STAT.CISn / INT1, or use D_PCR.CPCn + BC0F/BC0T on
CPCOND[0].

Stopping a running channel by just writing STR=0 "may not stop properly" and the other CHCR bits
are inaccessible while running. Required procedure (EE p.62):
1. Disable interrupts.
2. `old = D_ENABLER`.
3. `D_ENABLEW = old | 0x00010000` (CPND=1) → all DMA held.
4. Do **two or more uncached reads** (e.g. Dn_CHCR and D_CTRL) to let the write land.
5. Write Dn_CHCR.STR=0 (or D_CTRL.DMAE=0); touch other CHCR bits as needed.
6. `D_ENABLEW = old` → DMA resumes.
7. Re-enable interrupts.
When restarting a suspended chain, Dn_CHCR[31:16] (the TAG copy) must be re-written correctly.

### 2.15 Section 5.10 restrictions, near-verbatim (EE p.80)

1. **Concurrent ch1 and ch9 source-chain transfers:** "A stall may occur when transferring data
   concurrently on the toVPU1 (ID=1) channel with D1_CHCR.TTE set to 1 (which transfers DMAtag)
   and on the toSPR (ID=9) channel with D9_CHCR.TTE set to 0 (which does not transfer DMAtag),
   both in source chain mode. Therefore, do not start DMA transfer in the above settings."
2. **Size at kick:** "In DMA transfer in Normal or Interleave mode, performing DMA Kick (writing 1
   to Dn_CHCR.STR) with Dn_QWC set to 0 will result in unsuccessful transfer. Avoid performing
   such a process."

---

## 3. VPU / VIF (ch. 6)

### 3.1 VPU0 vs VPU1 (EE p.82)

| | VPU0 | VPU1 |
|---|---|---|
| Coprocessor (COP2) connection / macro instructions | yes | no |
| VU Mem | 4 KB (256 qwords) | 16 KB (1024 qwords) |
| MicroMem | 4 KB (512 instr) | 16 KB (2048 instr) |
| EFU (extra FMAC+FDIV) | no | yes |
| Direct GIF path (XGKICK / PATH1) | no | yes |
| VIF double-buffer registers (BASE/OFST/TOP/TOPS) | no | yes |
| VIF DIRECT/DIRECTHL/FLUSH/FLUSHA/MSKPATH3 | no | yes |

### 3.2 VIF packet and VIFcode format (EE p.86–88)

A DMA packet delivered to a VIF is a sequence of **VIF packets**: a 32-bit VIFcode optionally
followed by data. VIFcodes are packed back-to-back in 32-bit words; the DMA qword alignment
only matters at the DMA level, except where a code demands payload alignment (3.10).

VIFcode word:

| Field | Bits | Meaning |
|---|---|---|
| IMMEDIATE | 15:0 | per-code operand |
| NUM | 23:16 | amount written to VU Mem (qwords) or MicroMem (dwords); **0 means 256**. It is *not* the amount of data in the packet (CYCLE can make them differ) |
| CMD | 30:24 | command (7 bits) |
| i | 31 | interrupt: after this code finishes, raise INT_VIFn and **stall** before the next code (MARK excepted) |

CMD byte table (CMD field value with i=0; EE p.87):

| CMD | Name | VIF | Length (words incl. code) | Operands | What it waits for / does |
|---|---|---|---|---|---|
| 0x00 | NOP | both | 1 | – | nothing; used for alignment |
| 0x01 | STCYCL | both | 1 | IMM[7:0]=CL, IMM[15:8]=WL | writes VIFn_CYCLE |
| 0x02 | OFFSET | VIF1 | 1 | IMM[9:0] | writes VIF1_OFST; also DBF←0 and TOPS←BASE |
| 0x03 | BASE | VIF1 | 1 | IMM[9:0] | writes VIF1_BASE |
| 0x04 | ITOP | both | 1 | IMM[9:0] | writes VIFn_ITOPS (latched into ITOP at next MSCAL/MSCALF/MSCNT) |
| 0x05 | STMOD | both | 1 | IMM[1:0] | writes VIFn_MODE |
| 0x06 | MSKPATH3 | VIF1 | 1 | IMM[15]: 1 mask, 0 unmask | PATH3 mask, applies "to the next data block or later" |
| 0x07 | MARK | both | 1 | IMM[15:0] | writes VIFn_MARK, sets STAT.MRK; **the only code that does not stall after an i-bit** |
| 0x10 | FLUSHE | both | 1 | – | waits until the VU microprogram has ended (E-bit) |
| 0x11 | FLUSH | VIF1 | 1 | – | waits for microprogram end **and** end of PATH1 and PATH2 transfers to the GIF (XGKICK caveat, 3.11) |
| 0x13 | FLUSHA | VIF1 | 1 | – | waits for microprogram end, end of PATH1/PATH2 transfers, **and no pending PATH3 request** |
| 0x14 | MSCAL | both | 1 | IMM = start address / 8 | waits for the running microprogram to end, then starts at IMM; latches ITOPS→ITOP, TOPS→TOP, toggles DBF (VIF1) |
| 0x15 | MSCALF | VIF1 (see NB) | 1 | IMM = start address / 8 | like MSCAL but also waits for PATH1/PATH2 GIF transfers to end first |
| 0x17 | MSCNT | both | 1 | – | waits for microprogram end, then continues from the PC after the last ended program |
| 0x20 | STMASK | both | 1+1 | next word = mask | writes VIFn_MASK |
| 0x30 | STROW | both | 1+4 | next 4 words = R0..R3 | writes VIFn_R0..R3 |
| 0x31 | STCOL | both | 1+4 | next 4 words = C0..C3 | writes VIFn_C0..C3 |
| 0x4A | MPG | both | 1 + 2·NUM | NUM = instruction count (64-bit), IMM = MicroMem address / 8 | **waits for microprogram end**, then loads NUM dwords |
| 0x50 | DIRECT | VIF1 | 1 + 4·IMM | IMM = qwords (**0 means 65536**) | sends IMM qwords (must start with a GIFtag) to the GS via PATH2 |
| 0x51 | DIRECTHL | VIF1 | 1 + 4·IMM | IMM = qwords (0 → 65536) | as DIRECT, but does not interrupt PATH3 IMAGE transfers (waits for them instead) and is not prioritised over IMT PATH3 |
| 0x60–0x7F | UNPACK | both | see 3.4 | CMD = 011 m vn vl; IMM = ADDR/USN/FLG | decompress and write NUM qwords to VU Mem |

NB on MSCALF: the CMD table on EE p.87 marks it "(VIF1 only)" while the reference page EE p.116
puts "VIF0/VIF1" in its VIF column; since it waits for GIF paths that only VIF1 has, treat it as
VIF1-only.

NB "Stall" in the manual's per-code "Interrupt" column means: if i=1, the VIF stalls after
executing that code (all codes except MARK). It is not a description of what the code waits on.

Undefined CMD values raise ER1 (VIFcode error) and stall the VIF unless VIFn_ERR.ME1=1, in which
case they are treated as NOP (EE p.142, p.146).

### 3.3 Microprogram activation and FLUSH semantics, collected

- MSCAL / MSCNT / MSCALF all **block until the currently running microprogram has executed its
  E-bit**. They never pre-empt. MSCALF and FLUSH also wait for the GIF to finish PATH1 (XGKICK)
  and PATH2 (DIRECT) output. FLUSHA additionally waits for PATH3 to be idle.
- FLUSHE only waits for the VU (E-bit). It is not needed before MPG, because **MPG itself waits
  for the microprogram to end** (EE p.120). Use FLUSHE/FLUSH before an UNPACK that would overwrite
  data the VU is still reading or the GIF is still fetching via XGKICK (PATH1 drains VU Mem
  asynchronously after the program ends).
- On activation (MSCAL/MSCALF/MSCNT): `VIFn_ITOP ← VIFn_ITOPS`; on VIF1 also `TOP ← TOPS`, then
  `TOPS ← (DBF ? BASE+OFST : BASE)` after toggling DBF (EE p.130, p.134–135).
- While waiting on the E-bit the VIF reports STAT.VEW=1; while waiting on the GIF (FLUSH/FLUSHA/
  DIRECT/DIRECTHL/MSCALF) STAT.VGW=1 (VIF1) (EE p.143).
- XGKICK with E-bit caveat (EE p.112): if an XGKICK whose instruction carries the E bit is issued
  while a previous XGKICK's PATH1 transfer is still running, FLUSH's wait is released when the
  **first** transfer completes and does not wait for the second one.

### 3.4 UNPACK (EE p.89–94, p.123)

CMD = `0 1 1 m vn vn vl vl` (bits 30..24) with i in bit 31. So CMD = 0x60 | m<<4 | vn<<2 | vl:

| vn vl | Format | Elements | Element size | CMD (m=0) | CMD (m=1) | bits per vector |
|---|---|---|---|---|---|---|
| 00 00 | S-32 | 1 | 32 | 0x60 | 0x70 | 32 |
| 00 01 | S-16 | 1 | 16 | 0x61 | 0x71 | 16 |
| 00 10 | S-8 | 1 | 8 | 0x62 | 0x72 | 8 |
| 01 00 | V2-32 | 2 | 32 | 0x64 | 0x74 | 64 |
| 01 01 | V2-16 | 2 | 16 | 0x65 | 0x75 | 32 |
| 01 10 | V2-8 | 2 | 8 | 0x66 | 0x76 | 16 |
| 10 00 | V3-32 | 3 | 32 | 0x68 | 0x78 | 96 |
| 10 01 | V3-16 | 3 | 16 | 0x69 | 0x79 | 48 |
| 10 10 | V3-8 | 3 | 8 | 0x6A | 0x7A | 24 |
| 11 00 | V4-32 | 4 | 32 | 0x6C | 0x7C | 128 |
| 11 01 | V4-16 | 4 | 16 | 0x6D | 0x7D | 64 |
| 11 10 | V4-8 | 4 | 8 | 0x6E | 0x7E | 32 |
| 11 11 | V4-5 | 4 | 5+5+5+1 | 0x6F | 0x7F | 16 |

(vn=00/vl=11, 01/11, 10/11 are not defined.) Manual says "11 formats" on p.89 but lists 13 rows
(12 regular + V4-5); the brief's count of 12 is the usual way to say it.

IMMEDIATE (EE p.123):

| Field | Bits | Meaning |
|---|---|---|
| ADDR | 9:0 | destination VU Mem address in **qwords** (byte address / 16) |
| USN | 14 | 0 = sign-extend 8/16-bit elements, 1 = zero-extend |
| FLG | 15 | VIF1 only: 1 = destination is `VIF1_TOPS + ADDR` (double buffering), 0 = absolute ADDR |

Decompression semantics:
- Elements are consumed little-endian from the data words in the order X, Y, Z, W, vector by
  vector, packed with no gaps: e.g. V3-16 is X1 Y1 Z1 X2 Y2 Z2 … in consecutive 16-bit halves;
  V4-8 is X1 Y1 Z1 W1 X2 … bytes; V2-32 is X1 Y1 X2 Y2 … words. S-n writes the scalar to **all
  four fields**. V2 leaves Z and W **indeterminate**; V3 leaves W indeterminate (unless masked/
  filled, 3.6).
- V4-5: each 16-bit element is `A[15] B[14:10] G[9:5] R[4:0]`; output X = R<<3, Y = G<<3,
  Z = B<<3, W = A<<7 (each in the low bits of a 32-bit field, upper bits 0).
- 8/16-bit elements are sign- or zero-extended per USN; 32-bit elements are copied as-is (they are
  usually floats but the VIF does not care).
- The payload must be padded so its total length is a **multiple of 32 bits** (EE p.89). The next
  VIFcode starts on the next word boundary.
- Packet length in words (EE p.123), where `//` rounds up:
  - WL ≤ CL: `1 + ((32>>vl) * (vn+1) * num) // 32`
  - WL > CL: `1 + ((32>>vl) * (vn+1) * n) // 32` with `n = CL*(num/WL) + limit(num%WL, CL)`,
    `limit(a,max) = a>max ? max : a`.
  Examples (CL≥WL): V4-32 → 1+4·num words; V3-32 → 1+3·num; V4-16 → 1+2·num; V4-8 → 1+num;
  V3-8 → 1+ceil(3·num/4); V4-5 → 1+ceil(num/2).
- VIFn_NUM counts down by one per qword written (EE p.137–138).

### 3.5 STCYCL — skipping write vs filling write (EE p.94, p.127)

VIFn_CYCLE: CL[7:0] = cycle length, WL[15:8] = write length. (Default after reset is not stated;
always send STCYCL before relying on it. CL=WL=1 is the plain contiguous case.)

**Skipping write, CL ≥ WL**: every CL qwords of destination, only the first WL are written; the
other CL−WL are left untouched. Reads `num` vectors, writes `num` qwords. Destination address of
the vector numbered `num` (0-based count written so far):
- FLG=0: `ADDR + CL*(num/WL) + (num%WL)`
- FLG=1: `TOPS + ADDR + CL*(num/WL) + (num%WL)`
Typical use: interleave three streams into an array-of-structures (e.g. CL=3, WL=1 with three
UNPACKs at ADDR, ADDR+1, ADDR+2).

**Filling write, CL < WL**: input is consumed for the first CL qwords of each WL-qword block; the
remaining WL−CL qwords of the block are produced from the Row/Col registers according to MASK
(no input consumed). Reads `CL*(num/WL) + limit(num%WL, CL)` vectors, writes `num` qwords,
destination is contiguous: `ADDR + num` (FLG=0) or `TOPS + ADDR + num` (FLG=1).

The "write cycle" number (1, 2, 3, ≥4) used by the mask is the position within the current
WL block (skipping write) / CL block (filling write).

### 3.6 STMASK — write mask (EE p.95–96, p.128)

VIFn_MASK holds 16 two-bit specifiers m0..m15 (m0 = bits 1:0, m15 = bits 31:30). They are used
only when the UNPACK's **m bit (CMD bit 4 / VIFcode bit 28) is 1**; with m=0 everything behaves
as if all specifiers were 0.

| Write cycle | W field (127:96) | Z (95:64) | Y (63:32) | X (31:0) |
|---|---|---|---|---|
| 1 | m3 | m2 | m1 | m0 |
| 2 | m7 | m6 | m5 | m4 |
| 3 | m11 | m10 | m9 | m8 |
| ≥4 | m15 | m14 | m13 | m12 |

| m[n] | Written value |
|---|---|
| 0 | decompressed input (for V2/V3, Z/W or W are indeterminate input) |
| 1 | Row register for that field: X←R0, Y←R1, Z←R2, W←R3 |
| 2 | Col register for that write cycle: cycle1←C0, 2←C1, 3←C2, ≥4←C3 (same value for every field) |
| 3 | field not written (write-protect) |

Row/Col registers are set with STROW / STCOL (4 words each, X/0 first) and are readable from the
EE as VIFn_R0-3 / VIFn_C0-3 when the VIF is stopped.

### 3.7 STMOD — additive decompression (EE p.97–98, p.129)

VIFn_MODE.MOD[1:0]:

| MOD | Name | Effect per field |
|---|---|---|
| 00 | none | write input |
| 01 | offset | write `input + R[field]`; R unchanged |
| 10 | difference | write `input + R[field]` **and** `R[field] ← input + R[field]` (running sum) |
| 11 | undefined | |

Applies only to fields that are being written "as is" (m=0, or specifier 0); not to V4-5. The
manual writes the operation as `Row + dV` and does **not** say whether the add is integer or
single-precision float (other PS2 documentation describes it as a float add; verify on hardware
before relying on it for integer data). In difference mode with V2/V3 formats, mask the
indeterminate Z/W fields (specifier ≠ 0) or R2/R3 get garbage.

### 3.8 Double buffering on VIF1 (EE p.99–101, p.105, p.132–135)

Registers: VIF1_BASE[9:0], VIF1_OFST[9:0], VIF1_TOPS[9:0] (where the VIF writes), VIF1_TOP[9:0]
(what the VU reads with XTOP), VIF1_STAT.DBF.
1. `BASE b` then `OFFSET o` → buffers at b and b+o; OFFSET also sets DBF←0 and TOPS←BASE.
   (EE p.133 says "VIF1_BASE is transferred to VIF1_TOP" under OFST; EE p.105 and p.135 say TOPS.
   Trust TOPS: TOP only changes at activation.)
2. `MPG` the microprogram (it fetches its data pointer with XTOP each run).
3. `UNPACK … FLG=1` writes at TOPS+ADDR.
4. `MSCAL`/`MSCALF`/`MSCNT` → TOP←TOPS, DBF flips, TOPS←(DBF ? BASE+OFST : BASE). The program
   works on TOP while the VIF fills the other half.
ITOP/ITOPS are the same latch mechanism for a user value (set with the ITOP code, read with
XITOP), on both VIFs; VU0's XITOP returns only the low 8 bits (EE p.130).

The hardware mechanism is strictly two-way. For a three-buffer scheme (as the project plans) use
FLG=0 absolute addresses chosen by the EE, or pass the buffer index/address via ITOP, rather than
the DBF toggle. (Inference, not manual text.)

### 3.9 VU Mem address limits

ADDR, BASE, OFST, TOP(S), ITOP(S) are 10 bits = 0..1023 qwords = VU Mem1 exactly. On VU0 only
0..255 are real; 256..1023 alias the mirrors (EE p.84).

### 3.10 Alignment rules inside a VIF packet (EE p.88–89)

- **MPG** payload is 64-bit instructions and must be **64-bit aligned**: the MPG code must sit in
  word 1 or word 3 of a qword, so the first instruction starts on the next 64-bit boundary
  (patterns on EE p.88: `[-][-][-][MPG]` then instructions from the next qword, or
  `[-][MPG]` then instructions in the upper half of the same qword). Insert a NOP so the MPG code
  lands on an odd word. (Verified against the figure on EE p.88; an earlier version of this note
  had it the other way round.)
- **DIRECT / DIRECTHL** payload is 128-bit GS data and must be **128-bit aligned**: the code must be
  the **last word (bits 127:96) of a qword** so the GIFtag starts on the next qword boundary
  (pattern on EE p.88). Pad with up to three NOPs before it.
- **UNPACK** payload: 32-bit aligned, total padded to a multiple of 32 bits.
- STMASK/STROW/STCOL payloads are plain words, no alignment beyond 32 bits.
- The whole DMA packet is qword granular; the last qword is padded with NOPs (0x00000000 words
  are NOPs, convenient).

### 3.11 VIF stall conditions and interrupts (EE p.28, p.87, p.140–146)

The VIF stalls (stops consuming its FIFO; the DMA channel then backs up) when:
- waiting on the VU E-bit (FLUSHE, FLUSH, FLUSHA, MSCAL, MSCALF, MSCNT, MPG) — STAT.VEW;
- waiting on the GIF (FLUSH, FLUSHA, MSCALF, DIRECT, DIRECTHL while GIF busy) — STAT.VGW (VIF1);
- after a VIFcode with i=1 (interrupt stall, STAT.VIS + INT) unless VIFn_ERR.MII=1 masks it —
  the interrupt still fires on INTC (INT_VIF0/1);
- VIFn_FBRST.STP written (stops after the current code, STAT.VSS) or FBK (force break, VFS);
- error: ER0 DMAtag mismatch (broken, mask with ME0=1) or ER1 undefined VIFcode (mask with ME1=1 →
  treated as NOP).
Recovery: write VIFn_FBRST.STC=1 to cancel the stall and clear VSS/VFS/VIS/INT/ER0/ER1. Full
reset: VIFn_FBRST.RST=1 resets the VIF including its FIFO (the DMA channel must be stopped
separately, 2.14).

### 3.12 VIF registers (EE p.124–146)

All VIF registers are **readable only while the VIF is stopped**; from the EE they are read-only
except VIFn_MARK (r/w), VIFn_ERR (r/w), VIFn_FBRST (w) and VIF1_STAT.FDR.

**VIFn_STAT** (EE p.140, p.143–144)

| Field | VIF0 bits | VIF1 bits | Meaning |
|---|---|---|---|
| VPS | 1:0 | 1:0 | 00 idle, 01 waiting for data after a VIFcode, 10 decoding a VIFcode, 11 decompressing/transferring data |
| VEW | 2 | 2 | 1 = waiting for VU E-bit (VU is executing) |
| VGW | – | 3 | 1 = waiting for GIF (FLUSH/FLUSHA/DIRECT/DIRECTHL/MSCALF while GIF busy) |
| MRK | 6 | 6 | MARK code seen; cleared by EE write to VIFn_MARK |
| DBF | – | 7 | double-buffer flag: 0 TOPS=BASE, 1 TOPS=BASE+OFFSET |
| VSS | 8 | 8 | stalled by FBRST.STP |
| VFS | 9 | 9 | stalled by FBRST.FBK |
| VIS | 10 | 10 | stalled by i-bit |
| INT | 11 | 11 | i-bit VIFcode detected |
| ER0 | 12 | 12 | DMAtag mismatch error (unreliable, see below) |
| ER1 | 13 | 13 | undefined VIFcode error |
| FDR | – | 23 | VIF1 FIFO direction: 0 memory→VIF1, 1 VIF1→memory (GS readback). r/w |
| FQC | 27:24 | 28:24 | qwords in the VIF FIFO: 0..8 (VIF0), 0..16 (VIF1) |

**VIFn_FBRST** (write-only, EE p.141, p.145): RST[0] reset VIF incl. FIFO; FBK[1] force break;
STP[2] stop after current VIFcode; STC[3] stall cancel + clear VSS/VFS/VIS/INT/ER0/ER1.

**VIFn_ERR** (EE p.142, p.146): MII[0] 1 = mask i-bit interrupt; ME0[1] 1 = ignore DMAtag mismatch;
ME1[2] 1 = treat undefined VIFcode as NOP. Errata text: "Due to a failure in determining DMAtag
Mismatch error, setting ME0 bit to 0 may generate an error even though a correct packet has
been transmitted. Set the ME0 bit to 1 when using it. In V3_16 format, set the ME1 bit to 1."
(The VIF1_STAT page says "VIF0_ERR.ME0" — a typo for VIF1_ERR.) **So: write ME0=1 on both VIFs
at init; also ME1=1 if you use V3-16.**

Other registers: VIFn_MARK[15:0]; VIFn_CYCLE CL[7:0] WL[15:8]; VIFn_MASK m0..m15; VIFn_MODE
MOD[1:0]; VIFn_NUM[7:0] (remaining qwords/dwords/qwords for UNPACK/MPG/DIRECT); VIFn_CODE = last
VIFcode (CMD[31:24], NUM[23:16], IMM[15:0]); VIFn_ITOP/ITOPS[9:0]; VIF1_BASE/OFST/TOP/TOPS[9:0];
VIFn_R0-3, C0-3 32-bit.

### 3.13 Resetting VIF1 and recovering from a wedged state

Combining EE p.62, p.141–146: (1) hold the DMAC via D_ENABLEW and clear D1_CHCR.STR per 2.14,
(2) write VIF1_FBRST.RST=1 (flushes the VIF1 FIFO and state), (3) if the GIF is also stuck, write
GIF_CTRL.RST=1 (EE p.162), (4) re-send STCYCL/STMASK/STMOD/BASE/OFFSET since their state is gone,
(5) re-program VIF1_ERR.ME0=1. For a mere i-bit or STP stall, STC alone resumes. The VU itself is
stopped/reset through COP2 control registers (VU User's Manual), not through the VIF.

---

## 4. GIF (ch. 7)

### 4.1 Paths (EE p.148)

| Path | Source | Trigger | Notes |
|---|---|---|---|
| PATH1 | VU Mem1 | VU1 `XGKICK vi` (address in qwords) | highest priority. XGKICK **stalls** if a previous PATH1 transfer is still running; one XGKICK is **queued** if PATH2/PATH3 is busy, a second queued one stalls |
| PATH2 | VIF1 FIFO | VIFcode DIRECT / DIRECTHL | also used for GS→memory image readback |
| PATH3 | main bus | DMA channel 2 (GIF) from RAM or SPR | lowest priority; IMAGE data can be sent intermittently |

The GIF FIFO (0x1000_6000, write-only from the EE) is the PATH3 entry; the EE Core could write
qwords to it directly but the manual only describes DMA use.

### 4.2 Arbitration and timing (EE p.149)

- Priority PATH1 > PATH2 > PATH3. **Switching is evaluated only when a GS packet ends (GIFtag with
  EOP=1)**; the GIF then serves the highest-priority pending request. A path owns the GIF for the
  whole GS packet.
- Exception: PATH3 in **intermittent mode** (IMT=1) with IMAGE data re-arbitrates after every
  8-qword slice, yielding to PATH1 and to PATH2-by-DIRECT (not DIRECTHL).
- Each arbitration costs 1 idle cycle at 147.456 MHz; a GIFtag whose PRIM is not output (PRE=0, or
  REGLIST/IMAGE mode) also costs 1 idle cycle.

### 4.3 PATH3 masking (EE p.109, p.149, p.163–164)

Two independent masks: VIF1 `MSKPATH3` (IMM bit 15 = 1 mask; takes effect from the next data
block) and `GIF_MODE.M3R` (takes effect when the current transmission ends). PATH3 can be selected
only when **both** are clear. Each mask can only be cleared by the thing that set it. Status is
visible as GIF_STAT.M3P (VIF mask) and GIF_STAT.M3R.

### 4.4 GS packet and GIFtag (EE p.150–151)

A **GS primitive** = GIFtag + data; a **GS packet** = one or more primitives, the last with EOP=1.
GIFtags and data must be **qword aligned**. For PATH2/PATH3 the VIFcode/DMAtag precede the packet.

GIFtag (128 bits):

| Field | Bits | Meaning |
|---|---|---|
| NLOOP | 14:0 | repeat count. Data size: PACKED = NREG×NLOOP qwords; REGLIST = NREG×NLOOP dwords; IMAGE = NLOOP qwords |
| EOP | 15 | 1 = last primitive of the GS packet |
| – | 45:16 | unused |
| PRE | 46 | 1 = write PRIM field to the GS PRIM register before the data |
| PRIM | 57:47 | 11-bit value for the PRIM register |
| FLG | 59:58 | 00 PACKED, 01 REGLIST, 10 IMAGE, 11 disabled (behaves as IMAGE) |
| NREG | 63:60 | number of register descriptors in REGS; **0 means 16** |
| REGS | 127:64 | up to 16 4-bit descriptors, first in bits 67:64, applied from least significant upward |

**NLOOP = 0**: nothing is output and every field except EOP is ignored (a useful EOP-only
terminator). PRE/PRIM are honoured only in PACKED mode. The GIF's internal Q register is reset to
1.0 each time a GIFtag is read (EE p.153).

### 4.5 Register descriptors (EE p.152)

| Code | Name | GS register | Packed data used |
|---|---|---|---|
| 0x0 | PRIM | 0x00 | see 4.6 |
| 0x1 | RGBAQ | 0x01 | see 4.6 |
| 0x2 | ST | 0x02 | see 4.6 |
| 0x3 | UV | 0x03 | see 4.6 |
| 0x4 | XYZF2 | 0x04, or 0x0C (XYZF3) when ADC=1 | see 4.6 |
| 0x5 | XYZ2 | 0x05, or 0x0D (XYZ3) when ADC=1 | see 4.6 |
| 0x6 | TEX0_1 | 0x06 | low 64 bits as-is |
| 0x7 | TEX0_2 | 0x07 | low 64 bits |
| 0x8 | CLAMP_1 | 0x08 | low 64 bits |
| 0x9 | CLAMP_2 | 0x09 | low 64 bits |
| 0xA | FOG | 0x0A | see 4.6 |
| 0xB | – | reserved | |
| 0xC | XYZF3 | 0x0C | low 64 bits |
| 0xD | XYZ3 | 0x0D | low 64 bits |
| 0xE | A+D | address in bits 71:64 | low 64 bits → that register |
| 0xF | NOP | – | qword consumed, nothing output |

### 4.6 PACKED mode (EE p.153–158)

Operation: (1) if PRE=1 output PRIM; (2) consume one qword per descriptor, packing it as below, for
NREG descriptors; (3) repeat NLOOP times. One qword in → one 64-bit register write out.

| Descriptor | Input qword bit positions | Output register (64 bits) |
|---|---|---|
| PRIM 0x0 | PRIM[10:0] | PRIM[10:0] |
| RGBAQ 0x1 | R[7:0], G[39:32], B[71:64], A[103:96] | R[7:0], G[15:8], B[23:16], A[31:24], Q[63:32] = GIF's internal Q (from the last ST; initial 1.0) |
| ST 0x2 | S[31:0], T[63:32], Q[95:64] (floats) | S[31:0], T[63:32]; Q is latched internally for the next RGBAQ |
| UV 0x3 | U[13:0], V[45:32] (unsigned 10.4 fixed) | U[13:0], V[29:16] |
| XYZF2 0x4 | X[15:0], Y[47:32] (signed 12.4 fixed), Z[91:68] (24-bit uint = bits 27:4 of word 2), F[107:100] (8-bit = bits 11:4 of word 3), ADC[111] | X[15:0], Y[31:16], Z[55:32], F[63:56]; written to XYZF2 if ADC=0 (drawing kick) or XYZF3 if ADC=1 (no kick) |
| XYZ2 0x5 | X[15:0], Y[47:32], Z[95:64] (32-bit uint), ADC[111] | X[15:0], Y[31:16], Z[63:32]; XYZ2 if ADC=0, XYZ3 if ADC=1 |
| FOG 0xA | F[107:100] (integer part of a 4-bit-fraction fixed value at bits 11:0 of word 3) | F[63:56] |
| TEX0_x, CLAMP_x, XYZF3, XYZ3 | bits 63:0 | bits 63:0 |
| A+D 0xE | ADDR[71:64] (GS register number), DATA[63:0] | DATA → register ADDR |
| NOP 0xF | – | nothing |

Notes: in XYZF2, Z is taken from bits [27:4] of word 2 and F from bits [11:4] of word 3 ("the
upper 28 bits are retrieved from each 32-bit input", EE p.154), i.e. the GIF discards 4 fraction
bits from Z and F just as X/Y carry 4 fraction bits — so one FTOI4 over an (x, y, z, f) vector
produces the right packed qword, with ADC written into bit 15 of word 3.
**Erratum (EE p.155): when PATH1 and PATH3 run in parallel, do not use A+D packing on PATH3 —
the GS may hang.** The examples on EE p.156–158 show the canonical patterns: NREG=1
REGS=A+D NLOOP=n for register setup; NREG=4 REGS={RGBAQ,XYZF2,XYZF2,XYZF2} PRE=1 NLOOP=tris for
flat triangles; NREG=3 REGS={ST,RGBAQ,XYZF2} PRE=1 NLOOP=verts for a textured strip.

### 4.7 REGLIST mode (EE p.159)

Data after the tag is a stream of 64-bit values already in GS register format, two per qword
(low dword first). Dword k goes to the register named by descriptor k mod NREG. Total dwords =
NREG×NLOOP; **if that is odd, the high dword of the last qword is discarded** (still occupies
space). A+D descriptors act as NOP. PRE/PRIM are ignored (1 idle cycle). Useful for pre-packed
vertex streams: half the bandwidth of PACKED for RGBAQ/XYZ2.

### 4.8 IMAGE mode (EE p.160)

Each qword's low then high dword is written to the GS HWREG (address 0x54), NLOOP qwords in
total. REGS/NREG/PRIM/PRE ignored (1 idle cycle). Used for texture upload after a
BITBLTBUF/TRXPOS/TRXREG/TRXDIR setup sent in PACKED A+D mode.

### 4.9 GIF registers (EE p.161–171)

**GIF_CTRL** (w, EE p.162): RST[0] 1 = reset GIF to initial state; PSE[3] 1 = pause transfers (and
make the debug registers readable), 0 = resume.

**GIF_MODE** (w, EE p.163): M3R[0] 1 = mask PATH3 (after the current transmission); IMT[2] 1 =
intermittent PATH3 IMAGE transfers every 8 qwords. NB: 7.1.3 (EE p.149) says IMT is "specified in
the IMT field of the GIF_STAT register" — GIF_STAT is read-only; the writable bit is
GIF_MODE.IMT and GIF_STAT.IMT just reflects it.

**GIF_STAT** (r, EE p.164)

| Field | Bits | Meaning |
|---|---|---|
| M3R | 0 | PATH3 masked by GIF_MODE.M3R |
| M3P | 1 | PATH3 masked by VIF1 MSKPATH3 |
| IMT | 2 | intermittent mode active |
| PSE | 3 | paused by GIF_CTRL.PSE |
| IP3 | 5 | a PATH3 transfer has been interrupted (intermittent mode) |
| P3Q | 6 | PATH3 request queued |
| P2Q | 7 | PATH2 request queued |
| P1Q | 8 | PATH1 request queued |
| OPH | 9 | 1 = currently outputting |
| APATH | 11:10 | 00 idle, 01 PATH1, 10 PATH2, 11 PATH3 in progress |
| DIR | 12 | 0 EE→GS, 1 GS→EE |
| FQC | 28:24 | qwords in the GIF FIFO, 0..16 |

"GIF idle" for synchronisation purposes = OPH=0, APATH=00, P1Q=P2Q=P3Q=0, FQC=0.

**GIF_TAG0..3** (r, paused only, EE p.165–168): the GIFtag most recently read, 32 bits each:
TAG0 = NLOOP[14:0], EOP[15], tag[31:16]; TAG1 = tag[45:32] in [13:0], PRE[14], PRIM[25:15],
FLG[27:26], NREG[31:28]; TAG2 = REGS low (tag 95:64); TAG3 = REGS high (tag 127:96).

**GIF_CNT** (r, paused only, EE p.169): LOOPCNT[14:0] remaining loops (counts down from NLOOP);
REGCNT[19:16] descriptor index in progress (1 = first/least-significant … 15, 0 = the 16th);
VUADDR[29:20] VU Mem address being fetched (PATH1). REGCNT is meaningless in IMAGE mode.

**GIF_P3CNT** (r, paused only, EE p.170): P3CNT[14:0] = LOOPCNT at the moment a PATH3 IMAGE
transfer was interrupted; not updated on resume.

**GIF_P3TAG** (r, paused only, EE p.171): LOOPCNT[14:0] and EOP[15] of the last GIFtag read on
PATH3; valid only during PATH3 IMAGE transfers.

---

## 5. Appendix 9.1 — data-flow models (EE p.210–217)

**9.1.1 Graphics data flow.** Geometry is split into *patterned* work (control points + matrices,
perspective, lighting, curved surfaces — VPU1, "simple stream") and *non-patterned* work (CPU-
driven physics/AI-dependent geometry — EE Core + VPU0 as coprocessor, "complex stream"). Each
stream produces display lists for its own GS context.

**9.1.2 Example 1 — macro-serial VPU0→VPU1.** EE Core + VPU0 produce control points and matrices
into scratchpad; fromSPR (Normal) dumps them to main memory, and VIF1 (Source Chain) pulls them
into VU1, which builds the display list and XGKICKs it. The two DMAs are coupled by **stall
control fromSPR → VIF1** so VIF1 never reads ahead of what fromSPR has written.

**9.1.3 Example 2 — macro-parallel.** VPU1 generates its patterned display list; concurrently
the EE Core + VPU0 generate a complex display list *and* the matrices for VPU1. The CPU-side
display list is low priority so it is buffered through an **MFIFO: fromSPR → ring → GIF**
(ch2 in Source Chain). Channels: fromSPR Normal, VIF0 Source Chain, VIF1 Source Chain, GIF Source
Chain.

**9.1.4 Example 3 — coprocessor style.** Everything passes through the EE Core and the main bus:
flexible but the lowest performance. Same channel set as 9.1.3 with the fromSPR→GIF MFIFO.

**9.1.5–9.1.7 Image flow.** MPEG bit stream arrives via SIF0 (Normal/Destination Chain) into a
double buffer, toIPU/fromIPU (Normal) decode it, and the decoded macroblocks are referenced from
the GIF display list by `ref` tags; **stall control fromIPU → GIF** keeps the GIF from reading an
unfinished macroblock. With motion compensation (9.1.6) the EE Core does MC via toSPR/fromSPR
(Normal/Interleave) and sends the result back to the IPU for CSC. 9.1.7 composes images with
multimedia instructions, using Interleave mode on both SPR channels.

**9.1.8 Data transfer to VPU1** (the one closest to this project). Two display lists are kept in
main memory and **double buffered across frames**: while DisplayList0 is being DMA'd to VPU1,
the EE Core writes DisplayList1 for the next frame. Each list is a source-chain of DMAtags for
channel 1: a `NEXT` tag at the head (context), then per object `REF` tags pointing at **shared,
unchanging data** (vertex blocks of Object0..4, Program0..3 for MPG, texture images) interleaved
with small inline `cnt` packets holding the per-frame **matrix**. Because everything static is
referenced rather than copied, building a frame's list only means rewriting the matrices (and the
tag addresses). If the microprogram for an object is not resident it is sent (MPG via a REF'd
program block) before that object's vertices; if a texture is not resident in GS memory it is sent
before the objects that use it, and when it comes from the IPU or SBUS it is synchronised with
**stall control**. Since VPU1 sits idle during image transfer, the list uses the **tag PCE bits**
to suspend other DMA channels so the texture goes through as fast as possible. The figure also
shows an "Object Database" in memory that both lists point into — the shared-primitive CALL/RET
idea of the project is the same pattern with `call`/`ret` instead of `ref`.

---

## 6. Packet skeleton for this project (derived from the above, not a manual example)

DMA channel 1 (VIF1), Source Chain, TTE=1, TIE=0, with CALL/RET for shared geometry:

```
qword 0   DMAtag cnt  QWC=n      | VIFcode words in bits 127:64: [STCYCL CL=1 WL=1][NOP]
qword 1.. n qwords: VIF packet(s): UNPACK V4-32 FLG=1 ADDR=0 NUM=4 (matrix), pad NOPs to qword
qword     DMAtag call QWC=0 ADDR=shared_torus  | [NOP][NOP]
            shared_torus: DMAtag cnt QWC=m | [UNPACK ...][...] ... DMAtag ret QWC=0 | [MSCAL addr/8][NOP]
qword     DMAtag end  QWC=0 | [FLUSH][NOP]      (or refe / ret)
```

Rules the skeleton relies on: QWC never counts the tag; each tag's upper 64 bits are the first two
VIF words of that packet (TTE=1); call depth ≤ 2; the MSCAL at the end of a shared block waits
for the previous program and flips TOPS/DBF; the GIFtag the VU builds for XGKICK must be qword
aligned in VU Mem and end with EOP=1 so PATH2/PATH3 can get in between kicks.

---

## 7. Rules that bite

DMAC
1. Addresses are physical and qword aligned; no TLB, **no cache snooping** — write back the D-cache
   (or use uncached writes) before kicking, and invalidate before reading DMA'd data (EE p.41).
2. **QWC=0 kick in Normal/Interleave mode fails** (EE p.79–80). In chain mode QWC=0 is fine and
   means "go straight to the tag at TADR".
3. Dn_CHCR fields other than STR are writable **only while stopped**; make STR=1 the last write
   (EE p.74).
4. Writing STR=0 alone may not stop a channel; use the D_ENABLEW hold procedure with ≥2 uncached
   reads in between, and restore CHCR[31:16] before resuming a chain (EE p.62).
5. D_STAT status bits clear on write-1; **mask bits toggle on write-1** (EE p.65). BEIS is
   unmaskable.
6. Slice channels (everything but SPR) move 8-qword **address-aligned** slices; unaligned buffers
   cost an extra slice/arbitration (EE p.44). Stall control is also 8-qword granular and never
   releases a trailing fragment < 8 qwords (EE p.52).
7. `refs` only on VIF1/GIF/SIF1; `call`/`ret` only on VIF0/VIF1/GIF; `cnts` only on SIF0/fromSPR
   (EE p.46, p.48). Call stack depth 2: a third `call` aborts the channel **without transferring
   that packet**; `ret` on an empty stack ends the transfer (EE p.55).
8. Only the low 64 bits of a DMAtag are interpreted; bits 127:64 are what the device sees first
   when TTE=1 (EE p.59, p.86). TTE is source-chain only.
9. The tag IRQ bit does nothing unless CHCR.TIE=1 (EE p.74).
10. Do not run ch1 source chain with TTE=1 at the same time as ch9 source chain with TTE=0 —
    may stall (EE p.80).
11. MFIFO: ring size power of two, base aligned to size; never change D_RBOR/D_RBSR while draining;
    drain uses only cnt/ref/refs/refe/end; never end a source write on ref/refs/refe (hang without
    MEIS) — append `cnt QWC=0`, replace `refe` with `ref`+`end` (EE p.57, 68–69).
12. Only one stall-control pair; SIF0→SIF1 is not allowed; seed D_STADR yourself when the source is
    in destination-chain mode (EE p.51–54).
13. fromSPR/toSPR to VU memory (0x1100_xxxx) works in Normal mode only (EE p.42).
14. PCE-by-tag cannot prioritise among SIF channels (deadlock) (EE p.54).
15. Undefined tag IDs stop the channel (EE p.55); a bus error (address outside RAM) stops it with
    BEIS (EE p.56).

VIF
16. NUM=0 means 256 (UNPACK/MPG); DIRECT/DIRECTHL IMM=0 means 65536 (EE p.88, p.120–122).
17. UNPACK ADDR is in qwords, MPG/MSCAL/MSCALF addresses in dwords (/8) (EE p.84–85, p.114, p.120).
18. MPG code must be on an odd word (1 or 3); DIRECT/DIRECTHL code must be in the top word of a qword
    so its payload is qword aligned; UNPACK payload padded to 32-bit multiple (EE p.88–89).
19. An i=1 VIFcode stalls the VIF after executing (MARK excepted) until FBRST.STC is written;
    VIFn_ERR.MII only masks the interrupt, not the stall (EE p.87, p.142).
20. MSCAL/MSCNT/MSCALF/MPG all wait for the previous microprogram's E-bit; MSCALF and FLUSH also
    wait for PATH1+PATH2 GIF output, FLUSHA for PATH3 too. FLUSH can miss an XGKICK issued with
    the E-bit while a previous kick is still draining (EE p.111–116, p.120).
21. UNPACK with FLG=1 on VIF0 is meaningless (no TOPS). On VIF1, OFFSET resets DBF and TOPS;
    every MSCAL/MSCALF/MSCNT flips DBF — an extra MSCNT changes which buffer the next UNPACK hits
    (EE p.105, p.135).
22. The mask matrix is only consulted when the UNPACK's m bit is set; in difference mode mask the
    indeterminate Z/W fields of V2/V3 data or the Row registers get polluted (EE p.95–97).
23. Filling write (CL<WL) consumes less input than NUM: compute the packet length with the
    `n = CL*(num/WL)+limit(num%WL,CL)` formula (EE p.94, p.123).
24. Set VIFn_ERR.ME0=1 at init (DMAtag-mismatch detector is broken); set ME1=1 when using V3-16
    (EE p.142, p.146).
25. VIF registers readable only when the VIF is stopped; VU Mem1/MicroMem1 are EE-accessible only
    when VU1, VIF1 and GIF are all stopped (EE p.85, p.124).
26. VU0's XITOP returns only 8 bits of ITOP (EE p.130).
27. MSKPATH3 takes effect from the next data block; GIF_MODE.M3R after the current transmission;
    PATH3 transfers only when both masks are clear and each must be cleared by its own setter
    (EE p.109, p.149, p.163).

GIF
28. GIFtag and data must be qword aligned (EE p.150). NREG=0 means 16 descriptors; NLOOP=0
    outputs nothing and only EOP is honoured (EE p.151).
29. Paths switch only at GS-packet boundaries (EOP=1), except PATH3 IMAGE in intermittent mode
    (8-qword slices, yields to PATH1 and DIRECT but not DIRECTHL) (EE p.149). An XGKICK stalls if
    PATH1 is still busy; at most one is queued behind PATH2/PATH3 (EE p.148).
30. REGLIST: A+D acts as NOP, PRE/PRIM ignored, odd dword count discards the high half of the last
    qword (EE p.159). IMAGE: everything except NLOOP/EOP ignored (EE p.160).
31. Q for RGBAQ comes from the last ST in the same primitive; it resets to 1.0 at every GIFtag
    (EE p.153).
32. XYZF2/XYZ2 packed input: X[15:0], Y[47:32], Z at bits 91:68 (XYZF2) or 95:64 (XYZ2), F at
    107:100, ADC at bit 111 — ADC=1 redirects to XYZF3/XYZ3 (no drawing kick) (EE p.154–155).
33. Do not use A+D packing on PATH3 while PATH1 is active in parallel — possible GS hang
    (EE p.155).
34. GIF_TAG0-3, GIF_CNT, GIF_P3CNT, GIF_P3TAG are readable only while paused via GIF_CTRL.PSE
    (EE p.161).
35. 1 idle GIF cycle per arbitration and per GIFtag that does not output PRIM (EE p.149).

Memory map
36. I/O registers are 32-bit word-access only; FIFOs qword-access only; GS privileged registers
    64-bit LD/SD only (EE p.21, p.26).
37. Physical 0x2000_0000–0x3FFF_FFF0 and 0x8000_0000+ bus-error; so do 0x1101_0000–0x11FF_FFF0 and
    0x1201_0000–0x13FF_FFF0 (EE p.20, p.25, p.26).
38. DMAC interrupts arrive on INT1, not through INTC (EE p.28).

# VU1 micro-mode programming reference

Scope: everything a microcode author needs to write VU1 programs for the procedural-rendering project
(instancing procedurally generated meshes through VU1: VIF1 UNPACK of per-instance header matrices,
triple-buffered output, GIF tags in VU Mem, XGKICK to the GS via PATH1).

Primary source: Sony *VU User's Manual* version 6.0 (April 2002), cited as (VU p.NN) by **PDF page
number**; in this manual PDF page numbers equal the printed footer numbers. Secondary: *EE User's
Manual* v6.0 (cited EE p.NN by printed page) for VIFcode behaviour seen from the VU side, and the
community *PlayStation 2 Vector Unit Instruction Manual* (BigBoss/Jules, 2003), which turned out to be an
encoding-only reference and adds nothing on timing. Where this file says "inference" or "own
construction" the statement is not in the manual and should be treated accordingly.

Conventions:

* `VFnn`, `VInn` as in the manual (assemblers also accept `vfNN`/`viNN`). Fields are `x y z w`; `x` is
  bits 31:0 of the 128-bit register, `w` is bits 127:96 (little-endian field order) (VU p.32).
* Upper and lower halves of one 64-bit instruction word are written side by side: `UPPER | LOWER`.
* "slot n" = the n-th 64-bit instruction word issued. Pipeline stages of the FMAC-type pipeline are
  M T X Y Z S (VU p.45): M = fetch from Micro Mem, T = read registers, X/Y/Z = execute, S = write back
  and set flags. An instruction in slot n has M in cycle n, T in n+1, ..., S in n+5 when nothing stalls.
* **Latency L** (as used in the manual's 7.4 table, VU p.365-367) means: the instruction in slot n+L is
  the first that can consume the result without stalling (for interlocked registers) or that sees the
  new value (for the non-interlocked Q, P and flags). **Throughput T** means the same unit accepts another
  instruction in slot n+T without a resource stall. Both were checked against the manual's cycle charts
  (VU p.45-49); see section 5.

---

## 1. VPU structure, VU0 vs VU1, execution states

### 1.1 VU0 vs VU1

| Property | VU0 (in VPU0) | VU1 (in VPU1) | Source |
|---|---|---|---|
| Role | COP2 of the EE core; "non-stationary" geometry helper | Stand-alone; "background stationary" geometry, pre-processor of the GS | VU p.15, 23 |
| Micro Mem (instruction memory) | 4 KB (0x000-0xFF8, 512 instructions) | 16 KB (0x0000-0x3FF8, 2048 instructions) | VU p.19 |
| VU Mem (data memory) | 4 KB (0x000-0xFF0, 256 qwords) | 16 KB (0x0000-0x3FF0, 1024 qwords) | VU p.18 |
| Execution modes | Micro mode and macro mode (COP2 instructions) | Micro mode only ("does not have macro mode") | VU p.20, 220 |
| EFU (elementary function unit, P register) | not mounted | mounted | VU p.17, 20 |
| GIF connection / `XGKICK` | no | yes (PATH1) | VU p.15, 196 |
| `XTOP` | not available | available | VU p.198 |
| `XITOP` | available (lower 8 bits of VIF0_ITOP, zero-extended) | available (lower 10 bits of VIF1_ITOP, zero-extended) | VU p.197 |
| VU1 register window | VU1 VF/VI/control registers are mapped into **VU0's** VU Mem at 0x4000-0x43FF (readable/writable only while VU1 (and for control regs also the GIF) is stopped) | - | VU p.18, 221-223 |
| How a microprogram is started | `VCALLMS`/`VCALLMSR` macro instructions; VIF0 `MSCAL`/`MSCALF`/`MSCNT`; `CMSAR0`+`VCALLMSR` | write to `CMSAR1` (CCR[2,31]) from the Stop state; VIF1 `MSCAL`/`MSCALF`/`MSCNT` (normal case) | VU p.21, 23, 53 |
| EE-side memory map (only usable while the VU is stopped) | MicroMem0 0x1100_0000-0x1100_0FF0, VUMem0 0x1100_4000-0x1100_4FF0 | MicroMem1 0x1100_8000-0x1100_BFF0, VUMem1 0x1100_C000-0x1100_FFF0 | VU p.55 |
| Instruction count | micro: 127; macro: 90 | micro: 127 | VU p.20 |

The VU1 register window in VU Mem0 (VU p.221-223): VF00-VF31 at 0x4000-0x41F0 (one qword each, w z y x
high to low), VI00-VI15 at 0x4200-0x42F0 (low 16 bits of the qword), status flag 0x4300, MAC flag 0x4310,
clipping flag 0x4320, R 0x4340, I 0x4350, Q 0x4360, P 0x4370, TPC 0x43A0. This is a debug path; the
manual says to transfer data through VIF in ordinary cases (VU p.362).

### 1.2 Execution units (VU p.16-17, 31)

Each 64-bit instruction word pairs one **upper** instruction (bits 63:32) with one **lower** instruction
(bits 31:0); up to six units can execute concurrently.

| Unit | Side | Function | Notes |
|---|---|---|---|
| FMACx, FMACy, FMACz, FMACw | upper | 4 parallel floating-point add/sub/mul/mul-add units, one per field | Latency unified at 4 cycles. |
| FDIV | lower | floating divide / square root / reciprocal square root; scalar in, result in **Q** | Self-timed; a second FDIV instruction while one is executing stalls. |
| LSU | lower | 128-bit loads/stores between VF and VU Mem with x/y/z/w masks; two addressing forms: base VI + 11-bit offset, or base VI with post-increment/pre-decrement by 1 qword | Also 16-bit integer load/store of one field. |
| IALU | lower | 16-bit integer add/sub/and/or on VI registers | Latency 1. Used for loop counters and addresses. |
| BRU | lower | branches: PC-relative with 11-bit immediate (reach +-8 KB = +-1024 instructions), or register-indirect `JR`/`JALR` | Conditional branches compare one or two VI registers; float conditions go through flag-test instructions into a VI first. |
| RANDU | lower | M-sequence random numbers, 23-bit R register, p(x) = x^23 + x^5 + 1; produces floats in +1.0 < r < +2.0 (+1.0 never appears; seed 0 yields only +1.0) | |
| EFU | lower, **VU1 only** | exp, sin, atan, length, reciprocal etc.; scalar or vector in, scalar result in **P** | Latency varies per function; a second EFU instruction while one is executing stalls. |

### 1.3 Execution modes (VU p.20)

* **Micro mode**: the VU runs 64-bit LIW microprograms from its Micro Mem as a stand-alone processor.
  VU1 only ever runs in this mode; VU0 can too. 127 instructions: upper + lower may be specified in the
  same word; EFU and external-unit control instructions are VU1 only.
* **Macro mode** (VU0 only): the EE core issues 32-bit COP2 instructions (`VADD` etc., one upper *or*
  one lower-equivalent per instruction, never both), plus `VCALLMS`/`VCALLMSR` to start a micro
  subroutine, and COP2 transfer instructions (`QMTC2`, `CTC2`, `LQC2`, ...). Covered in another file.

### 1.4 Operation states and transitions (VU p.21-22, Figure 1-3)

| State | Meaning | Enters from | Leaves to |
|---|---|---|---|
| **Ready** | Idle. Accepts micro-subroutine start-up from the EE core (VU0) or the VIF, macro instructions and COP2 transfers. | power-on; reset (control registers initialised); Run on E-bit termination or end of a macro instruction | Run (start-up / macro instruction); Stop (ForceBreak) |
| **Run** | Executing a micro subroutine (or macro instruction). The EE core **stalls** if it issues a micro start-up or macro instruction; COP2 transfers stall or not according to their interlock spec (M bit, section 3.3). | Ready or Stop on start-up | Ready (E bit, macro instruction end); Stop (D bit, T bit, ForceBreak) |
| **Stop** | Debug halt. Accepts micro start-up and COP2 transfers from the EE core; a macro instruction is **indeterminate**; **cannot be started by the VIF**. | Run via D/T bit or ForceBreak; Ready via ForceBreak | Run (`VCALLMS`/`VCALLMSR`, or a write to `CMSAR1`); Ready (reset). ForceBreak in Stop: no change. |

"From the point of view of the VIF, there is no difference between the Run state and the Stop state"
(VU p.21) - i.e. a VIF `MSCAL` queued behind a D/T-bit-stopped VU1 waits until the EE restarts it via CMSAR1.

Related control bits (FBRST, VPU-STAT; CCR[2,28] and CCR[2,29], accessible with CTC2/CFC2 on the EE):
FBRST bits (VU p.203): FB0/RS0/DE0/TE0 at bits 0-3 for VU0, FB1/RS1/DE1/TE1 at bits 8-11 for VU1:
FBn = write 1 to Force Break, RSn = write 1 to Reset, DEn = D-bit enable, TEn = T-bit enable (reads
return the current DE/TE setting; FB/RS read as 0). VPU-STAT (read-only, VU p.204): bit 0 VBS0 (VU0 busy
executing), 1 VDS0 (stopped by D bit), 2 VTS0 (T bit), 3 VFS0 (ForceBreak), 5 DIV0 busy, 7 IBS0 (VIF0
busy); bit 8 VBS1 (VU1 busy, 0 = idle = stopped by E bit or reset), 9 VDS1, 10 VTS1, 11 VFS1,
12 VGW1 (**VU1 waiting for XGKICK sync with the GIF**), 13 DIV1 busy, 14 EFU1 busy. CMSAR1 (CCR[2,31],
VU p.204): writing a 16-bit **byte** address of Micro Mem starts VU1 from that address when VU1 is
stopped; writes are ignored while VU1 is operating. The COP2 condition signal (tested by `BC2T`/`BC2F`)
is TRUE while a VU1 micro subroutine is running (VU p.220).

### 1.5 VU usage outline (VU p.23, section 1.4, summarised)

VU1 works independently of the EE core as a GS pre-processor: it has its own data memory (VU Mem1) and
instruction memory (Micro Mem1) and is wired directly to the GS through the GIF. Microprograms are
DMA-transferred from main memory into Micro Mem1 through VIF1 (VIFcode `MPG`), and the data the program
needs is transferred into VU Mem1 through VIF1 (`UNPACK`). A VU1 program is started either by writing
the start address to CMSAR1 (used when resuming from the Stop state) or, in the ordinary case, by the
VIFcode `MSCAL`/`MSCALF` (and `MSCNT`) carrying the start address. VU0 is additionally reachable as COP2
(macro mode), can be loaded and started the same way through VIF0, or started with `VCALLMS`/`VCALLMSR`;
Micro Mem0 and VU Mem0 are accessible by EE core instructions and via VIF0.

### 1.6 Memory addressing units (VU p.18-19)

* VU Mem is 128 bits wide, qword aligned. All data addresses in instructions are specified **divided
  by 16** (qword index): `LQ`/`SQ` offsets and base registers, `ILW`/`ISW`, `XTOP`/`XITOP` results and
  the `XGKICK` operand are all qword indices. VU1: 0..1023; VU0: 0..255 (but VU0 can also address the
  VU1 register window at qword 0x400-0x43F).
* Micro Mem holds 64-bit words; instruction addresses must be divisible by 8. Branch immediates are in
  **instruction (8-byte) units** (`PC = PC + Imm11 x 8`). The PC itself, TPC, CMSAR1, and the register
  values used by `JR`/`JALR`/`BAL` are **byte** addresses that must be 8-aligned (`BAL`: `VI[it] = PC +
  (2 x 8)`; `JR`: `PC = VI[is]`, "address in dword alignment") (VU p.127-128, 175-176). VIFcode
  `MSCAL`/`MSCALF` carry the start address **divided by 8** (EE p.114, 116).
* The manual does not say what happens when a VI address exceeds the memory size (no wrap/mask rule is
  stated for LQ/SQ). The only related statements: XITOP zero-extends the lower 8 (VU0) / 10 (VU1) bits of
  ITOP; VIF BASE/OFFSET/ITOP take the lower 10 bits of their immediates (EE p.105-107). Keep output
  pointers inside 0..0x3FF yourself.

---

## 2. Data formats and arithmetic (VU chapter 2)

### 2.1 Floating point (VU p.26, 29)

Single precision only, IEEE 754 bit layout: bit 31 sign S, bits 30:23 biased exponent E (bias 127),
bits 22:0 fraction F (hidden 1). Value = (-1)^S x 1.F x 2^(E-127).

| E | F | IEEE 754 meaning | **VU meaning** |
|---|---|---|---|
| 255 | != 0 | NaN | treated as a normal number, 1.F x 2^128 |
| 255 | 0 | +-infinity | 1.0 x 2^128 |
| 1..254 | any | normalised | normalised (same) |
| 0 | != 0 | denormal | **0** |
| 0 | 0 | 0 | 0 |

Differences from IEEE 754 (VU p.29): single precision only; rounding is "similar to truncation toward
0" but **the LSB may differ** from a true truncation (a 24-bit calculation is performed and the result
truncated, VU p.27); no NaN/infinity/denormals and therefore no exceptions for them; overflow/underflow
are detected **only on the exponent** (underflow does not consider precision loss); no traps - a flag is
set and execution continues (check flags with FSAND/FMAND etc. if you need a "trap").

Multiplication has a 1-bit error: "the value multiplied by 1 may not be the same as the original value.
By using VF[fs] as a multiplicand, the results of multiplication with 1 are guaranteed to be accurate"
(remark on every MUL/MADD/MSUB page, e.g. VU p.107). Put the operand that must survive x1.0 in `fs`.

### 2.2 Exceptions and clamping (VU p.28)

The VU never pauses on an exception; it sets flags, clamps, continues.

| Event | Result | MAC/status flag | Sticky flag |
|---|---|---|---|
| 0/0 (DIV; sign of 0 is significant) | +MAX / -MAX | I = 1 | IS = 1 |
| sqrt(x), x < 0 (SQRT/RSQRT) | uses \|x\| | I = 1 | IS = 1 |
| x/0, x != 0 (DIV/RSQRT) | +MAX / -MAX | D = 1 (**not** set for 0/0) | DS = 1 |
| exponent overflow | +MAX / -MAX | Ox/Oy/Oz/Ow and O = 1 | OS = 1 |
| exponent underflow | +0 / -0 | Ux/Uy/Uz/Uw and U = 1 | US = 1 |
| 0 result | 0 | Zx..Zw and Z = 1 | ZS = 1 |
| float-to-fixed conversion overflow | +MAX / -MAX (of the fixed format) | none | none |

MAX here = largest representable magnitude (exponent 255, all-ones fraction). After overflow/underflow
the Z and S flags are set according to the clamped result (VU p.39).

### 2.3 Fixed point (VU p.26-27)

32-bit two's complement with 0, 4, 12 or 15 fraction bits. Conversions truncate toward 0. When converting
fixed to float, if the value has more than 24 significant bits the upper 24 become the mantissa and the
rest are truncated.

| Format | Instructions | Range | Step | Examples (VU p.77-84) |
|---|---|---|---|---|
| 0-bit | `FTOI0` / `ITOF0` | -2147483648 .. +2147483647 | 1 | FTOI0: -0.45->0, 0.55->0, 123.45->123; ITOF0: -12->-12.0, 1843->1843.0 |
| 4-bit | `FTOI4` / `ITOF4` | -134217720 .. +134217720 | 0.0625 | FTOI4: -0.45->-7, 0.45->7, 0.55->8, 123.45->1975; ITOF4: 1->0.0625, 1843->115.1875 |
| 12-bit | `FTOI12` / `ITOF12` | -524287.96875 .. +524287.96875 | 0.000244140625 | FTOI12: 0.45->1843, 123.45->505651; ITOF12: 1843->0.449951 |
| 15-bit | `FTOI15` / `ITOF15` | -65535.99609375 .. +65535.99609375 | 0.000030517578125 | FTOI15: 0.45->14745, 123.45->4045209; ITOF15: 1843->0.056244 |

`FTOI4` is the GS XYZ 12.4 screen-coordinate conversion: FTOI4(x) = trunc(x x 16).

---

## 3. Micro-mode register set and instruction word format

### 3.1 Registers (VU p.32-34)

| Register | Width | Notes |
|---|---|---|
| VF00-VF31 | 32 x 128-bit (4 floats x,y,z,w) | **VF00 = (x 0.0, y 0.0, z 0.0, w 1.0), constant.** Not hazard-checked. Using VF00 as a destination turns SUB etc. into a compare that only sets flags (VU p.118). |
| VI00-VI15 | 16 x 16-bit | **VI00 = 0, constant**, not hazard-checked. VI14 = stack pointer and VI15 = link register are *recommendations* only (nothing in hardware enforces them). `FCAND`/`FCEQ`/`FCOR` always write **VI01**. |
| ACC | 4 x 32-bit (ACCx..ACCw) | Accumulator for `ADDA`/`MULA`/`MADDA`..., also holds the intermediate of `OPMULA`. **No data-hazard stalls on ACC** (VU p.33) - the 4-cycle pipeline is arranged so back-to-back MULA/MADDA/MADD chains work with no gaps. |
| I | 32-bit float | Immediate register. Loaded by setting the I bit (bit 63): the whole lower 32-bit field is written to I at the **T stage**; "used by the next instruction to be executed" (pseudo-instruction `LOI`). No hazard checks on I. |
| Q | 32-bit float | Result of `DIV`/`SQRT`/`RSQRT`. **No hazard checks** - synchronise with `WAITQ` or by counting slots. |
| R | 23-bit | Random-number state. `RINIT`/`RXOR` write it, `RGET`/`RNEXT` read it as a float 1.0 < r < 2.0. |
| P | 32-bit float (VU1 only) | Result of EFU instructions. **No hazard checks** - synchronise with `WAITP` or by counting slots. Read into a VF with `MFP`. |
| MAC flag | 16 bits | section 4 |
| Status flag | 12 bits | section 4 |
| Clipping flag | 24 bits | section 4 |
| TPC | 16-bit byte address | "Termination position program counter": where the program stopped (section 6). Readable by the EE (CCR[2,26] for VU0; VU Mem0 0x43A0 for VU1). |
| CMSAR0 / CMSAR1 | 16-bit | Start address registers (CCR[2,27] / CCR[2,31]). VU1's CMSAR1 starts the program on write. |

The VU0 COP2 control registers (CCR[2,16..31]) are: 16 status flag, 17 MAC flag, 18 clipping flag,
19 reserved, 20 R, 21 I, 22 Q, 23-25 reserved, 26 TPC, 27 CMSAR0, 28 FBRST, 29 VPU-STAT, 30 reserved,
31 CMSAR1 (VU p.201). Of these, FBRST, VPU-STAT and CMSAR1 are the ones that concern VU1.

### 3.2 The 64-bit instruction word (VU p.35, 58-64)

```
bit 63 62 61 60 59 58 57 | 56 55 54 53 | 52..48 | 47..43 | 42..38 | 37..32
     I  E  M  D  T  0  0 | dest x y z w|   ft   |   fs   |   fd   | opcode / bc        <- UPPER (bits 63:32)
bit 31..25 | 24 23 22 21 | 20..16 | 15..11 | 10..6 | 5..0
   lowerOP | dest/ftf/fsf|   ft/it|   fs/is| fd/id | opcode                            <- LOWER (bits 31:0)
```

Upper-word flag bits (all in the **upper** half; bits 58 and 57 are shown as 0 in every opcode diagram):

| Bit | Name | Meaning |
|---|---|---|
| 63 | **I** | The lower 32 bits are not an instruction but a 32-bit float immediate written to the I register at the T stage (`LOI` pseudo-op). So an `LOI` **occupies the lower slot**; nothing else can be issued in that word's lower half. |
| 62 | **E** | End: "the VU terminates execution of the micro subroutine after the next instruction" - exactly one delay-slot instruction executes after the E-bit word (section 6). |
| 61 | **M** | QMTC2/CTC2 interlock control. A macro-side `QMTC2.i`/`CTC2.i` (interlocked transfer) issued while a micro subroutine runs **stalls until a microinstruction with M = 1 executes**; M = 1 lets the transfer through. "Once stalls are cancelled, set the M bit in all the instructions to 1 until the completion of the micro subroutine. Operations that repeat prohibition and cancellation of data transfer are undefined" (VU p.63, 211-213). Not related to MSCALF. Irrelevant for VU1 (no COP2 path) - leave 0. |
| 60 | **D** | Debug break: after this instruction executes, the VU halts (Stop state) and interrupts the EE, if DE is set in FBRST. |
| 59 | **T** | Same as D but gated by TE; "use the T bit in the application since the debugger uses the D bit" (VU p.362). |

Field encodings:

* **dest** (upper bits 56:53, lower bits 24:21): one bit per field, **bit 56/24 = x, 55/23 = y,
  54/22 = z, 53/21 = w**. Only the selected FMAC units operate and only the selected fields of the
  destination register (or memory qword) are written; unselected fields keep their old value. For
  flag-setting instructions the MAC flags of unselected fields are **cleared to 0**.
* **bc** (upper bits 33:32, in broadcast instructions): 00 = x, 01 = y, 10 = z, 11 = w. Selects the one
  field of `VF[ft]` that is broadcast to all operated fields.
* **fsf** (lower bits 22:21) and **ftf** (lower bits 24:23): same encoding, select the scalar field of
  `VF[fs]` / `VF[ft]` for `DIV`, `SQRT`, `RSQRT`, `MTIR`, `RINIT`, `RXOR`, and the scalar EFU ops.
* Register fields: ft 52:48 / 20:16, fs 47:43 / 15:11, fd 42:38 / 10:6. In lower integer instructions
  the same positions are called it, is, id. Note that `ILW`/`ISW`/`LQ`/`SQ` put the **base** register in
  the fs/is position and the data register in ft/it (`SQ` stores `VF[fs]` using base `VI[it]`).

Upper opcode types (VU p.58-59):

| Type | Opcode bits | Used by |
|---|---|---|
| 0 | 4-bit opcode at 37:34 + **bc** at 33:32 | `ADDbc SUBbc MADDbc MSUBbc MAXbc MINIbc MULbc` (opcodes 0000,0001,0010,0011,0100,0101,0110) |
| 1 | 6-bit opcode at 37:32 | three-register forms: `ADD MADD MUL MAX SUB MSUB OPMSUB MINI` and the `i`/`q` forms (ft = 00000) |
| 2 | 9-bit opcode at 42:34 (5 bits + `1111`) + bc at 33:32 | `ADDAbc SUBAbc MADDAbc MSUBAbc MULAbc` (00000,00001,00010,00011,00110 + 1111) |
| 3 | 11-bit opcode at 42:32 (5 bits + `1111` + 2 bits) | `ADDA MADDA MULA SUBA MSUBA OPMULA NOP ABS CLIP FTOIn ITOFn` and the `Ai`/`Aq` forms |

Lower opcode types (VU p.59-60): bits 31:25 are `1000000` for all register-type ("special") lower
instructions, with a 6-bit opcode at 5:0 (`IADD ISUB IADDI IAND IOR`) or an 11-bit opcode at 10:0 (5
bits + `1111` + 2 bits) for everything else in that group. The remaining instructions have a 7-bit
opcode of the form `0xxxxxx` at 31:25 and an immediate: Imm5 at 10:6 (`IADDI`), Imm11 at 10:0 (`LQ SQ
ILW ISW B BAL JR JALR IBxx`), Imm12 at 10:0 + 21 (flag ops `FSAND FSEQ FSOR FSSET`), Imm15 = bits 24:21
(high 4) ++ bits 10:0 (low 11) (`IADDIU ISUBIU FCGET FMAND FMEQ FMOR`), Imm24 at 23:0 (`FCAND FCEQ FCOR
FCSET`). Exact opcodes are listed with each instruction in section 8.

Lower NOP: "The NOP instruction is not included in the Lower instructions. If necessary, use meaningless
instructions such as MOVE VF00, VF00 in place of NOP" (VU p.37). Assemblers accept `NOP` in the lower slot
and encode such a filler.

---

## 4. Flags (VU p.39-43)

### 4.1 MAC flags - 16 bits, written at the S stage of every flag-setting upper instruction

| bits 15..12 | bits 11..8 | bits 7..4 | bits 3..0 |
|---|---|---|---|
| Ox Oy Oz Ow | Ux Uy Uz Uw | Sx Sy Sz Sw | Zx Zy Zz Zw |

Z = result is 0; S = result negative (0 is not negative); U = underflow; O = overflow. Bits of FMAC
units that did not operate (not in `dest`) are **cleared to 0** (e.g. `ADD.xyz` clears Zw Sw Uw Ow).
Upper `NOP` does not change the MAC flags. After overflow/underflow Z and S reflect the clamped value.
In `MADD`/`MSUB` the add/sub result drives Z/S/U/O (and the sticky copies); the multiplication result is
reflected **only in the sticky flags** ZS/SS/US/OS (VU p.40, detailed tables VU p.42-43).

### 4.2 Status flags - 12 bits

| bit 11 | 10 | 9 | 8 | 7 | 6 | 5 | 4 | 3 | 2 | 1 | 0 |
|---|---|---|---|---|---|---|---|---|---|---|---|
| DS | IS | OS | US | SS | ZS | D | I | O | U | S | Z |

Z/S/U/O = OR of the corresponding four MAC-flag bits of the last flag-setting instruction. I = invalid:
0/0 in `DIV`, or negative input to `SQRT`/`RSQRT`. D = divide by zero (not 0/0) in `DIV`/`RSQRT`; **`SQRT`
clears D to 0 regardless of its result**. The six **sticky** flags are the OR-accumulation of the
non-sticky ones across all instructions since they were last written by `FSSET` (`FSSET` writes **only** the
sticky bits; writes to the low 6 bits of the status flag are ignored, VU p.157, 201).

### 4.3 Clipping flags - 24 bits, 6 per judgment, 4 judgments retained

| bits 23..18 | 17..12 | 11..6 | 5..0 |
|---|---|---|---|
| 3rd previous | 2nd previous | previous | **current** |

Within each 6-bit group, from bit 5 down to bit 0: `-z +z -y +y -x +x`, i.e. **bit 0 = +x, 1 = -x,
2 = +y, 3 = -y, 4 = +z, 5 = -z**. `+x` means `x > +|w|`, `-x` means `x < -|w|` (same for y, z). Every
`CLIP` shifts CF left by 6 and fills bits 5:0 (VU p.75-76). Example mask for "+x set in any of the 4
judgments" = `0x041041`.

### 4.4 Which instructions change which flags (VU p.41, table 3.3.5)

| Instruction(s) | MAC flag (O U S Z per field) | Status flag D I O U S Z | Sticky DS IS OS US SS ZS | Clipping |
|---|---|---|---|---|
| `ADD* ADDA* SUB* SUBA* MUL* MULA* MADD* MADDA* MSUB* MSUBA* OPMULA OPMSUB` | set | `- - X X X X` | `- - X X X X` | - |
| `ABS MAX* MINI* FTOI* ITOF* NOP` | - | - | - | - |
| `CLIP` | - | - | - | set |
| `DIV`, `RSQRT` | - | `X X - - - -` | `X X - - - -` | - |
| `SQRT` | - | `0 X - - - -` (D cleared to 0, I per result) | `- X - - - -` (IS only; in the manual's table the first DIOUSZ column is the sticky group, marked SSSSSS, the second the status group) | - |
| `FSSET` | - | - | `X X X X X X` | - |
| `FCSET` | - | - | - | set |
| all other lower instructions | - | - | - | - |

`*` = all variants (plain, i, q, bc, A, Ai, Aq, Abc). When `FSSET`/`FCSET` executes in the same word as a
flag-setting upper instruction, "the effect on the flag of the simultaneous Upper instruction is
ignored; the flag reflects only the results of the flag setting instructions" (VU p.40).

### 4.5 Flag read / write instructions (lower; all throughput 1)

| Instruction | Latency | Effect |
|---|---|---|
| `FMAND VI[it], VI[is]` | 1 | `VI[it] = MACflag & VI[is]` (16-bit AND, full result, not a boolean) |
| `FMEQ VI[it], VI[is]` | 1 | `VI[it] = (MACflag == VI[is]) ? 1 : 0` |
| `FMOR VI[it], VI[is]` | 1 | `VI[it] = MACflag \| VI[is]` |
| `FSAND VI[it], Imm12` | 1 | `VI[it] = statusflag & Imm12` |
| `FSEQ VI[it], Imm12` | 1 | `VI[it] = (statusflag == Imm12) ? 1 : 0` |
| `FSOR VI[it], Imm12` | 1 | `VI[it] = statusflag \| Imm12` |
| `FSSET Imm12` | 4 (set at S stage) | sticky flags (bits 11:6) = Imm12 bits 11:6; low 6 bits of Imm12 ignored |
| `FCAND VI01, Imm24` | 1 | `VI01 = ((CF & Imm24) != 0) ? 1 : 0` (**destination fixed to VI01**) |
| `FCEQ VI01, Imm24` | 1 | `VI01 = (CF == Imm24) ? 1 : 0` |
| `FCOR VI01, Imm24` | 1 | `VI01 = ((CF \| Imm24) == 0xFFFFFF) ? 1 : 0` |
| `FCGET VI[it]` | 1 | `VI[it] = CF & 0xFFF` (two most recent judgments; upper 4 bits of VI = 0) |
| `FCSET Imm24` | 4 (set at S stage) | `CF = Imm24` |

### 4.6 When can a flag be read? (VU p.50-51, Figures 3-16/3-17)

Flags are written at the S stage (cycle n+5 for an upper instruction in slot n) and are **not
interlocked**. A flag-test instruction reads whatever flag value has most recently reached S. In a
stall-free sequence a flag test in **slot n+4** (three other words between) sees the flags of the upper
instruction in slot n, exactly like a 4-cycle result; a test in slot n+1..n+3 sees the flags of an
earlier instruction (slot n-3..n-1). Figure 3-17 shows the catch: if the instructions *between* the
producer and the FSAND stall for data hazards, the FSAND ends up observing a **later** instruction's
flags than intended ("when reading the status flag, it is necessary to pay attention to the timing").
Robust practice (own advice): make the three intervening uppers instructions that do not set flags
(`NOP`, `ABS`, `MAX`, `MINI`, `FTOI`, `ITOF`) so the observed flags are the intended ones regardless of stalls;
or, when precision matters, the only flag-setting upper in the window is the one you want to test.
The same timing applies to CF after `CLIP` (flags set at S; `FCAND`... in slot n+4).

A conditional branch **may immediately follow** a flag-test instruction (FCAND, FCEQ, FCGET, FCOR,
FMAND, FMEQ, FMOR, FSAND, FSEQ, FSOR): these are the explicit exception to the one-slot rule between an
integer-register write and a branch that tests it (VU p.50).

---

## 5. Pipeline, latencies, hazards (VU section 3.4, p.44-52)

### 5.1 Pipelines and stage counts

| Pipeline | Stages | Instructions | Latency / throughput |
|---|---|---|---|
| FMAC (the "basic pipeline") | `M T X Y Z S` | every upper instruction; and in the lower half: `LQ LQI LQD SQ SQI SQD ILW ILWR ISW ISWR MOVE MR32 MFIR MFP RGET RNEXT FSSET FCSET`, `XGKICK` | 4 / 1 |
| FDIV, DIV and SQRT | `M T D1 D2 D3 D4 D5 D6 F` (F = write Q) | `DIV SQRT` | 7 / 7 |
| FDIV, RSQRT | `M T D1 .. DC F` (12 D stages) | `RSQRT` | 13 / 13 |
| EFU | `M T N1 .. Nn P` (P = write P register) | `E*` | per instruction, see table; throughput = latency - 1 |
| IALU | `M T X y z S` (y, z are dummies; result bypassed from X to the next T) | `IADD ISUB IADDI IADDIU ISUBIU IAND IOR MTIR RINIT RXOR XTOP XITOP FMAND FMEQ FMOR FSAND FSEQ FSOR FCAND FCEQ FCOR FCGET` | 1 / 1 |
| branch | - | `B BAL JR JALR IBEQ IBNE IBGEZ IBGTZ IBLEZ IBLTZ` | 2 / 2 (one delay slot) |
| WAITQ / WAITP | stalls at T | | 1~13 / 1~54 (until Q / P is written) |
| XGKICK | FMAC-like, special stall behaviour | | 1~ |

Full latency/throughput list (VU p.365-367): every upper instruction including `NOP`, `CLIP`, `FTOI*`,
`ITOF*`, `ABS`, `MAX*`, `MINI*`, `OPMULA`, `OPMSUB` is **1/4**. Lower: `DIV 7/7`, `SQRT 7/7`, `RSQRT 13/13`;
`EATAN 53/54`, `EATANxy 53/54`, `EATANxz 53/54`, `EEXP 43/44`, `ELENG 17/18`, `ERCPR 11/12`, `ERLENG 23/24`,
`ERSADD 17/18`, `ERSQRT 17/18`, `ESADD 10/11`, `ESIN 28/29`, `ESQRT 11/12`, `ESUM 11/12` (throughput /
latency); `FCAND FCEQ FCGET FCOR FMAND FMEQ FMOR FSAND FSEQ FSOR 1/1`; `FCSET 1/4`, `FSSET 1/4`;
`IADD IADDI IADDIU IAND IOR ISUB ISUBIU 1/1`; `IBxx B BAL JR JALR 2/2`; `ILW ILWR ISW ISWR 1/4`;
`LQ LQD LQI SQ SQD SQI 1/4`; `MFIR 1/4`, `MFP 1/4`, `MOVE 1/4`, `MR32 1/4`, `MTIR 1/1`; `RGET 1/4`, `RNEXT 1/4`,
`RINIT 1/1`, `RXOR 1/1`; `WAITP 1~54`, `WAITQ 1~13`, `XGKICK 1~`, `XITOP 1/1`, `XTOP 1/1`.

### 5.2 The four hazard classes (VU p.44)

1. **FDIV resource hazard**: a `DIV`/`SQRT`/`RSQRT` issued while the FDIV is in stages D1-D6 (DIV/SQRT)
   or D1-DC (RSQRT) stalls at its T stage until the earlier one reaches F. Net effect: a new FDIV op
   can issue 7 (13 after RSQRT) slots after the previous one without stalling.
2. **EFU resource hazard**: an EFU instruction issued while another is in N1..Nn-1 stalls at T. "Unlike
   the FDIV pipeline, the resource hazards are not generated during execution of the Nn stage" - hence
   throughput = latency - 1 for all EFU instructions.
3. **Floating-point register data hazard**: any instruction reading a VF field that an in-flight
   instruction (anywhere in the FMAC pipeline, including LQ/MOVE/MFIR...) will write stalls until that
   write completes (S stage). Checked **per field** x/y/z/w independently - `ADDy.x VF10x, VF10x, VF10y`
   followed by `ADDw.z VF10z, VF10z, VF10w` does not stall (Figure 3-4; note this differs from macro mode
   where the check is per register). VF00 is never checked. The stall is in the consumer's T stage: a
   consumer in slot n+1 stalls 3 cycles, n+2 stalls 2, n+3 stalls 1, n+4 none.
4. **Integer register data hazard**: only for `ILW`/`ILWR` (and the VI update side of nothing else):
   an instruction that uses a VI register being loaded from VU Mem stalls until the load completes
   (latency 4). IALU results (latency 1) never cause stalls because of the X-stage bypass (Figure 3-14:
   `IADD`, then an `IADD` using it in the very next slot, no stall). VI00 is never checked.

**Not hazard-checked at all: ACC, I, Q, P, R, and the flags.** Reading Q or P "too early" silently
returns the **previous** value (Figure 3-8: a `MULq` in the slot right after `DIV` "uses the Q register
value previously obtained, not the calculation results"; Figure 3-12 likewise for `MFP` after
`ESADD`). Synchronise with `WAITQ`/`WAITP` or by slot counting (new Q in slot n+7 after `DIV`/`SQRT`, n+13
after `RSQRT`; new P in slot n+latency after the EFU instruction).

`WAITQ` (VU p.47, Figure 3-9): stalls the whole word at T until the pending FDIV result is written;
**the upper instruction in the same word as `WAITQ` already sees the new Q** ("the results of Instruction 1
can be used from the Upper instruction of Instruction 2", where Instruction 2 is `MULq | WAITQ`).
`WAITP` (VU p.49, Figure 3-12): same for P; the next word's `MFP` sees the new P. Cost of each: 1 cycle
if nothing is pending, otherwise until the result is written. Both are lower instructions, so a `WAITQ`
costs you a lower slot in addition to the stall.

XGKICK: "When transferring data to an external unit (GS) by the XGKICK instruction, stalls continue
until the data can be transferred" - see 5.6.

### 5.3 Upper/lower issue rules in one word (VU p.44-45)

* Upper and lower of one word issue together; if either stalls, both stall.
* **No data-dependency stall between the upper and lower instruction of the same word.** Both read
  their registers at T, so if the lower (e.g. `LQI VF16`) writes a register the upper reads, the upper
  gets the **old** value (inference from the stage model; the manual only states that no stall occurs).
  Likewise a lower `MOVE VF20, VF18` in the same word as an upper that writes VF18 copies the old VF18.
* **Write priority when both halves write the same register in the same cycle**: COP2 transfer >
  upper > lower. The check is per **register, not per field**: in `ADD.xy VF01, VF01, VF23 | MOVE.w
  VF01, VF09` the `MOVE` result is discarded entirely (VU p.44-45). Every lower instruction that writes a
  VF (`LQ LQI LQD MOVE MR32 MFIR MFP RGET RNEXT`) carries this remark. Integer registers: not stated;
  only one of the two halves can write a VI anyway (uppers never write VI).
* Lower instructions that use the FMAC pipeline (loads, moves) have the same 4-cycle latency for their
  VF results as uppers, and the same per-field interlock.

### 5.4 IALU and branches (VU p.49-51)

IALU results are bypassed to the next instruction's T stage: no gap is needed between `IADDI`/`IADD`/
`ISUB`/... and an IALU or LSU consumer (Figure 3-14 shows `IADD VI06, VI05, VI04` using results of the two
preceding words without stalling; `LQI (VI04++)` one slot after `IADD VI04` likewise). The dummy y/z
stages only matter for a macro-side `CFC2` that reads the register.

**Branches** (`IBEQ/IBNE/IBGEZ/IBGTZ/IBLEZ/IBLTZ/B/BAL/JR/JALR`): latency/throughput 2, **one branch
delay slot** that is always executed. Target = (address of the delay-slot word) + Imm11 x 8; Imm11 is
signed 11-bit, so the reach is -1024..+1023 instructions from the delay slot ("8 Kbytes before and
after the PC", VU p.17). `BAL`/`JALR` store the address of the word *after* the delay slot (`PC + 16`) in
`VI[it]`.

**The integer-register-to-branch rule**: "a one-instruction slot is necessary between a branch
condition setting instruction and a condition branching instruction" (VU p.50); every `IBxx` page
repeats "after the instruction for setting the value to VI[is] or VI[it], leave a slot for one
instruction, then write the branch". The explicit exception: a branch may be placed **immediately** after
`FCAND FCEQ FCGET FCOR FMAND FMEQ FMOR FSAND FSEQ FSOR`. The manual does **not** say what happens if the
rule is violated (no stall is drawn, no "old value" statement). The widely reported behaviour on real
hardware - the branch tests the *old* register value with no stall - is **not stated in the manual**;
just never do it. Figure 3-15's canonical loop: `IADDI VI03, VI03, -1` in word 1, unrelated word 2,
`IBNE VI03, VI00, Loop` in word 3, delay slot in word 4.

Branch in a delay slot: not mentioned by the manual at all (neither allowed nor forbidden). Avoid it.
D/T bit on a branch word: "the following instruction (delay slot) is the last instruction executed, and
the branch destination address is stored in the TPC" (VU p.362).

### 5.5 Worked stall arithmetic (from the manual's figures)

| Sequence | Result |
|---|---|
| `MUL VF05` in slot 1; `MUL VF07, VF05, ..` in slot 5 | no stall (Figure 3-3) |
| `MUL VF10` in slot 1; `ADDy.x VF10x, VF10x, VF10y` in slot 2 | 3 stall cycles (Ts Ts Ts) (Figure 3-4) |
| `DIV Q` in slot 1; `MULq` in slot 8 | no stall, new Q (Figure 3-7: "six or more other instructions between") |
| `DIV Q` in slot 1; `MULq` in slot 2 | no stall, **old Q** (Figure 3-8) |
| `DIV Q` in slot 1; second `DIV` in slot 3 | second DIV stalls 5 cycles at T until the first reaches F; its paired upper `MULq` stalls with it and therefore sees the new Q (Figure 3-8) |
| `DIV Q` in slot 1; `MULq \| WAITQ` in slot 2 | stalls 6 cycles; `MULq` sees the new Q (Figure 3-9) |
| `ESADD` in slot 1; `ESADD` in slot 2 | second stalls at T until the first's Nn stage (Figure 3-11) |
| `ESADD` slot 1; `MFP` slot 2; `WAITP` slot 3; `MFP` slot 4 | slot 2 reads old P; slot 4 reads new P (Figure 3-12) |
| `XGKICK` slot 1; `XGKICK` slot 2 | slot 2 issues; **slot 3** stalls at T until the first PATH1 transfer completes (Figure 3-18) |

### 5.6 XGKICK pipeline and GIF ownership (VU p.52, 196)

* `XGKICK VI[is]`: hands the qword address in `VI[is]` to the GIF as the start of a GS packet (the first
  qword must be a GIFtag) and starts a PATH1 transfer. "The XGKICK instruction itself ends when the GIF
  starts transferring"; the GIF then reads VU Mem on its own.
* **Back-to-back kicks**: if the previous PATH1 transfer is still running, a second `XGKICK` makes
  "not Instruction 2, but the following Instruction 3" stall at T until that transfer ends; the upper
  instruction in the `XGKICK` word executes without stalling. Equivalently, once the instruction after
  the second `XGKICK` executes, the *first* kicked buffer is free again. VPU-STAT bit VGW1 shows VU1
  waiting for GIF sync.
* **Memory ownership**: "caution should be taken against rewriting data in the VU Mem during data
  transfer" - the VU continues executing while the GIF reads; do not overwrite a kicked buffer until a
  later `XGKICK` has been issued *and* the instruction after it has executed (which proves the earlier
  transfer finished), or until a VIF `FLUSH`/`MSCALF` has synchronised. With two output buffers you are
  safe writing buffer A after passing the word following `XGKICK B`; a third buffer (as in Green's
  scheme) lets the VU keep computing instead of stalling on the kick (inference).
* **Store latency**: "give attention to the latency of a store instruction so that the transfer starts
  after the data stored immediately before the XGKICK instruction is written in the VU Mem." `SQ` has
  latency 4, so place `XGKICK` at least 4 slots after the last `SQ` into the packet (three other words
  between) - inference from the latency table; the manual gives no number.
* **E bit**: `XGKICK` cannot be in the E-bit delay slot, and if the **same word's** upper instruction
  carries the E bit "the VIFcode FLUSH may not wait for the end of the XGKICK instruction properly"
  (VU p.196). EE p.112 explains: when an `XGKICK` with E bit runs while a previous PATH1 transfer is
  still in progress, FLUSH's wait is released at the end of the *first* transfer and does not cover the
  second. Terminate with a separate `NOP[E] | NOP` word at least one word after the kick (the GIF
  transfer itself continues after the VU has stopped).
* `XGKICK` is VU1 only; throughput/latency "1~".

---

## 6. Micro subroutine execution (VU section 3.5, p.53-54; 7.3, p.362-364)

### 6.1 Starting

| Method | Where | Behaviour |
|---|---|---|
| `VCALLMS addr` / `VCALLMSR` (via CMSAR0) | VU0 only, from the EE | start at the given Micro Mem address |
| write 16-bit byte address to `CMSAR1` (CTC2 to CCR[2,31]) | VU1 | starts immediately on the write when VU1 is stopped; ignored while VU1 is operating |
| VIFcode `MSCAL imm` | VU0/VU1 | "waits for the end of the microprogram under execution and activates the micro program with IMMEDIATE (start address / 8)" (EE p.114) |
| VIFcode `MSCALF imm` | VU0/VU1 | like MSCAL but additionally waits for the end of the GIF PATH1/PATH2 transfer (EE p.116) - the normal way to make sure the previous program's `XGKICK` data has been consumed |
| VIFcode `MSCNT` | VU0/VU1 | waits for the end of the running program and continues "from the address following the most recently ended one in the PC" - i.e. from TPC (EE p.115) |

"Operation is indeterminate if VCALLMS/VCALLMSR instruction from the EE Core and start-up from the VIF
are specified concurrently" (VU p.53). On every VIF activation the VIF transfers TOPS -> TOP and
ITOPS -> ITOP (section 7).

### 6.2 Ending: the E bit

* Set the E bit (bit 62) on a word. "The VU terminates execution of the micro subroutine after the
  next instruction": the word following the E-bit word - the **E-bit delay slot** - is executed, then the
  VU returns to Ready (VPU-STAT VBS1 = 0), and **TPC = address of the word after the delay slot**
  (Figure 3-19, VU p.53-54). `MSCNT` would resume there.
* **Not allowed in the E-bit delay slot** (VU p.54): branch instructions (`B BAL JR JALR IBxx`);
  instructions that synchronise with external units: `XTOP`, `XITOP`; `XGKICK`; VU Mem load/store
  instructions (`LQ LQI LQD SQ SQI SQD ILW ILWR ISW ISWR`); another word with E = 1. Each affected
  instruction's reference page repeats "cannot be placed in the E bit delay slot".
* The E-bit word itself may be any instruction (the manual's example is `MUL` with E set); the
  conventional ending is `NOP[E] | NOP` followed by `NOP | NOP`. Do not put `XGKICK` in the E-bit word
  (section 5.6).
* "If a micro subroutine is terminated during the execution of the FDIV or EFU instruction, the FDIV or
  EFU process is continued, and the results are stored in the P or Q register at a given latency"
  (VU p.54) - Q/P are therefore valid for the next program if you count on them, and the VPU-STAT
  DIV1/EFU1 bits show them busy.
* There is no return address / stack: a program ends with E and the next `MSCAL` starts wherever the VIF
  says. `BAL`/`JALR` with VI15 are for subroutines *within* a program.

### 6.3 D/T bit halts (debug) and ForceBreak

* D (bit 60) / T (bit 59), when enabled by DE1/TE1 in FBRST: after the word executes, the VU enters
  Stop, raises an interrupt to the EE, and TPC = address after the last executed instruction. **No delay
  slot**: "the following microinstruction is cancelled during its execution". If the D/T word is a
  branch, the delay slot still executes and TPC = branch target.
* ForceBreak (FB1 in FBRST): Stop state, but "correct re-execution of the micro subroutine after the
  forcible stop is not guaranteed".
* Resume VU1 by reading TPC (VU Mem0 0x43A0 or via VILWR) and writing it to CMSAR1.
* Re-execution caveat (VU p.363-364): because flags and Q are not interlocked, a program stopped and
  resumed in the middle of a flag/Q latency window can observe different flag/Q values than it would in
  continuous execution.

---

## 7. Data transfer and the VIF interface seen from VU1 (VU p.55, 196-198; EE p.99-100, 105-107, 131-135)

### 7.1 Addressing recap

* `LQ`/`SQ`/`ILW`/`ISW`: effective qword = `Imm11 + VI[base]` (Imm11 signed, -1024..+1023 qwords);
  byte address = that x 16. `LQI`/`SQI`: use `VI[base]` then `VI[base] += 1`. `LQD`/`SQD`: `VI[base] -= 1`
  first, then use it. Increments are in qwords (VU p.17). VI registers are 16-bit so arithmetic wraps at
  65536, not at the memory size; the manual does not specify what the LSU does with bits above the
  memory size (section 1.6).
* `XTOP VI[it]` (VU1 only) returns VIF1_TOP, the qword address of the buffer the VIF filled for this
  program run. `XITOP VI[it]` returns VIF1_ITOP (10 bits on VU1), a value the EE put there with the
  VIFcode `ITOP` - a free parameter passed per `MSCAL` (e.g. a vertex count). Both are read at the T stage,
  latency 1, and are forbidden in the E-bit delay slot.

### 7.2 Double buffering with BASE/OFFSET/TOPS/TOP (EE p.99-100)

1. EE sends VIFcode `BASE b` and `OFFSET o` (each uses the lower 10 bits of its immediate). Buffer A is at
   qword `b`, buffer B at `b + o`. `OFFSET` also sets TOPS = BASE and clears the DBF flag of VIF1_STAT.
2. EE sends `UNPACK` with the FLG bit (MSB of the immediate) = 1: data lands at `TOPS + ADDR`, i.e.
   relative to the buffer the VIF currently owns.
3. EE sends `MSCAL`/`MSCALF`/`MSCNT`: the VIF waits for the running program (and for MSCALF, the GIF) to
   finish, copies TOPS -> TOP and ITOPS -> ITOP, flips TOPS to the other buffer (DBF toggles), and starts
   the program. The program reads its input base with `XTOP` (and its parameter with `XITOP`) at the start
   of every run - it must not assume a fixed address.
4. Repeat 2-3: the VIF unpacks the next batch into the other buffer while the VU works on this one.

The output (GS packet) area is separate from the input double buffer, allocated by the microprogram
itself; its reuse is governed by `XGKICK` completion (section 5.6), not by the VIF. If the EE must wait
for the kicked data before touching VU Mem (e.g. a `MPG` reload or a non-double-buffered UNPACK), it uses
`FLUSH` (waits for program end and PATH1/PATH2 end) or `FLUSHE` (program end only), or starts the next
program with `MSCALF`.

### 7.3 EE access to VU1 memory

Micro Mem1 (0x1100_8000) and VU Mem1 (0x1100_C000) are mapped into EE physical space but only
accessible while VU1 is stopped, and "strictly for the purpose of debugging with a considerable speed
penalty"; use VIF (`MPG`, `UNPACK`) normally (VU p.55, 362).

---

## 8. Instruction tables

Notation: `f` ranges over the fields selected by `.dest`; `src` is the second operand after the
variant rule below. All upper instructions use the FMAC pipeline: **throughput 1, latency 4**.
Opcodes are given as the manual prints them (upper: bits 37:32 for 6-bit, 37:34 + bc for 4-bit, 42:32
for 11-bit, 42:34 + bc for 9-bit; lower: 7-bit field at 31:25, and for the `1000000` group the 6-bit
opcode at 5:0 or the 11-bit opcode at 10:0).

### 8.1 Upper arithmetic families (VU p.67-74, 85-92, 99-114, 118-125)

Variant rule (identical for every family):

| Suffix | Format | `src` for field f | Encoding | Note |
|---|---|---|---|---|
| (none) | `OP.dest VF[fd], VF[fs], VF[ft]` | `VF[ft]f` | type 1, 6-bit | element-wise |
| `i` | `OPi.dest VF[fd], VF[fs], I` | `I` | type 1, ft = 00000 | |
| `q` | `OPq.dest VF[fd], VF[fs], Q` | `Q` | type 1, ft = 00000 | Q read at T; not interlocked |
| `x/y/z/w` (bc) | `OPx.dest VF[fd], VF[fs], VF[ft]x` etc. | `VF[ft]bc` (one field broadcast) | type 0, 4-bit + bc | |
| `A` | `OPA.dest ACC, VF[fs], VF[ft]` | `VF[ft]f` | type 3, 11-bit | writes ACC |
| `Ai` / `Aq` | `OPAi.dest ACC, VF[fs], I` / `OPAq.dest ACC, VF[fs], Q` | `I` / `Q` | type 3, ft = 00000 | writes ACC |
| `Ax/Ay/Az/Aw` (Abc) | `OPAx.dest ACC, VF[fs], VF[ft]x` etc. | `VF[ft]bc` | type 2, 9-bit + bc | writes ACC |

| Family | Operation per selected field f | Flags | Opcodes: plain / i / q / bc / A / Ai / Aq / Abc |
|---|---|---|---|
| `ADD` | `dst.f = VF[fs].f + src` | MAC Z S U O; status Z S U O (+sticky) | `101000` / `100010` / `100000` / `0000`+bc / `01010 1111 00` / `01000 1111 10` / `01000 1111 00` / `00000 1111`+bc |
| `SUB` | `dst.f = VF[fs].f - src` | same | `101100` / `100110` / `100100` / `0001`+bc / `01011 1111 00` / `01001 1111 10` / `01001 1111 00` / `00001 1111`+bc |
| `MUL` | `dst.f = VF[fs].f x src` | same | `101010` / `011110` / `011100` / `0110`+bc / `01010 1111 10` / `00111 1111 10` / `00111 1111 00` / `00110 1111`+bc |
| `MADD` | `dst.f = ACC.f + VF[fs].f x src` | same (mul part only in sticky) | `101001` / `100011` / `100001` / `0010`+bc / `01010 1111 01` / `01000 1111 11` / `01000 1111 01` / `00010 1111`+bc |
| `MSUB` | `dst.f = ACC.f - VF[fs].f x src` | same | `101101` / `100111` / `100101` / `0011`+bc / `01011 1111 01` / `01001 1111 11` / `01001 1111 01` / `00011 1111`+bc |

`dst` is `VF[fd]` or, for the A forms, `ACC`. Using VF00 as `fd` makes any of these a flag-only compare.
The canonical 4x4 matrix times column vector (matrix **columns** in VF01..VF04, vector in VF16):
`MULAx.xyzw ACC, VF01, VF16x` / `MADDAy.xyzw ACC, VF02, VF16y` / `MADDAz.xyzw ACC, VF03, VF16z` /
`MADDw.xyzw VF17, VF04, VF16w` - four consecutive slots, no stalls, result in slot+4 (VU p.330).

### 8.2 Other upper instructions

| Instruction | Format | Operation | Flags | Opcode (11-bit unless noted) | Notes |
|---|---|---|---|---|---|
| `MAX` / `MAXi` / `MAXbc` | `MAX.dest VF[fd], VF[fs], VF[ft]` / `, I` / `, VF[ft]bc` | `fd.f = (fs.f > src) ? fs.f : src` | none | `101011` / `011101` / `0100`+bc (6/6/4-bit) | `MAXw.xyzw VF01, VF01, VF00w` clamps every field to >= 1.0 |
| `MINI` / `MINIi` / `MINIbc` | `MINI.dest VF[fd], VF[fs], VF[ft]` / `, I` / `, VF[ft]bc` | `fd.f = (fs.f < src) ? fs.f : src` | none | `101111` / `011111` / `0101`+bc | |
| `ABS` | `ABS.dest VF[ft], VF[fs]` | `ft.f = \|fs.f\|` | none | `00111 1111 01` | destination is **ft** |
| `FTOI0/4/12/15` | `FTOIn.dest VF[ft], VF[fs]` | `ft.f = fixed_n(fs.f)` (truncate toward 0, clamp) | none | `00101 1111 00/01/10/11` | destination is ft |
| `ITOF0/4/12/15` | `ITOFn.dest VF[ft], VF[fs]` | `ft.f = float(fs.f as fixed_n)` | none | `00100 1111 00/01/10/11` | destination is ft |
| `CLIPw` | `CLIPw.xyz VF[fs]xyz, VF[ft]w` | `CF <<= 6; set +x if fs.x > +\|ft.w\|, -x if fs.x < -\|ft.w\|, same y,z` | clipping only | `00111 1111 11`, dest fixed 1110 | flags readable in slot+4 via FCAND/FCEQ/FCOR/FCGET |
| `OPMULA` | `OPMULA.xyz ACC, VF[fs], VF[ft]` | `ACCx = fs.y x ft.z; ACCy = fs.z x ft.x; ACCz = fs.x x ft.y` | MAC/status | `01011 1111 10`, dest fixed 1110 | first half of cross product |
| `OPMSUB` | `OPMSUB.xyz VF[fd], VF[fs], VF[ft]` | `fd.x = ACCx - fs.y x ft.z; fd.y = ACCy - fs.z x ft.x; fd.z = ACCz - fs.x x ft.y` | MAC/status | `101110` (6-bit), dest 1110 | cross product a x b = `OPMULA ACC, a, b` then `OPMSUB r, b, a` (**operands swapped** in the second, VU p.116-117) |
| `NOP` | `NOP` | nothing; MAC flags unchanged | none | `01011 1111 11`, all other fields 0 | the only upper NOP |

### 8.3 Lower instructions

Columns: Fmt = format; Op = operation; Unit L/T = unit, latency/throughput; Flags; Enc = encoding
(7-bit field at 31:25, then opcode); Notes (E = "cannot be placed in the E-bit delay slot"; P = "lower
result discarded if the same word's upper writes the same VF register").

**Floating-point division (FDIV -> Q)**

| Instr | Fmt | Op | Unit L/T | Flags | Enc | Notes |
|---|---|---|---|---|---|---|
| `DIV` | `DIV Q, VF[fs]fsf, VF[ft]ftf` | `Q = fs.fsf / ft.ftf` | FDIV 7/7 | status D, I (+DS, IS) | `1000000`, `01110 1111 00` | 0/0 -> I, +-MAX; x/0 -> D, +-MAX. Not interlocked: new Q in slot+7 or after WAITQ |
| `SQRT` | `SQRT Q, VF[ft]ftf` | `Q = sqrt(\|ft.ftf\|)` | FDIV 7/7 | I; **D cleared** | `1000000`, `01110 1111 01` | negative input -> I flag, uses \|x\| |
| `RSQRT` | `RSQRT Q, VF[fs]fsf, VF[ft]ftf` | `Q = fs.fsf / sqrt(\|ft.ftf\|)` | FDIV 13/13 | D, I (+DS, IS) | `1000000`, `01110 1111 10` | new Q in slot+13 |
| `WAITQ` | `WAITQ` | stall until the pending FDIV result is in Q | 1~13 | none | `1000000`, `01110 1111 11` | same-word upper sees the new Q |

**Integer arithmetic (IALU, 16-bit, latency 1, no flags)**

| Instr | Fmt | Op | Enc | Notes |
|---|---|---|---|---|
| `IADD` | `IADD VI[id], VI[is], VI[it]` | `id = is + it` | `1000000`, 6-bit `110000` | |
| `ISUB` | `ISUB VI[id], VI[is], VI[it]` | `id = is - it` | `1000000`, `110001` | |
| `IAND` | `IAND VI[id], VI[is], VI[it]` | `id = is & it` | `1000000`, `110100` | |
| `IOR` | `IOR VI[id], VI[is], VI[it]` | `id = is \| it` | `1000000`, `110101` | |
| `IADDI` | `IADDI VI[it], VI[is], Imm5` | `it = is + Imm5` | `1000000`, `110010`, Imm5 at 10:6 | **Imm5 signed: -16..+15** |
| `IADDIU` | `IADDIU VI[it], VI[is], Imm15` | `it = is + Imm15` | `0001000`, Imm15 = bits 24:21 ++ 10:0 | **Imm15 unsigned: 0..32767**. `IADDIU VI[it], VI00, k` is the "load immediate" |
| `ISUBIU` | `ISUBIU VI[it], VI[is], Imm15` | `it = is - Imm15` | `0001001`, same | unsigned 0..32767 |

**Register moves**

| Instr | Fmt | Op | Unit L/T | Enc | Notes |
|---|---|---|---|---|---|
| `MOVE` | `MOVE.dest VF[ft], VF[fs]` | `ft.f = fs.f` | FMAC 4/1 | `1000000`, `01100 1111 00` | P. `MOVE VF00, VF00` is the idiomatic lower NOP |
| `MR32` | `MR32.dest VF[ft], VF[fs]` | `ft.x = fs.y; ft.y = fs.z; ft.z = fs.w; ft.w = fs.x` | FMAC 4/1 | `1000000`, `01100 1111 01` | P. Rotate right by one field |
| `MFIR` | `MFIR.dest VF[ft], VI[is]` | `ft.f = sign_extend32(VI[is])` (as an integer bit pattern, not a float) | FMAC 4/1 | `1000000`, `01111 1111 01` | P. Follow with `ITOF0` to get a float |
| `MTIR` | `MTIR VI[it], VF[fs]fsf` | `VI[it] = low 16 bits of fs.fsf` | IALU 1/1 | `1000000`, `01111 1111 00` | bit pattern; `FTOI0` first to move an integer value |
| `MFP` | `MFP.dest VF[ft], P` | `ft.f = P` | FMAC 4/1 | `1000000`, `11001 1111 00` | P. P not interlocked: use after WAITP or slot counting |

**Load / store (LSU, latency 4, throughput 1; all addresses in qwords; all are E)**

| Instr | Fmt | Op | Enc | Notes |
|---|---|---|---|---|
| `LQ` | `LQ.dest VF[ft], Imm11(VI[is])` | `ft.f = MEM[(Imm11 + is) x 16].f` | `0000000`, Imm11 at 10:0 | Imm11 signed -1024..+1023 qwords. P |
| `LQI` | `LQI.dest VF[ft], (VI[is]++)` | `ft.f = MEM[is x 16].f; is += 1` | `1000000`, `01101 1111 00` | post-increment. P |
| `LQD` | `LQD.dest VF[ft], (--VI[is])` | `is -= 1; ft.f = MEM[is x 16].f` | `1000000`, `01101 1111 10` | pre-decrement. P |
| `SQ` | `SQ.dest VF[fs], Imm11(VI[it])` | `MEM[(Imm11 + it) x 16].f = fs.f` | `0000001` | unselected fields in memory untouched |
| `SQI` | `SQI.dest VF[fs], (VI[it]++)` | `MEM[it x 16].f = fs.f; it += 1` | `1000000`, `01101 1111 01` | post-increment |
| `SQD` | `SQD.dest VF[fs], (--VI[it])` | `it -= 1; MEM[it x 16].f = fs.f` | `1000000`, `01101 1111 11` | pre-decrement |
| `ILW` | `ILW.dest VI[it], Imm11(VI[is])dest` | `VI[it] = low 16 bits of field dest of MEM[(Imm11 + is) x 16]` | `0000100` | **exactly one** of x/y/z/w in dest (several = undefined). Loaded VI is interlocked (4 cycles) |
| `ILWR` | `ILWR.dest VI[it], (VI[is])dest` | same, no offset, no increment | `1000000`, `01111 1111 10` | one field only |
| `ISW` | `ISW.dest VI[it], Imm11(VI[is])dest` | for each selected field: `MEM[...].f = zero_extend32(VI[it])` | `0000101` | upper 16 bits written as 0; several fields allowed |
| `ISWR` | `ISWR.dest VI[it], (VI[is])dest` | same, no offset | `1000000`, `01111 1111 11` | |
| `LOI` | `LOI imm32` (pseudo) | `I = imm32` (written at T; used by the next instruction) | sets I bit (63), lower field = the float bits | occupies the whole lower slot |

**Branches (BRU, latency/throughput 2, one delay slot; all are E)**

| Instr | Fmt | Op | Enc |
|---|---|---|---|
| `B` | `B Imm11` | `PC = PC_delayslot + Imm11 x 8` | `0100000` |
| `BAL` | `BAL VI[it], Imm11` | `VI[it] = PC + 16 (byte address of the word after the delay slot); PC = PC_delayslot + Imm11 x 8` | `0100001` |
| `JR` | `JR VI[is]` | `PC = VI[is]` (byte address, 8-aligned) | `0100100` |
| `JALR` | `JALR VI[it], VI[is]` | `VI[it] = PC + 16; PC = VI[is]` | `0100101` |
| `IBEQ` | `IBEQ VI[it], VI[is], Imm11` | branch if `it == is` | `0101000` |
| `IBNE` | `IBNE VI[it], VI[is], Imm11` | branch if `it != is` | `0101001` |
| `IBLTZ` | `IBLTZ VI[is], Imm11` | branch if `is < 0` (signed 16-bit) | `0101100` |
| `IBGTZ` | `IBGTZ VI[is], Imm11` | branch if `is > 0` | `0101101` |
| `IBLEZ` | `IBLEZ VI[is], Imm11` | branch if `is <= 0` | `0101110` |
| `IBGEZ` | `IBGEZ VI[is], Imm11` | branch if `is >= 0` | `0101111` |

Imm11 is signed, in instruction words, relative to the delay-slot word. Leave one word between the
instruction that writes the tested VI and the branch (flag-test instructions excepted). Assemblers take a
label and compute Imm11.

**Flag operations** - see section 4.5 for semantics. Encodings: `FCEQ 0010000`, `FCSET 0010001`,
`FCAND 0010010`, `FCOR 0010011` (Imm24 at 23:0, bit 24 = 0); `FSEQ 0010100`, `FSSET 0010101`,
`FSAND 0010110`, `FSOR 0010111` (Imm12 = bit 21 ++ bits 10:0, it at 20:16); `FMEQ 0011000`,
`FMAND 0011010`, `FMOR 0011011`, `FCGET 0011100` (it at 20:16, is at 15:11). Latency 1 except
`FSSET`/`FCSET` (4, set at S). The flag tests are IALU-class and may be followed immediately by a branch.

**Random numbers (RANDU)**

| Instr | Fmt | Op | L/T | Enc |
|---|---|---|---|---|
| `RINIT` | `RINIT R, VF[fs]fsf` | `R = low 23 bits of fs.fsf` | 1/1 | `1000000`, `10000 1111 10` |
| `RXOR` | `RXOR R, VF[fs]fsf` | `R ^= low 23 bits of fs.fsf` | 1/1 | `1000000`, `10000 1111 11` |
| `RGET` | `RGET.dest VF[ft], R` | `ft.f = float with sign/exponent 0 01111111 and mantissa R` (1.0 < r < 2.0; same value in every selected field) | 4/1 | `1000000`, `10000 1111 01` (P) |
| `RNEXT` | `RNEXT.dest VF[ft], R` | `R = next(R)` (M-sequence x^23 + x^5 + 1); then as RGET | 4/1 | `1000000`, `10000 1111 00` (P) |

**EFU (VU1 only; result in P; not interlocked; use WAITP or slot counting; throughput = latency - 1)**

| Instr | Fmt | Op | Latency | Enc (`1000000` +) | Valid input range / notes |
|---|---|---|---|---|---|
| `ESADD` | `ESADD P, VF[fs]` | `P = x^2 + y^2 + z^2` | 11 | `11100 1111 00`, dest 1110 | |
| `ERSADD` | `ERSADD P, VF[fs]` | `P = 1 / (x^2 + y^2 + z^2)` | 18 | `11100 1111 01`, dest 1110 | |
| `ELENG` | `ELENG P, VF[fs]` | `P = sqrt(x^2 + y^2 + z^2)` | 18 | `11100 1111 10`, dest 1110 | |
| `ERLENG` | `ERLENG P, VF[fs]` | `P = 1 / sqrt(x^2 + y^2 + z^2)` | 24 | `11100 1111 11`, dest 1110 | normalise a vector: `ERLENG`, then `MFP.w VFn, P` and `MULw.xyz` (there is no `MULp` form) |
| `EATANxy` | `EATANxy P, VF[fs]` | `P = atan(y / x)` | 54 | `11101 1111 00`, dest 1100 | valid 0 <= y <= x, not both 0; series in t = (y - x)/(y + x) |
| `EATANxz` | `EATANxz P, VF[fs]` | `P = atan(z / x)` | 54 | `11101 1111 01`, dest 1010 | valid 0 <= z <= x |
| `ESUM` | `ESUM P, VF[fs]` | `P = x + y + z + w` | 12 | `11101 1111 10`, dest 1111 | |
| `ESQRT` | `ESQRT P, VF[fs]fsf` | `P = sqrt(fs.fsf)` | 12 | `11110 1111 00` | |
| `ERSQRT` | `ERSQRT P, VF[fs]fsf` | `P = 1 / sqrt(fs.fsf)` | 18 | `11110 1111 01` | |
| `ERCPR` | `ERCPR P, VF[fs]fsf` | `P = 1 / fs.fsf` | 12 | `11110 1111 10` | |
| `WAITP` | `WAITP` | stall until P is written | 1~54 | `11110 1111 11` | |
| `ESIN` | `ESIN P, VF[fs]fsf` | `P = sin(fs.fsf)` | 29 | `11111 1111 00` | valid -pi/2 <= x <= +pi/2 (9th-order odd polynomial, coefficients VU p.143) |
| `EATAN` | `EATAN P, VF[fs]fsf` | `P = atan(fs.fsf)` | 54 | `11111 1111 01` | valid 0 <= x <= 1; 15th-order odd series in t = (x - 1)/(x + 1) plus pi/4 (VU p.130) |
| `EEXP` | `EEXP P, VF[fs]fsf` | `P = exp(-fs.fsf)` (**note the minus**) | 44 | `11111 1111 10` | valid 0 <= x; 1/(1 + E1 x + ... + E6 x^6)^4 (VU p.136) |

No EFU instruction sets any flag. Outside the stated ranges the results are not specified; reduce the
argument yourself (e.g. sin on the FMACs with range reduction, or symmetry for atan).

**External units**

| Instr | Fmt | Op | L/T | Enc | Notes |
|---|---|---|---|---|---|
| `XGKICK` | `XGKICK VI[is]` | start GIF PATH1 transfer of the GS packet at qword `VI[is]` | 1~ | `1000000`, `11011 1111 00` | VU1 only. E. Not in the same word as the E bit. See 5.6 |
| `XTOP` | `XTOP VI[it]` | `VI[it] = VIF1_TOP` (read at T) | 1/1 | `1000000`, `11010 1111 00` | VU1 only. E |
| `XITOP` | `XITOP VI[it]` | `VI[it] = VIFn_ITOP` (lower 10 bits on VU1, 8 on VU0) | 1/1 | `1000000`, `11010 1111 01` | E |

---

## 9. Rules that bite (every restriction found in chapters 3-4, plus the EE-manual VIF notes)

Data hazards and timing
1. VF results (uppers, LQ*, MOVE, MR32, MFIR, MFP, RGET, RNEXT) are ready 4 slots later; earlier
   reads **stall** (3/2/1 cycles). Checked per field; VF00 never stalls (VU p.44-46).
2. Q, P, I, R, ACC and the flags are **never interlocked**. Reading Q before slot n+7 (DIV/SQRT) or
   n+13 (RSQRT), or P before slot n+latency, returns the **old** value silently (VU p.34, 47-49).
3. `WAITQ`/`WAITP` stall until the result is written; the upper in the same word as `WAITQ` already sees
   the new Q; `MFP` in the word after `WAITP` sees the new P (VU p.47, 49).
4. A second `DIV`/`SQRT`/`RSQRT` while the FDIV is busy stalls (resource hazard); a second EFU
   instruction while the EFU is in N1..Nn-1 stalls (VU p.46, 48). If a program ends while FDIV/EFU is
   busy, the unit keeps running and writes Q/P later (VU p.54).
5. `ILW`/`ILWR` results are interlocked with 4-cycle latency; IALU results have 1-cycle latency with
   bypass; `MTIR` is 1, `MFIR` is 4 (VU p.44, 49, 366).
6. Flags are set at S and read without interlock: test them in slot n+4 relative to the producing
   upper; stalls in between change which instruction's flags you see (VU p.50-51).
7. The I register is written at T by the LOI word and "used by the next instruction"; do not rely on
   the upper in the same word seeing it (VU p.33, Figure 3-1).

Issue rules
8. No data-dependency stall inside one word: a lower that writes a VF the upper reads (or vice versa)
   exchanges **old** values (VU p.46; direction inferred from the stage model).
9. Same-cycle write to the same VF register: upper wins, lower result discarded **even for different
   fields** (`ADD.xy VF01 | MOVE.w VF01` loses the MOVE) (VU p.44-45; remark on LQ/LQI/LQD/MOVE/MR32/MFIR/MFP/RGET/RNEXT).
10. `LOI` consumes the whole lower slot (I bit = the lower 32 bits are data) (VU p.33, 62).
11. There is no lower `NOP` opcode; use `MOVE VF00, VF00` or whatever the assembler emits (VU p.37).
12. `ILW`/`ILWR` must name exactly one field; "operation is undefined when multiple specifications are
    made" (VU p.168-169).
13. `MULx`/`MADDx` etc. use `fs` as the multiplicand; `fs x 1.0` is exact, `ft x 1.0` may be off by one
    LSB (VU p.85-114 remarks).
14. `OPMULA`/`OPMSUB` operate on x,y,z only (dest fixed to 1110); swap the operands between the two
    halves of a cross product (VU p.116-117).
15. `CLIP` always `CLIPw.xyz`; `FCAND`/`FCEQ`/`FCOR` always write VI01 (VU p.75, 146-149).
16. `SQRT` clears the D status flag; `DIV` 0/0 sets I but not D (VU p.28, 41).
17. `EEXP` computes exp(**-x**); EFU functions are valid only in their stated input ranges (VU p.130-145).

Branches
18. One delay slot, always executed; target is relative to the delay-slot word (VU p.50, 127, 162).
19. Leave one word between the instruction that writes a VI and the `IBxx` that tests it; the flag
    tests (`FCAND FCEQ FCGET FCOR FMAND FMEQ FMOR FSAND FSEQ FSOR`) are the only exception. The manual
    does not define the behaviour if you violate this (VU p.50, 162-167).
20. Branch range: Imm11 x 8 bytes = -1024..+1023 words from the delay slot; `JR`/`JALR` take a byte
    address that must be 8-aligned (VU p.17, 127, 175-176).
21. No instruction may be in the **E-bit delay slot** if it is a branch, `XTOP`, `XITOP`, `XGKICK`, any VU
    Mem load/store (`LQ* SQ* ILW* ISW*`), or another E-bit word (VU p.54 and every affected page).
22. Branch in a branch delay slot: undefined by the manual - avoid.

XGKICK / GIF / VIF
23. `XGKICK` is VU1 only; the GIF reads the packet asynchronously; do not rewrite the kicked region
    until a later kick has issued and the word after it has executed, or the VIF has synchronised
    (`FLUSH`, `MSCALF`) (VU p.52, 196).
24. Back-to-back kicks: the word *after* the second `XGKICK` stalls until the first transfer completes
    (VU p.52).
25. Place `XGKICK` at least 4 words after the last `SQ` into the packet (store latency 4) (VU p.196,
    inference for the number).
26. Never set the E bit on the `XGKICK` word: VIF `FLUSH` may not wait for that transfer (VU p.196,
    EE p.112). Use a separate `NOP[E]` word after it.
27. Read the input base with `XTOP` every run (double buffering toggles it); `XITOP` carries the
    per-call parameter (EE p.99-100, 131).
28. VU Mem/Micro Mem direct EE access is debug-only and only while VU1 is stopped (VU p.55, 362).
29. `MSCAL` waits for the running program but **not** for its GIF transfer; `MSCALF` waits for both
    (EE p.114, 116). Starting VU1 concurrently from VIF and from the EE is indeterminate (VU p.53).
30. A VU1 program stopped by D/T/ForceBreak cannot be restarted by the VIF; the EE must write CMSAR1
    (VU p.21, 362).

---

## 10. Worked example: transform, light, convert and kick one vertex batch

**Everything in this section is my own construction** (register allocation, data layout, GS packet
layout); only the latencies and rules it relies on come from the manual, and each is cross-referenced
to the sections above. The GS-side format (GIFtag PACKED mode, RGBAQ then XYZ2 per vertex, z-buffer
range) is the subject of the GS notes file; here it is assumed that the 4x4 matrix in the header maps
object space straight to GS screen space before the divide (x, y in pixels with the 2048 offset, z in
z-buffer units), so that `FTOI4` on x/y and `FTOI0` on z produce the XYZ2 fields directly.

Input (VU Mem, base from `XTOP`): qwords 0-3 = matrix columns 0-3; qwords 4-6 = 3x3 light/colour
matrix columns (w unused); then per vertex two qwords: position (x,y,z,1) and normal (nx,ny,nz,0).
Vertex count arrives through `XITOP` (VIFcode `ITOP`). Output: GS packet at qword `VI10` (GIFtag already
in place, buffer rotation not shown), two qwords per vertex: RGBAQ (R,G,B,A as integers in the low byte
of x,y,z,w) then XYZ2 (x,y as 12.4 in the low 16 bits of x,y; z as an integer in z; w untouched, so the
buffer's w words must have been zeroed once so that ADC = 0).

```
; ---- entry --------------------------------------------------------------- upper | lower
        NOP                                 XTOP    VI01               ; VI01 = input base (qword)      [7.1]
        NOP                                 XITOP   VI02               ; VI02 = vertex count            [7.1]
        NOP                                 LQ.xyzw VF01, 0(VI01)      ; matrix column 0
        NOP                                 LQ.xyzw VF02, 1(VI01)      ; column 1   (VI01 from XTOP: IALU-class, latency 1, no gap needed) [5.4]
        NOP                                 LQ.xyzw VF03, 2(VI01)
        NOP                                 LQ.xyzw VF04, 3(VI01)
        NOP                                 LQ.xyzw VF05, 4(VI01)      ; light matrix column 0
        NOP                                 LQ.xyzw VF06, 5(VI01)
        NOP                                 LQ.xyzw VF07, 6(VI01)
        NOP                                 IADDIU  VI03, VI01, 8      ; VI03 = first vertex qword
        NOP                                 IADDIU  VI04, VI10, 1      ; VI04 = output cursor, after the GIFtag
        NOP                                 LOI     128.0              ; I = colour scale (I bit; whole lower slot) [3.2]
                                                                       ; VF01..VF07 are valid 4 slots after each LQ; the
                                                                       ; first use (s4 below) is far later, no stall.  [5.2]
; ---- per-vertex loop, 30 words, 0 stall cycles ----------------------------
loop:
s0      NOP                                 LQI.xyzw VF16, (VI03++)    ; P      -> VF16 valid from s4            [5.1]
s1      NOP                                 LQI.xyzw VF17, (VI03++)    ; N      -> VF17 valid from s5
s2      NOP                                 NOP
s3      NOP                                 NOP
s4      MULAx.xyzw  ACC,  VF01, VF16x       NOP                        ; ACC = col0 * P.x           (s4 = s0+4: no stall)
s5      MADDAy.xyzw ACC,  VF02, VF16y       NOP                        ; ACC accumulates: no hazard check on ACC [3.1]
s6      MADDAz.xyzw ACC,  VF03, VF16z       NOP
s7      MADDw.xyzw  VF18, VF04, VF16w       NOP                        ; VF18 = clip/screen pos (w = depth) -> valid s11
s8      MULAx.xyz   ACC,  VF05, VF17x       NOP                        ; lighting: 3x3 * N  (ACC free again: MADDw read it at s7)
s9      MADDAy.xyz  ACC,  VF06, VF17y       NOP
s10     MADDz.xyz   VF19, VF07, VF17z       NOP                        ; VF19.xyz = L*N -> valid s14
s11     NOP                                 DIV  Q, VF00w, VF18w       ; Q = 1/w ; VF18 valid exactly now (s7+4); new Q from s18 (7) [5.2]
s12     NOP                                 NOP
s13     NOP                                 NOP
s14     MAXx.xyz    VF19, VF19, VF00x       NOP                        ; clamp lit colour >= 0 (VF19 valid s14) -> valid s18
s15     NOP                                 MOVE.w VF19, VF00          ; VF19.w = 1.0 (alpha) -> valid s19. Lower writes a VF:
                                                                       ; upper here must not write VF19 or the MOVE is lost [5.3]
s16     NOP                                 NOP
s17     NOP                                 NOP
s18     MULq.xyz    VF18, VF18, Q           NOP                        ; perspective divide; first slot that sees the new Q (s11+7)
                                                                       ; one slot earlier would silently use the previous vertex's Q [5.2]
s19     MULi.xyzw   VF19, VF19, I           NOP                        ; colour * 128 (xyz valid s18, w valid s19) -> valid s23
s20     NOP                                 NOP
s21     NOP                                 NOP
s22     FTOI4.xy    VF18, VF18              NOP                        ; X,Y -> 12.4 (VF18 valid s22) -> xy valid s26
s23     FTOI0.xyzw  VF19, VF19              NOP                        ; RGBA -> integers (valid s23) -> valid s27
s24     FTOI0.z     VF18, VF18              IADDI VI02, VI02, -1       ; Z -> integer; reads z while FTOI4 (xy) is in flight:
                                                                       ; per-field check, no stall [5.2]. z valid s28
s25     NOP                                 NOP
s26     NOP                                 NOP
s27     NOP                                 SQI.xyzw VF19, (VI04++)    ; RGBAQ qword (VF19 valid s27)
s28     NOP                                 IBNE VI02, VI00, loop      ; VI02 written at s24: >= 1 word between [5.4]
s29     NOP                                 SQI.xyz  VF18, (VI04++)    ; branch delay slot (a store is allowed here, only the
                                                                       ; E-bit delay slot forbids it) ; XYZ2 qword (xy s26, z s28)
; ---- after the loop --------------------------------------------------------
s30     NOP                                 NOP
s31     NOP                                 NOP
s32     NOP                                 NOP
s33     NOP                                 XGKICK VI10                ; 4 words after the last SQ (store latency 4) [5.6]
s34     NOP                                 NOP                        ; (next-buffer rotation would go here; if the previous
                                                                       ; run's kick is still in progress this word stalls) [5.6]
s35     NOP[E]                              NOP                        ; E bit in its own word, not on the XGKICK word [5.6, 6.2]
s36     NOP                                 NOP                        ; E-bit delay slot: must not be a branch/load/store/kick/E
                                                                       ; TPC <- address of the word after this one
```

What would happen if the NOPs were removed (same order, packed): `MULAx` right after the second `LQI`
stalls 2 cycles (VF16 ready at s0+4); `DIV` right after `MADDw` stalls 3; `MULq` right after `DIV`
does **not** stall but multiplies by the *previous* vertex's Q - a wrong-answer bug, not a slow one;
`MAX` right after `MADDz` stalls 3; `SQI` right after `FTOI` stalls 3; `IBNE` right after `IADDI`
violates rule 19. Each stall freezes both halves of the word (VU p.44).

Cost: 30 cycles per vertex, of which only 12 words carry an upper instruction and 9 a useful lower.
Software pipelining (processing vertex i's divide/convert/store while vertex i+1 is being transformed)
can approach the 12-upper bound, but note two things that make hand-pipelining this loop hard: (a) the
VF interlock means you cannot read "the old value" of a register that a later-issued instruction is
about to overwrite - the reader stalls and gets the new value - so each in-flight vertex needs its own
registers (unroll and rename); (b) Q is not interlocked, so the `DIV` for vertex i+1 must be issued
*after* the `MULq` for vertex i has read Q, yet early enough for its 7-slot latency. The manual's own
pipelined perspective loop (VU p.330, `PRSP_O`) is the template: a 7-word body with `MULq | DIV` in the
same word (the `MULq` reads the previous `DIV`'s Q, the `DIV` starts the next one), a `MOVE` copy of the
transformed vertex to decouple the two, the `IBNE` two words after its `IADDI`, and an `SQI` in the branch
delay slot. VCL does this transformation automatically from the straight-line form above, which is
the main reason to write the project's microcode in VCL rather than raw vsm.

---

## 11. Sources, verification status and known gaps

Read in full: VU User's Manual chapters 1-4 (VU p.15-198), sections 5.1 (p.200-205), 5.5 (p.220-224),
7.3 (p.362-364), 7.4 (p.365-367), the pipelined sample loop in 7.1 (p.329-330); EE User's Manual
6.3.8 Double Buffering (p.99-100) and the VIFcodes MSCAL/MSCNT/MSCALF/FLUSH/FLUSHE (p.111-116) and the
VIF1_TOP/TOPS/ITOP/ITOPS register pages (p.131-135). Every latency in this file is from the 7.4 table
and was checked against the cycle charts in 3.4. The community instruction manual contains only
encodings (which agree with Sony's) and "PC <- PC + offset + 8" for branches; it has no timing data.

Things the manual does not say (do not assume them from this file):
* What a conditional branch does when its VI operand was written by the immediately preceding word.
* What happens to a branch placed in a branch delay slot.
* Whether VU Mem addresses above the memory size wrap or are masked.
* Whether the upper instruction in the `LOI` word sees the new I (the example uses the next word).
* The exact cycle at which a store becomes visible to the GIF (the "4 words" guidance is inferred
  from the SQ latency of 4).
* Whether `JR`/`JALR` register operands are byte or word addresses is stated only indirectly (`BAL`
  stores `PC + 2 x 8`, `JR` wants a "dword-aligned address"); this file assumes byte addresses.

Text-extraction damage noted while reading: the square-root signs in the SQRT/RSQRT/ELENG/ERLENG/
ERSQRT/ESQRT operation lines are lost (reconstructed from the prose descriptions); the EATANxy
substitution variable is printed as `(y - 1)/(y + x)`, almost certainly `(y - x)/(y + x)` by analogy
with EATAN and EATANxz; the 2.1.1 float-format table and the 7.3 pipeline re-execution figures are
scrambled in the plain-text extraction (the layout file was used for the former).

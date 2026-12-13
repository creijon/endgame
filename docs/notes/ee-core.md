# EE Core (R5900) and VU0 Macro Mode — reference notes

Scope: the Emotion Engine CPU core as a C/C++ + inline-asm programmer sees it, plus VU0 used as
coprocessor 2 (macro mode). Written for the procedural-rendering project (EE builds matrices with VU0
macro code, fills DMA packets in uncached-accelerated memory, kicks VU1 via VIF1). VU micro mode,
VIF, DMAC and GS are covered in sibling notes.

Sources and citation keys (PDF page = printed page in all three):

| Key | Document |
|---|---|
| EEC p.N | EE Core User's Manual v6.0 (April 2002) |
| ISA p.N | EE Core Instruction Set Manual v6.0 |
| VU p.N | VU User's Manual v6.0 (ch 5 Macro Mode, 6.1, 7.4 only) |
| OVW p.N | EE Overview v6.0 (2.2 only, cross-check) |
| EEU | EE User's Manual v6.0 (grepped only for the physical map / DMA channel numbers) |

Statements marked **[derived]** are my inference from the manual text; **[convention]** marks things the
manuals do not state (toolchain / PS2 kernel practice). Where the task brief and the manual disagree I
say so explicitly and the manual wins.

---

## 1. Architecture overview

### 1.1 Identity

- "Superscalar processor with a subset of the 64-bit MIPS IV ISA" (EEC p.14): all MIPS III except
  DMULT/DMULTU/DDIV/DDIVU/LL/LLD/SC/SCD, plus MIPS IV MOVN/MOVZ/PREF, plus Sony extensions
  (3-operand MULT/MADD, pipe-1 MULT1/DIV1 family, 128-bit MMI, EI/DI, funnel shift) (EEC p.33, p.38, p.54).
- 2-way superscalar, **in-order issue and completion**, except: load misses / uncached loads,
  multiply, multiply-accumulate, divide, prefetch and coprocessor instructions may *retire*
  out of order (EEC p.14).
- 128-bit (2×64) datapath, 128-bit system bus, little-endian (EEC p.14, p.39).
- Branch prediction: 64-entry BTAC in the PC unit + 2-bit BHT stored per I-cache line (EEC p.16).
  Only the branch in the **low-order (even-address) slot** of a fetch pair is looked up in the BTAC;
  odd-address branches are not predicted by the BTAC (EEC p.147).
- Coprocessors: COP0 system control, COP1 = FPU, COP2 = VPU0 (VU0 in macro mode). COP3 is always
  unusable (EEC p.74). Status.CU[3:0] = bits 31:28; CU2 (bit 30) must be set to execute COP2 code,
  CU1 (bit 29) for the FPU; COP0 is always usable in kernel mode (EEC p.73-74).

### 1.2 Pipeline (EEC p.18-23)

Six stages, each with two phases:

| Stage | Name | What happens (summary) |
|---|---|---|
| I | Instruction Fetch | sequential/branch/BTAC-predicted/exception address selected |
| Q | Instruction Queue | ITLB translate, I-cache fetch + tag check, BTAC read, SPRAM select bit |
| R | Register Fetch | route to execution units, GPR read, decode, dependency check, issue |
| A | Execution | ALU/shift/logic/MMI complete here; mul/div iterate; load/store VA computed; branch resolved; D-cache/SPRAM/UCAB read starts |
| D | Data Fetch | DTLB/TLB read, cache tag check, data alignment and sign extension, BHT/BTAC update, exceptions detected, COP1/COP2 data obtained |
| W | Write-back | D-cache/SPRAM written, GPR/COP0/COP1/COP2 registers written |

Bypass from D or W to A is provided (EEC p.19). COP1 has an 8-stage pipeline
I Q R T X Y Z S (T = FPR read, S = FPR write; EEC p.21-22). COP2 macro instructions run
I Q R A T X Y Z S (VU p.210). COP1 ops run "simultaneously in I0 and C1", COP2 ops "in I1 and C2"
(EEC p.21, p.23) — but see the *logical* pipe table below, which is what governs issue.

Interlocks: a register-related data hazard (GPR, HI, LO, SA, PC, coprocessor registers) stalls the
reader until the writer's write completes (EEC p.18). There is **no architectural load delay slot**:
hardware interlocks a load-use pair, but the manual recommends not using loaded data in the
very next instruction (EEC p.41). All branches have **one delay slot**; branch-likely nullifies the
slot when not taken (EEC p.44).

### 1.3 Physical pipes, logical pipes, issue rules

Physical pipes (EEC p.16): I0, I1 (each a full 64-bit ALU + shifter + MAC; I0 owns the SA register,
I1 owns the leading-zero counter; both share one 128-bit MMI shifter and fuse into one 128-bit pipe
for MMI ops), LS (128-bit load/store), BR (branch), C1 (FPU), C2 (VPU0).

Instruction categories → logical pipe (EEC Table 1-1/1-2, p.23-25):

| Category | Instructions | Pipe 0 | Pipe 1 | Physical pipe(s) |
|---|---|---|---|---|
| Load/Store | loads, stores, LQ/SQ, PREF, CACHE | | O | LS |
| SYNC | SYNC, SYNC.L, SYNC.P | | O | I1 |
| LZC | PLZCW | | O | I1 |
| ERET | ERET | | O | I1 |
| SA Operate | MTSA/MTSAB/MTSAH/MFSA | O | | I0 |
| COP0 | MFC0/MTC0, TLB ops, EI/DI… | | O | LS |
| COP1 Move | MTC1/MFC1/CTC1/CFC1, LWC1/SWC1 | | O | LS + C1 |
| COP2 Move | QMTC2/QMFC2/CTC2/CFC2, LQC2/SQC2 | | O | LS + C2 |
| COP1 Operate | ADD.S, MUL.S, … | O | | I0 + C1 |
| COP2 Operate | VADD, VMULAx, VCALLMS, … | O | | C2 |
| ALU | arith, shift, logical, trap, SYSCALL, BREAK | O | O | I0 or I1 |
| MAC0 | MULT/MULTU/DIV/DIVU/MADD/MADDU, MFHI/MFLO/MTHI/MTLO | O | | I0 |
| MAC1 | MULT1/DIV1/MADD1…, MFHI1/MFLO1/MTHI1/MTLO1 | | O | I1 |
| Branch | all branches and jumps | O | O | BR |
| Wide Operate | 128-bit MMI | O | | I0 + I1 |

Consequences **[derived]**: at most one load/store per cycle, at most one COP2 arithmetic op per cycle,
one MMI op per cycle; an MMI op occupies both integer pipes so an ALU/MAC1/LZC op cannot
usefully pair with it; MULT (pipe 0) and MULT1 (pipe 1) can pair.

Concurrent-issue matrix (EEC Table 1-3, p.26). Pipe 0 category across, pipe 1 category down.
`O` = can pair; `Y` = pairs but the second stalls 1 cycle in A; `X` = cannot pair.

| Pipe1 \ Pipe0 | SA Op | COP1 Op | COP2 Op | ALU | MAC0 | Branch | Wide Op |
|---|---|---|---|---|---|---|---|
| Load/Store | O | O | O | O | O | O | O |
| ERET | O | O | O | O | O | X | O |
| SYNC | O | O | O | O | O | O | O |
| LZC | O | O | O | O | O | O | Y |
| COP1 Move | O | Y | O | O | O | O | O |
| COP2 Move | O | O | Y | O | O | O | O |
| ALU | O | O | O | O | O | O | Y |
| MAC1 | O | O | O | O | O | O | Y |
| Branch | O | O | O | O | O | X | O |
| COP0 | O | O | O | O | O | O | O |

Illegal / forbidden sequences (EEC p.25): Branch–Branch, Branch–ERET (MIPS rules);
EE-specific: Branch–SYNC.P, Branch–SYNC.L, Branch–CACHE ("CACHE must be directly preceded and
followed by SYNC"); Branch-Likely–MTSA/MTSAB/MTSAH/TLBR/TLBWI/TLBWR. The staging registers
hold one un-issued instruction between Q and R when a pair cannot issue (EEC p.24).
Config.DIE=0 forces single issue (EEC p.78).

### 1.4 Registers (EEC p.60-62)

| Register | Width | Notes |
|---|---|---|
| r0–r31 | 128-bit | Upper 64 bits used only by LQ/SQ and MMI ("parallel") instructions. r0 = 0, r31 = link. |
| HI, LO | 128-bit each | Low 64 = HI0/LO0 (standard MIPS). High 64 = HI1/LO1, written only by the *1 family (MULT1, DIV1, MADD1, MTHI1…). DIV: quotient→LO, remainder→HI. PMFHI/PMFLO/PMTHI/PMTLO and PMULTW family use all 128 bits. |
| SA | 32-bit | Funnel-shift amount for QFSRV; set via MTSAB (bytes) / MTSAH (halfwords); MTSA only for context restore (ISA p.151). Part of saved process state. |
| PC | 32-bit | |

COP0 registers (EEC Table 3-1, p.62):

| No. | Name | Purpose | No. | Name | Purpose |
|---|---|---|---|---|---|
| 0 | Index | TLB index for TLBR/TLBWI | 13 | Cause | last exception (BD, BD2, CE, EXC2, IP, ExcCode) |
| 1 | Random | TLB index for TLBWR | 14 | EPC | exception PC |
| 2 | EntryLo0 | even page (S, PFN, C, D, V, G) | 15 | PRId | Imp = 0x2E |
| 3 | EntryLo1 | odd page | 16 | Config | EC, DIE, ICE, DCE, NBE, BPE, IC, DC, K0 |
| 4 | Context | PTEBase/BadVPN2 | 23 | BadPAddr | bad physical address (bus error) |
| 5 | PageMask | page size | 24 | Debug | BPC, IAB/IABM, DAB/DABM, DVB/DVBM (via MFBPC/MTIAB…) |
| 6 | Wired | wired TLB entries | 25 | Perf | PCCR, PCR0, PCR1 (via MFPC/MTPC/MFPS/MTPS) |
| 8 | BadVAddr | bad virtual address | 28 | TagLo | cache tag low (PTagLo 31:12, D 6, V 5, R 4, L 3) |
| 9 | Count | timer count | 29 | TagHi | cache tag high |
| 10 | EntryHi | VPN2 + ASID | 30 | ErrorEPC | level-2 exception PC |
| 11 | Compare | timer compare | 7, 17-22, 26-27, 31 | — | reserved |
| 12 | Status | CU, DEV, BEV, CH, EDI, EIE, IM, BEM, KSU, ERL, EXL, IE | | | |

Status bits worth knowing (EEC p.73-74): CU[3:0] 31:28; BEV 22 (bootstrap vectors); CH 18 = hit/miss
result of the last DHIN/DHWBIN; EDI 17 (EI/DI usable outside kernel mode); EIE 16 and IE 0 must both
be 1 (and ERL=EXL=0) for interrupts; IM7 bit 15 = timer, IM3:2 bits 11:10 = Int1/Int0; KSU 4:3
(00 kernel, 01 supervisor, 10 user); ERL 2; EXL 1. No software interrupts.

Config (EEC p.78): DIE 18 dual issue, ICE 17 / DCE 16 cache enables (override TLB C field), NBE 13
non-blocking loads + hit-under-miss, BPE 12 branch prediction, K0 2:0 = kseg0 cache mode
(000 cached w/o writeback+write-allocate, 010 uncached, 011 cached WB+WA, 111 uncached accelerated).

Performance counters (EEC p.146): PCR0/PCR1 driven by PCCR.EVENT0/EVENT1. Event names —
PCR0: processor cycle, single issue, branch issued, BTAC miss, ITLB miss, I$ miss, DTLB access,
non-blocking load, WBB single request, WBB burst request, CPU address bus busy, instruction completed,
non-BDS instruction completed, COP2 instruction completed, load completed, no event.
PCR1: low-order branch issued, processor cycle, dual issue, branch mispredicted, TLB miss, DTLB miss,
D$ miss, WBB single/burst unavailable, WBB burst almost full, WBB burst full, CPU data bus busy,
instruction completed, non-BDS instruction completed, COP1 instruction completed, store completed, no event.

### 1.5 Exception vectors (EEC Table 4-1, p.90)

| Vector | Exception | Level | BEV/DEV=0 | BEV/DEV=1 |
|---|---|---|---|---|
| V_RESET_NMI | Reset / NMI | 2 | 0xBFC00000 | 0xBFC00000 |
| V_TLB_REFILL | TLB refill (EXL=0) | 1 | 0x80000000 | 0xBFC00200 |
| V_COUNTER | performance counter | 2 | 0x80000080 | 0xBFC00280 |
| V_DEBUG | debug | 2 | 0x80000100 | 0xBFC00300 |
| V_COMMON | all other level-1 | 1 | 0x80000180 | 0xBFC00380 |
| V_INTERRUPT | interrupt | 1 | 0x80000200 | 0xBFC00400 |

Cause.ExcCode (EEC p.75): 0 Int, 1 Mod, 2 TLBL, 3 TLBS, 4 AdEL, 5 AdES, 6 IBE, 7 DBE, 8 Sys,
9 Bp, 10 RI, 11 CpU (Cause.CE = coprocessor number), 12 Ov, 13 Tr. In a branch delay slot EPC
points at the branch and Cause.BD=1.

---

## 2. Instruction set overview

### 2.1 Groups and formats

I-type (op rs rt imm16), J-type (op target26), R-type (op rs rt rd sa funct) (EEC p.34).
Groups (EEC p.33): load/store; computational; branch/jump; exception (SYSCALL, BREAK, TGE…TNEI);
serialization (SYNC); MIPS IV (MOVN, MOVZ, PREF); COP0; COP1/COP2; EE-specific.

**Not implemented** (EEC p.38): DDIV, DDIVU, DMULT, DMULTU, LL, LLD, SC, SCD. There is no
atomic RMW primitive; use EI/DI (EEC p.49, p.74) **[derived]**. 64-bit operands of 32-bit
mul/div must be properly sign/zero-extended 32-bit values, otherwise the result is unpredictable (EEC p.42).

### 2.2 Loads/stores and alignment

| Size | Alignment required (EEC p.40) |
|---|---|
| halfword | 2 |
| word | 4 |
| doubleword | 8 |
| quadword (LQ/SQ, LQC2/SQC2) | 16 |

Unaligned word/doubleword: LWL/LWR, SWL/SWR, LDL/LDR, SDL/SDR pairs. Unaligned quadword: LQ/SQ
+ QFSRV (EEC p.41).

**Contradiction to note:** EEC p.40 says misaligned accesses "will generate address error
exceptions", but the ISA entries for LQ and SQ state that the **low 4 bits of the effective address
are masked to zero** and that no alignment address error is raised (ISA p.141, p.287). So an
unaligned LQ/SQ silently reads/writes the containing aligned quadword. LQC2/SQC2 are different:
an effective address not on a 16-byte boundary raises an Address Error on the EE side (VU p.236, p.239).

Loads to GPRs are non-blocking; loads to COP1/COP2 registers are always blocking (EEC p.134).
PREF hint 0 = load into D-cache; ignored for uncached space and for pages not in the TLB; may be
dropped if the bus is busy (ISA p.96).

### 2.3 EE-specific multiply/divide (EEC p.54, ISA p.137ff)

| Instruction | Semantics |
|---|---|
| MULT rd, rs, rt / MULTU | HI‖LO = rs×rt (32×32→64); rd = new LO. rd may be r0 for classic form. |
| MADD rd, rs, rt / MADDU | HI‖LO += rs×rt; rd = new LO |
| MULT1 / MULTU1 / MADD1 / MADDU1 / DIV1 / DIVU1 | Same, but on HI1/LO1 and issued to pipe 1 (I1 MAC) |
| MFHI1 / MFLO1 / MTHI1 / MTLO1 | move to/from HI1/LO1 |

Latency: MULT/MADD 4 cycles (throughput 2), DIV 37 (EEC p.58). Two independent 32-bit multiplies
can run in parallel (one on each pipe) **[derived]**.

### 2.4 Multimedia (MMI) instructions — complete list (EEC Table 2-11 p.55-57; one-liners ISA ch 3)

All operate on the full 128-bit GPR as 2×64 / 4×32 / 8×16 / 16×8 lanes.

Arithmetic:

| Mnemonic | Semantics |
|---|---|
| PADDB/H/W, PSUBB/H/W | lane-wise add/sub, 16×8 / 8×16 / 4×32, wrap-around |
| PADDSB/SH/SW, PSUBSB/SH/SW | signed saturating add/sub |
| PADDUB/UH/UW, PSUBUB/UH/UW | unsigned saturating add/sub |
| PADSBH | halfword lanes: upper 64 bits add, lower 64 bits subtract |
| PABSH, PABSW | lane-wise absolute value |
| PMAXH/PMINH, PMAXW/PMINW | lane-wise signed max/min |
| PAND, POR, PXOR, PNOR | 128-bit bitwise |

Multiply / divide (results land in HI/LO lanes and optionally rd):

| Mnemonic | Semantics |
|---|---|
| PMULTW, PMULTUW | 2 pairs of 32-bit (lanes 0 and 2) signed/unsigned multiply → 64-bit results in HI/LO (and rd) |
| PMADDW, PMADDUW, PMSUBW | 2×32 multiply-accumulate into HI/LO |
| PMULTH, PMADDH, PMSUBH | 8 pairs of 16-bit signed multiply (-add/-sub) → 32-bit results in HI/LO |
| PHMADH, PHMSBH | 8×16 multiply then horizontal add/sub of adjacent products |
| PDIVW, PDIVUW | 2 pairs of 32-bit divide (lanes 0, 2); quotient→LO, remainder→HI |
| PDIVBW | 4×32 signed divide by one 16-bit broadcast divisor |
| PMFHI, PMFLO, PMTHI, PMTLO | copy full 128-bit HI / LO to/from rd |
| PMFHL.LW/.UW/.SLW/.LH/.SH | gather HI/LO lanes into rd: LW = low words, UW = high words, SLW = sign-saturated 64→32, LH = low halves, SH = saturated halves (ISA p.227-233) |
| PMTHL.LW | scatter rd words into HI/LO low words |

Shifts:

| Mnemonic | Semantics |
|---|---|
| PSLLH, PSRLH, PSRAH | 8×16 shift by immediate sa (0-15) |
| PSLLW, PSRLW, PSRAW | 4×32 shift by immediate sa |
| PSLLVW, PSRLVW, PSRAVW | shift the low word of each 64-bit half of rt by the low 5 bits of the matching word of rs; each 32-bit result sign-extended to 64 (ISA p.262) |
| QFSRV rd, rs, rt | rd = low 128 bits of (rs‖rt) >> SA; SA from MTSAB/MTSAH; same reg in rs and rt = rotate (ISA p.286) |
| MTSAB rs, imm | SA = ((rs[3:0] XOR imm[3:0]) × 8) bits |
| MTSAH rs, imm | SA = ((rs[2:0] XOR imm[2:0]) × 16) bits |
| MFSA / MTSA | save/restore SA (MTSA only with a value from MFSA) |

Compare / count:

| Mnemonic | Semantics |
|---|---|
| PCEQB/H/W, PCGTB/H/W | lane-wise equal / signed greater-than → all-ones or zero mask |
| PLZCW rd, rs | for each of the two low words: count of leading bits equal to the sign bit, minus 1 (ISA p.215) |

Data rearrangement:

| Mnemonic | Semantics |
|---|---|
| PPACB/H/W | pack lanes of rs,rt into consecutive bytes/halves/words (truncating) |
| PEXTLB/LH/LW, PEXTUB/UH/UW | interleave the lower / upper 64 bits of rs and rt byte/half/word-wise (rs lane above rt lane) — widening/unpack (ISA p.203ff) |
| PEXT5 / PPAC5 | 1-5-5-5 ↔ 8-8-8-8 colour conversion on 4 words |
| PCPYLD / PCPYUD | rd = rs.low64 ‖ rt.low64 / rs.high64 ‖ rt.high64 |
| PCPYH | copy the least-significant halfword of each 64-bit half of rt into all four halfwords of that half (ISA p.189) |
| PINTH, PINTEH | interleave halfwords / even halfwords of rs and rt |
| PREVH | reverse halfword order within each 64-bit half |
| PEXEH, PEXCH, PEXEW, PEXCW | swap even / centre halfwords (words) within 64-bit halves |
| PROT3W | rotate the positions of the low three words of rt (word 3 unchanged) (ISA p.260) |

Load/store: LQ rt, off(base) / SQ rt, off(base) (128-bit, see alignment note above).

MMI latency: ALU-class MMI ops complete in A (1 cycle); MMI multiply 4 cycles latency /
throughput 2; MMI divide 37/37 (EEC p.58).

SA register rules (ISA p.151-153): MTSAB/MTSAH must not be preceded within 3 instructions by
MFSA or QFSRV; MTSA must not be preceded within 3 instructions by MFSA/MTSAB/MTSAH/QFSRV;
SA ops run only in logical pipe 0.

### 2.5 SYNC (EEC p.47, ISA p.121)

| Form | stype | Guarantees |
|---|---|---|
| SYNC / SYNC.L | 0xxxx | All preceding loads and stores complete (loads: data in register; stores: written to D-cache/SPRAM, or driven on the bus and acknowledged). **Flushes the UCAB and the WBB.** |
| SYNC.P | 1xxxx | All preceding instructions complete, *except* multiply, divide, multicycle COP1/COP2 ops and pending loads. |

Neither may be placed in a branch delay slot. Memory ordering of loads/stores as seen outside the
core is otherwise unspecified (EEC p.47).

### 2.6 CACHE instruction (ISA p.294-313; EEC p.135-137)

Format `CACHE op, offset(base)`. Index ops use vAddr[11:6] (D) / vAddr[12:6] (I) as line index
and vAddr[0] as the way; hit ops translate the address and compare tags.

| op | Mnemonic | Target | Action | Required fences |
|---|---|---|---|---|
| 0x00 | IXLTG | I | index load tag → TagLo | SYNC.P before |
| 0x01 | IXLDT | I | index load data → TagLo/TagHi | SYNC.P before |
| 0x02 | BXLBT | BTAC | index load BTAC entry | SYNC.P before & after |
| 0x04 | IXSTG | I | index store tag (can invalidate line) | SYNC.P before |
| 0x05 | IXSDT | I | index store data; invalidates all BTAC | SYNC.P before |
| 0x06 | BXSBT | BTAC | index store BTAC entry | SYNC.P before & after |
| 0x07 | IXIN | I | index invalidate (V←0) | SYNC.P before |
| 0x0A | BHINBT | BTAC | hit invalidate BTAC entries matching vAddr[31:3] | SYNC.P before & after |
| 0x0B | IHIN | I | hit invalidate line + matching BTAC entries | SYNC.P before |
| 0x0C | BFH | BTAC | flush all BTAC | SYNC.P before & after |
| 0x0E | IFL | I | fill line from memory | SYNC.P before & after |
| 0x10 | DXLTG | D | index load tag → TagLo (L 3, R 4, V 5, D 6, PFN 31:12) | SYNC.L before |
| 0x11 | DXLDT | D | index load data word → TagLo | SYNC.L before |
| 0x12 | DXSTG | D | index store tag (used for line lock) | SYNC.L before |
| 0x13 | DXSDT | D | index store data word | SYNC.L before |
| 0x14 | DXWBIN | D | index writeback (if dirty) + invalidate; L,V,D←0 | SYNC.L before & after |
| 0x16 | DXIN | D | index invalidate, no writeback | SYNC.L before |
| 0x18 | DHWBIN | D | hit writeback + invalidate; sets Status.CH | SYNC.L before & after |
| 0x1A | DHIN | D | hit invalidate, no writeback; sets Status.CH | SYNC.L before |
| 0x1C | DHWOIN | D | hit writeback, keep valid (D←0) | SYNC.L before & after |

Hit ops are undefined on uncached, uncached-accelerated and SPRAM addresses. All CACHE ops are
COP0 (kernel mode or CU0) and work regardless of Config.ICE/DCE.

**FlushCache recipe [derived]** — D-cache: 64 sets × 2 ways; I-cache: 128 sets × 2 ways.

```
    sync.l
    # for way in {0,1}, idx in 0..63:  addr = (idx << 6) | way
    cache 0x14, addr($zero)      # DXWBIN
    sync.l                       # ISA: DXWBIN "has to be directly followed by SYNC.L"
    ...
    sync.p
    # for way in {0,1}, idx in 0..127: addr = (idx << 6) | way
    cache 0x07, addr($zero)      # IXIN
    ...
    cache 0x0c, 0($zero)         # BFH (IXIN does not touch the BTAC)
    sync.p
```

Writing back only the lines of one buffer: DHWBIN/DHWOIN per 64-byte line of the buffer's virtual
range, SYNC.L before the sequence and after each (ISA p.299-300).

### 2.7 Latency table (EEC 2.12, p.58)

| Category | Pipe | Latency | Throughput |
|---|---|---|---|
| add/sub/logic, shift/LUI, cond. move, MTHI/MTLO | I0/I1 | 1 | 1 |
| branch/jump | BR | 1 | 1 |
| MULT/MULTU, MADD/MADDU (and *1 on I1) | I0 / I1 | 4 | 2 |
| DIV/DIVU (and DIV1/DIVU1) | I0 / I1 | 37 | 37 |
| load (cache hit) | LS | 1 | 1 |
| store | LS | – | 1 |
| MMI multiply | I0+I1 | 4 | 2 |
| MMI divide | I0+I1 | 37 | 37 |
| MTC1 / MFC1 / LWC1 (hit) | C1+LS | 2 | 1 |
| ADD.S/SUB.S/ABS.S/NEG.S/C.cond, CVT, MUL.S, MOV.S, MADD.S | C1 | 4 | 1 |
| DIV.S, SQRT.S | C1 | 8 | 7 |
| RSQRT.S | C1 | 14 | 13 |

"Latency" for mul/div is to HI/LO/HI1/LO1/rd. Cache-miss cost is not predictable; a D-cache refill
is 4 bus beats ≈ 8 CPU cycles plus arbitration, missed quadword first (EEC p.135).

---

## 3. COP1 FPU (EEC ch 8, p.156-165)

- 32 × 32-bit FPRs, FCR0 (Imp 0x2E) and FCR31, one 32-bit accumulator (ADDA.S, MULA.S, MADDA.S…).
  Single precision only; fixed point is 32-bit two's complement (CVT.W.S / CVT.S.W).
- **Not IEEE 754** (EEC p.31, p.165):
  - No NaN, no ±∞, no denormals. Exponent e=0 is ±0 regardless of fraction (flush to zero).
  - Rounding is **toward zero only**; FCR31[1:0] hardwired to 01; no guard/round/sticky bits, so results can differ from IEEE round-to-zero in the LSB (more for saturating ops).
  - No trapping. FCR31 cause flags I (17) D (16) O (15) U (14) reflect the last op; sticky SI/SD/SO/SU (6:3) accumulate until cleared by CTC1. C bit 23 holds the compare result (BC1T/BC1F).
- Abnormal results (EEC Table 8-4 / 8-6, p.162, p.165):

| Operation | Result | Flag |
|---|---|---|
| x/0 | ±Fmax (0x7F7FFFFF with sign) | D |
| 0/0 | ±Fmax | I |
| sqrt(negative) | sqrt(|x|) | I |
| exponent overflow | ±Fmax | O |
| exponent underflow | ±0 | U |
| CVT.W.S overflow | 2^31−1 or −2^31 | (I per Table 8-6; "none" per Table 8-4) |

- Signed zero follows IEEE for add/sub/mul/max/min; 0/0 and x/0 give 0x7FFFFFFF / 0xFFFFFFFF
  patterns (= ±Fmax) (EEC p.163).
- Pipeline: COP1 ops issue only in logical pipe 0; MFC1 after an FPU op stalls until S stage;
  latencies in §2.7.

---

## 4. COP2 = VU0 macro mode (VU ch 5; EEC 2.10)

Macro mode exists only for VU0. The EE issues COP2 instructions that execute on VU0's FMAC/FDIV
units; a micro program can be started with VCALLMS and the EE can interlock on it (VU p.199).

### 4.1 Register map as seen from the EE (VU p.200-204)

| EE name | VU register | Access |
|---|---|---|
| CPR[2,0..31] | VF00–VF31, 128-bit, fields w z y x = bits 127:96 / 95:64 / 63:32 / 31:0 (VF00 = (0,0,0,1)) | QMTC2/QMFC2, LQC2/SQC2, macro ops |
| CCR[2,0..15] | VI00–VI15 (16-bit, in the low 16 bits; VI00 = 0; VI14 = stack ptr, VI15 = link by convention) | CTC2/CFC2, VIADD… |
| CCR[2,16] | Status flag (SF) | CTC2/CFC2 only |
| CCR[2,17] | MAC flag | read only |
| CCR[2,18] | Clipping flag | CTC2/CFC2 |
| CCR[2,19] | reserved | |
| CCR[2,20] | R register (23-bit LFSR state) | r/w only while VU0 stopped |
| CCR[2,21] | I register (float immediate) | r/w only while VU0 stopped |
| CCR[2,22] | Q register | r/w only while VU0 stopped |
| CCR[2,23..25] | reserved | |
| CCR[2,26] | TPC — PC at which the micro subroutine stopped | read, VU0 stopped |
| CCR[2,27] | CMSAR0 — start address (÷8) for VCALLMSR | r/w any time |
| CCR[2,28] | FBRST — force-break / reset / D-bit / T-bit enables for VU0 and VU1 | r/w any time |
| CCR[2,29] | VPU-STAT — status of VU0, VU1, VIF0 | read any time |
| CCR[2,30] | reserved | |
| CCR[2,31] | CMSAR1 — writing a byte address starts VU1 (write ignored while VU1 runs) | write only |

**Correction to the task brief:** there is no P register in VU0's COP2 control set (VU0 has no EFU);
the P register exists only for VU1 and is visible at VU Mem0 0x4370 along with VU1's other
debug-mapped registers (VU p.222-223). The macro set has no I-bit/immediate field, so the I register
is loaded with CTC2 (VU p.205), and there is no flag-set instruction: flags are written with CTC2 (VU p.209).

Control registers 16-31 are accessible **only** by CTC2/CFC2 (VU p.200). When VU0 is running a micro
program, Status/MAC/Clip reads and Status/Clip writes need VNOP padding (r*/w*, VU p.201); R, I, Q,
TPC are not accessible at all while running.

Flag layouts (VU p.201-202):

| Register | Bits |
|---|---|
| Status (12 bits) | 11:6 sticky DS IS OS US SS ZS, 5:0 D I O U S Z (D divide-by-zero, I invalid, O overflow, U underflow, S sign, Z zero). Writes to bits 5:0 are ignored. |
| MAC (16 bits) | 15:12 O(x y z w), 11:8 U(xyzw), 7:4 S(xyzw), 3:0 Z(xyzw) — bit 3 = Zx … bit 0 = Zw per the diagram order x y z w from MSB |
| Clip (24 bits) | four 6-bit judgements, bit 0 = +x, 1 = −x, 2 = +y, 3 = −y, 4 = +z, 5 = −z for the latest VCLIP; older results shifted up by 6 |

FBRST (VU p.203): bit 0 FB0 force-break VU0, 1 RS0 reset VU0, 2 DE0 D-bit enable, 3 TE0 T-bit
enable; bits 8-11 FB1/RS1/DE1/TE1 for VU1. FB/RS read as 0.

VPU-STAT (VU p.203-204), read only:

| Bit | Name | Meaning |
|---|---|---|
| 0 | VBS0 | VU0 busy executing a micro program (0 = idle: stopped by E bit or reset) |
| 1 | VDS0 | VU0 stopped by D bit |
| 2 | VTS0 | VU0 stopped by T bit |
| 3 | VFS0 | VU0 stopped by force break |
| 5 | DIV0 | VU0 FDIV unit busy |
| 7 | IBS0 | VIF0 busy |
| 8 | VBS1 | VU1 busy |
| 9 | VDS1 | VU1 stopped by D bit |
| 10 | VTS1 | VU1 stopped by T bit |
| 11 | VFS1 | VU1 stopped by force break |
| 12 | VGW1 | VU1 waiting on XGKICK sync with the GIF |
| 13 | DIV1 | VU1 FDIV busy |
| 14 | EFU1 | VU1 EFU busy |

### 4.2 Transfer instructions and the interlock bit (VU p.206, p.226-227, p.234-239)

| Instruction | Transfer | Encoding bit 0 (I) | Behaviour |
|---|---|---|---|
| QMTC2[.I/.NI] rt, fd | GPR[rt] (128) → VF[fd] | type 11, op 00101 | .I: stalls until the preceding VCALLMS micro program ends **or** until the micro program executes an instruction with the M bit set; .NI/default: writes immediately even while a micro program runs |
| QMFC2[.I/.NI] rt, fd | VF[fd] → GPR[rt] | op 00001 | .I: stalls until the micro program ends; .NI: reads immediately |
| CTC2[.I/.NI] rt, id | GPR[rt][31:0] → CCR[id] | op 00110 | as QMTC2 |
| CFC2[.I/.NI] rt, id | CCR[id] (sign-extended) → GPR[rt] | op 00010 | as QMFC2 |
| LQC2 ft, off(base) | memory → VF[ft] | opcode 110110 | no interlock option; writes even while a micro program runs; blocking on D-cache miss; address must be 16-byte aligned |
| SQC2 ft, off(base) | VF[ft] → memory | opcode 111110 | no interlock option; same alignment rule |

Mnemonic without suffix = .NI (I=0). The interlock bit only concerns VCALLMS micro programs:
**macro-instruction hazards are always interlocked** — any transfer that reads or writes a register
the preceding macro op writes stalls until that op completes, regardless of .I/.NI (VU p.234-238).
Throughput/latency of all six transfers: 1/1 (VU p.365-367).

### 4.3 COP2 branches (VU p.206, p.230-233)

BC2F/BC2FL/BC2T/BC2TL test the COP2 condition signal CPCOND, which is **TRUE while a VU1 micro
program is running** (VU p.220, p.230). **This contradicts the task brief ("VU0 running"): the manual
says VU1.** Use VPU-STAT.VBS0 (CFC2 vi29, bit 0) to poll VU0 **[derived]**. Latency 2/2; one delay slot.

### 4.4 Macro calculation instructions (VU p.207-208; syntax from the ch 6 entries)

Encoding (VU p.226-228): COP2 opcode 010010, co=1 (bit 25), dest bits 24:21 = x y z w enable,
ft 20:16, fs 15:11, fd 10:6; bc field bits 1:0 = 00 x, 01 y, 10 z, 11 w; fsf/ftf (bits 22:21 /
24:23) pick a single field for VDIV-class ops. Assembler form: `VOPbc.dest fd, fs, ftbc`, e.g.
`VMADDAx.xyzw ACC, vf2, vf5x`. dest masks which fields are written; unwritten fields keep their value.

| Group | Instructions | Syntax / notes |
|---|---|---|
| FMAC add/sub | VADD, VSUB, VADDA, VSUBA | `VADD.dest fd, fs, ft`; A-forms write ACC |
| … broadcast | VADDbc, VSUBbc, VADDAbc, VSUBAbc | `VADDx.dest fd, fs, ftx` (ft's x broadcast to all fields) |
| … I/Q | VADDi, VADDq, VSUBi, VSUBq, VADDAi, VADDAq, VSUBAi, VSUBAq | `VADDi.dest fd, fs, I` / `… Q` |
| FMAC multiply | VMUL, VMULbc, VMULi, VMULq, VMULA, VMULAbc, VMULAi, VMULAq | `VMULAx.dest ACC, fs, ftx` |
| FMAC multiply-add/sub | VMADD, VMADDbc, VMADDi, VMADDq, VMADDA(bc/i/q), VMSUB(bc/i/q), VMSUBA(bc/i/q) | `VMADDAy.dest ACC, fs, fty` = ACC += fs*ft.y; `VMADDw.dest fd, fs, ftw` = fd = ACC + fs*ft.w |
| max/min | VMAX, VMAXbc, VMAXi, VMINI, VMINIbc, VMINIi | |
| outer product | VOPMULA, VOPMSUB | `VOPMULA.xyz ACC, fs, ft`; `VOPMSUB.xyz fd, fs, ft` → cross product |
| abs / clip | VABS, VCLIP | `VABS.dest ft, fs`; `VCLIPw.xyz fsxyz, ftw` |
| FDIV unit | VDIV, VSQRT, VRSQRT | `VDIV Q, fsfsf, ftftf`; `VSQRT Q, ftftf`; `VRSQRT Q, fsfsf, ftftf` — result only in Q |
| convert | VFTOI0/4/12/15, VITOF0/4/12/15 | `VFTOI4.dest ft, fs` (fixed-point with n fraction bits) |
| moves | VMOVE, VMR32, VMFIR, VMTIR | `VMOVE.dest ft, fs`; `VMR32.dest ft, fs` (rotate fields); `VMFIR.dest ft, is`; `VMTIR it, fsfsf` |
| integer | VIADD, VIADDI, VISUB, VIAND, VIOR | `VIADD id, is, it`; `VIADDI it, is, imm5` (16-bit VI regs) |
| VU-memory load/store | VLQI, VLQD, VSQI, VSQD, VILWR, VISWR | `VLQI.dest ft, (is++)`, `VLQD.dest ft, (--is)`, `VSQI.dest fs, (it++)`, `VILWR.dest it, (is)` — address VU Mem0 (qword units), **not** main memory |
| random | VRINIT, VRGET, VRNEXT, VRXOR | `VRINIT R, fsfsf`; `VRGET.dest ft, R`; `VRNEXT.dest ft, R` |
| control | VNOP, VWAITQ, VCALLMS imm15, VCALLMSR vi27 | VCALLMS address = micro-mem byte address ÷ 8 |

Throughput / latency in cycles (VU p.365-367):

| Instruction class | T / L |
|---|---|
| all FMAC ops (VADD…VMADD…VMAX/VMINI/VOPMULA/VOPMSUB/VABS/VCLIP/VFTOI/VITOF/VMOVE/VMR32/VMFIR/VRGET/VRNEXT), VNOP | 1 / 4 |
| VDIV, VSQRT | 7 / 7 |
| VRSQRT | 13 / 13 |
| VWAITQ | 1-13 |
| VIADD/VIADDI/VISUB/VIAND/VIOR, VMTIR, VRINIT, VRXOR | 1 / 1 |
| VLQI/VLQD/VSQI/VSQD, VILWR/VISWR | 1 / 4 |
| QMTC2/QMFC2/CTC2/CFC2/LQC2/SQC2 | 1 / 1 |
| BC2x | 2 / 2 |

### 4.5 Macro pipeline and hazards (VU p.210-219)

- Macro op pipeline: I Q R A **T X Y Z S** (T = read VF, X-Z execute, S = write VF). FDIV ops:
  T D1…D6 F (VDIV/VSQRT), T D1…DC F (VRSQRT). Only one COP2 Operate issues per cycle (logical pipe 0).
- **Data hazards** are interlocked by hardware **by register number only**: no distinction between
  fields (writing vf1.x then reading vf1.y stalls), and **VFn and VIn are treated as the same
  register** (using vi1 right after writing vf1 stalls). VF00/VI00 are never checked. A dependent
  macro op following an FMAC op stalls ≈3 cycles (RAW); WAW on the same register also stalls.
- ACC, I, Q, R have **no hazard checks**. Back-to-back VMULA→VMADDA→VMADD chains through ACC are
  the designed idiom (the FMAC pipeline handles accumulation internally, as in micro mode); for Q you
  must synchronise with **VWAITQ** (VU p.218) — reading Q (VMULq, VADDq, CFC2 Q) before the FDIV op
  finished yields the old/garbage value.
- **FDIV resource hazard:** a second VDIV/VSQRT/VRSQRT stalls until the first finishes.
- After QMTC2/CTC2/LQC2 the next macro op always stalls 1 cycle so it can use the data (VU p.211).
  An LQC2 D-cache miss is blocking (stalls the following instruction too).
- Reading a macro result with QMFC2/SQC2/CFC2 immediately after the producing op stalls until S
  (≈4 cycles, VU p.213). QMFC2 right after QMTC2 of the same register stalls 2 cycles.
- Reading a VI register incremented by VLQI/VLQD/VSQI/VSQD with CFC2, or reading the Status flag with
  CFC2 after an FMAC op: insert **5 VNOPs** (VU p.214-215). Writing the Status flag with CTC2 after an
  FMAC op: 2 VNOPs.
- VCALLMSR must follow `CTC2 rt, vi27` (CMSAR0) by **two VNOPs** (VU p.218, p.250).
- **W-stage kill rule:** an EE exception kills all in-flight instructions except COP2 divides. Place
  **two VNOPs (or five NOPs)** between any instruction that reads Q and a following
  VDIV/VSQRT/VRSQRT, otherwise an exception between them can corrupt the Q value read (VU p.218).
- Macro ops and EE loads share the D stage: an EE D-cache miss in pipe 1 stalls a COP2 op in the
  same slot (VU p.219).

### 4.6 VCALLMS and mixing micro programs with macro code (VU p.215-217, p.249-250)

- `VCALLMS imm15` starts VU0 micro code at imm15×8; `VCALLMSR vi27` starts at CMSAR0×8. The EE
  continues; the micro program runs until an instruction with the **E bit** (then VPU-STAT.VBS0=0, TPC
  holds the PC). Starting VU0 with VCALLMS while VIF0 issues MSCAL is **undefined** (VU p.249).
- A VCALLMS directly after a macro op stalls 1 cycle (so the micro code sees the result).
- **Any macro instruction issued after VCALLMS stalls at T until the micro program's last
  instruction reaches S** (VU p.215) — i.e. the EE cannot run macro arithmetic concurrently with a VU0
  micro program; it simply waits. A second VCALLMS likewise waits for the first.
- Transfers during a running micro program: QMTC2.NI/CTC2.NI/LQC2 write immediately (only safe for
  registers the micro program does not use); QMTC2.I/CTC2.I stall until the micro program executes an
  instruction with M=1 (the micro program can thereby "open the door" for new input) or ends. Once a
  micro program has released the interlock with M=1, all subsequent instructions must keep M=1;
  toggling is undefined (VU p.217). QMFC2.I/CFC2.I wait for completion and read the final results;
  QMFC2.NI/CFC2.NI/SQC2 read immediately.
- VCALLMS/VCALLMSR have no listed throughput/latency (VU p.365).

### 4.7 Worked example: 4×4 matrix × vector and matrix × matrix

Convention **[convention]**: a matrix is four quadwords, quadword *i* = column *i* (x,y,z,w); a C
`float m[4][4]` with `m[3]` = translation. Then M·v = Σ col_i · v_i, which maps onto the broadcast
FMAC chain (this is exactly the manual's own VCALLMS example, VU p.249):

```
    lqc2   vf1, 0x00(a0)          # column 0 of M
    lqc2   vf2, 0x10(a0)          # column 1
    lqc2   vf3, 0x20(a0)          # column 2
    lqc2   vf4, 0x30(a0)          # column 3
    lqc2   vf5, 0x00(a1)          # v
    vmulax.xyzw  ACC, vf1, vf5x   # ACC  = col0 * v.x
    vmadday.xyzw ACC, vf2, vf5y   # ACC += col1 * v.y
    vmaddaz.xyzw ACC, vf3, vf5z   # ACC += col2 * v.z
    vmaddw.xyzw  vf6, vf4, vf5w   # vf6  = ACC + col3 * v.w
    sqc2   vf6, 0x00(a2)          # stalls until vf6 is written (S stage, 4 cycles after issue)
```

Timing **[derived from VU p.211-213, p.365]**: the first FMAC op stalls 1 cycle after the last LQC2;
the four FMAC ops issue one per cycle (throughput 1); the result is in vf6 four cycles after
`vmaddw` issues, and `sqc2` interlocks on it. There are no RAW stalls inside the chain because the
accumulation goes through ACC, which is not hazard-checked.

Matrix × matrix (C = A·B; A in vf1-vf4, B in vf5-vf8, C to vf9-vf12), 16 FMAC ops:

```
    vmulax.xyzw  ACC, vf1, vf5x        # column 0 of C = A * B.col0
    vmadday.xyzw ACC, vf2, vf5y
    vmaddaz.xyzw ACC, vf3, vf5z
    vmaddw.xyzw  vf9, vf4, vf5w
    vmulax.xyzw  ACC, vf1, vf6x        # column 1
    vmadday.xyzw ACC, vf2, vf6y
    vmaddaz.xyzw ACC, vf3, vf6z
    vmaddw.xyzw  vf10, vf4, vf6w
    vmulax.xyzw  ACC, vf1, vf7x        # column 2
    vmadday.xyzw ACC, vf2, vf7y
    vmaddaz.xyzw ACC, vf3, vf7z
    vmaddw.xyzw  vf11, vf4, vf7w
    vmulax.xyzw  ACC, vf1, vf8x        # column 3
    vmadday.xyzw ACC, vf2, vf8y
    vmaddaz.xyzw ACC, vf3, vf8z
    vmaddw.xyzw  vf12, vf4, vf8w
    sqc2   vf9,  0x00(a2)              # first store waits ~4 cycles after the last vmaddw of its chain
    sqc2   vf10, 0x10(a2)              # … by then vf10 etc. are mostly ready
    sqc2   vf11, 0x20(a2)
    sqc2   vf12, 0x30(a2)
```

≈16 issue cycles + 4 cycles drain; the chains are independent so no stalls between them. Keep the
EE busy with integer work in pipe 1 during the chain if possible (COP2 Operate uses pipe 0 only).

GCC inline-asm form **[convention — verify against the installed ee-binutils; ps2sdk code prefixes
registers with `$` (`$vf1`, `$ACC`), older SCE code writes them bare]**:

```c
/* out, m, v must be 16-byte aligned: LQC2/SQC2 raise an address error otherwise. */
static inline void vu0_mat_vec(float *out, const float *m, const float *v)
{
    __asm__ __volatile__(
        "lqc2   $vf1, 0x00(%1)\n\t"
        "lqc2   $vf2, 0x10(%1)\n\t"
        "lqc2   $vf3, 0x20(%1)\n\t"
        "lqc2   $vf4, 0x30(%1)\n\t"
        "lqc2   $vf5, 0x00(%2)\n\t"
        "vmulax.xyzw  $ACC, $vf1, $vf5\n\t"
        "vmadday.xyzw $ACC, $vf2, $vf5\n\t"
        "vmaddaz.xyzw $ACC, $vf3, $vf5\n\t"
        "vmaddw.xyzw  $vf6, $vf4, $vf5\n\t"
        "sqc2   $vf6, 0x00(%0)\n\t"
        : : "r"(out), "r"(m), "r"(v) : "memory");
}
```

GCC does not allocate VF registers, so no VF clobber list exists; the `"memory"` clobber is what
keeps the compiler from reordering loads/stores around the block. If the matrix was just written by
cached C code, SQC2 writes to the D-cache like any store — the DMA/cache rules of §6.4 apply.

---

## 5. Memory management (EEC ch 5)

### 5.1 Physical address map as the EE core sees it

| Physical range | Contents | Source |
|---|---|---|
| 0x00000000–0x0FFFFFFF | Main memory (max 256 MB; retail PS2 has 32 MB) | OVW p.25 |
| 0x10000000–0x11FFFFFF | EE registers (timers, DMAC, VIF, GIF, IPU, SIF, INTC…) | OVW p.25 |
| 0x11000000 Micro Mem0 (4 KB), 0x11004000 VU Mem0 (4 KB), 0x11008000 Micro Mem1 (16 KB), 0x1100C000 VU Mem1 (16 KB) | VU memories, EE-accessible | EEU 2.2.2 |
| 0x12000000–0x13FFFFFF | GS privileged registers | OVW p.25, EEU 2.2 |
| 0x14000000–0x1FBFFFFF | reserved | OVW p.25 |
| 0x1FC00000–0x1FFFFFFF | Boot ROM (max 4 MB) | OVW p.25 |
| 0x20000000–0x3FFFFFFF, 0x80000000– | **not mounted: bus error** | EEU 2.1.2 |
| 0x70000000 | **SPRAM does not have a physical address**: it is selected by the TLB S bit (see 5.4). 0x70000000 is the PS2 kernel's chosen *virtual* address **[convention, not in any manual]** | EEC p.125 |

SPR DMA: DMAC channel 8 = fromSPR (D8_CHCR at 0x1000D000, D8_SADR = SPR-side address),
channel 9 = toSPR (D9_CHCR at 0x1000D400); these two are the burst-mode channels (EEU, DMAC chapter).
From the core's side DMA to SPRAM uses a dedicated write signal + 10-bit qword address, with the DMAC
having priority over the CPU on simultaneous access (EEC p.139).

### 5.2 Virtual address space (EEC p.113-117)

| Segment | Range | Mode | Translation | Cache mode |
|---|---|---|---|---|
| useg / kuseg | 0x00000000–0x7FFFFFFF | all | TLB (ASID extended) | per TLB entry C field |
| kseg0 | 0x80000000–0x9FFFFFFF | kernel | unmapped: PA = VA − 0x80000000 (→ 0..0x1FFFFFFF) | Config.K0 (normally cached) |
| kseg1 | 0xA0000000–0xBFFFFFFF | kernel | unmapped: PA = VA − 0xA0000000 | **uncached** |
| sseg / ksseg | 0xC0000000–0xDFFFFFFF | supervisor, kernel | TLB | per TLB entry |
| kseg3 | 0xE0000000–0xFFFFFFFF | kernel | TLB | per TLB entry |

Only 32-bit addresses; upper 32 bits of a 64-bit address are ignored, no sign-extension requirement
(EEC p.28). When Status.ERL=1 (level-2 handler) kuseg is unmapped and uncached, PA = VA (EEC p.116).
Accessing a segment not allowed in the current mode → Address Error.

### 5.3 TLB (EEC p.28, p.120-124, p.127)

48 entries, fully associative, each mapping an even/odd page pair (96 pages); page sizes 4 KB, 16 KB,
64 KB, 256 KB, 1 MB, 4 MB, 16 MB; 2-entry ITLB, 4-entry DTLB in front. Multiple matches are
undefined (software must prevent them). G=1 ignores ASID. Entry layout (Fig 5-9):

| Bits | Field | Meaning |
|---|---|---|
| 120:109 | MASK | page size mask |
| 95:77 | VPN2 | virtual page number ÷ 2 |
| 76 | G | global |
| 71:64 | ASID | |
| 63 | **S** | 1 = this entry maps the **scratchpad RAM** |
| 57:38 / 25:6 | PFN (odd / even) | physical frame number |
| 37:35 / 5:3 | **C** (odd / even) | cache mode: **2 = uncached, 3 = cached (write-back, write-allocate), 7 = uncached accelerated**; others reserved |
| 34 / 2 | D | writable |
| 33 / 1 | V | valid |

COP0 interface: PageMask(5), EntryHi(10), EntryLo0(2) carries S + even page, EntryLo1(3) odd page,
Index(0), Random(1), Wired(6), Context(4), BadVAddr(8); TLBR / TLBWI / TLBWR (EEC p.127).
Follow a TLB write with SYNC.P (EEC p.140 sample).

### 5.4 Cache modes, UCAB and WBB (EEC p.17, p.126, p.141)

| C | Mode | Behaviour |
|---|---|---|
| 3 | Cached | Write-back, write-allocate: a store miss first reads the 64-byte line, then merges. |
| 2 | Uncached | Every access goes to the bus, in program order; stores bypass the D-cache completely. Uncached loads do not stall the pipe until a dependent load/store/prefetch, a D-cache miss, a UCAB miss or another uncached load is issued. |
| 7 | Uncached accelerated (UCA) | **Loads:** on a miss the core fetches **128 bytes (8 qwords)** into the UCAB (a 128-byte, 1-line, direct-mapped, read-only buffer tagged by PA[31:7]); subsequent UCA loads that hit are served from it. The UCAB is invalidated by a UCAB miss (refill), **any store**, SYNC/SYNC.L, or an exception. **Stores:** go through the 8-entry × 16-byte WBB, which *gathers* sequential stores into one qword as long as they stay within the same qword and have the same attributes; gathering stops on a different attribute/address, any load, SYNC/SYNC.L, or an exception. |

UCA/uncached loads and stores are always issued to the bus in program order; cached loads may
overtake buffered stores unless a SYNC/SYNC.L intervenes (EEC p.138).

**Kernel windows [convention].** The EE Core manual defines only the C-field encodings above; it
does not mention 0x20000000 or 0x30000000. The PS2 kernel sets up TLB entries that alias main RAM
at virtual 0x20000000.. with C=2 (uncached) and at 0x30000000.. with C=7 (uncached accelerated),
and maps SPRAM at virtual 0x70000000 with S=1. Physically, 0x20000000-0x3FFFFFFF is a bus-error
region (EEU 2.1.2), which is why those windows can only be virtual aliases. Config.ICE/DCE override
the TLB C field (EEC p.78).

### 5.5 Scratchpad mapping (EEC p.125, p.140)

- 16 KB, 1024 × 128 bits; must be mapped as one contiguous 16 KB-aligned virtual range by a TLB
  entry with S=1, MASK=0, both D bits equal, both V bits equal; PFN and C are ignored (C reads back
  as 2 = uncached). Recommended writable entry: EntryLo0 = 0x8000001E, EntryLo1 = 0x0000001E.
- The odd 16 KB partner of that page pair cannot be mapped as a 16 KB page (would be a multiple
  match); map it as 4 × 4 KB pages or leave it unused.
- The low 14 bits of the VA index SPRAM; the upper 18 bits hit the TLB to find the S bit (EEC p.139).
- SPRAM and the D-cache share one access path: only one of them can be accessed per CPU cycle.

---

## 6. Caches (EEC ch 6)

### 6.1 Organisation (EEC p.130-133)

| | Instruction cache | Data cache |
|---|---|---|
| Size | 16 KB | 8 KB |
| Ways | 2 | 2 |
| Line / refill | 64 B / 64 B | 64 B / 64 B |
| Sets | 128 (index = VA[12:6]) | 64 (index = VA[11:6]) |
| Index / tag | virtual index, physical tag | virtual index, physical tag |
| Tag bits | V, LRF | D, V, LRF, Lock |
| Policy | — | write-back, write-allocate |
| Bus to core | 64-bit (2 instr/cycle) | 128-bit (1 qword/access) |
| Miss restart | after whole line arrives | early restart on missed qword |
| Snooping | none | none — **software must use CACHE ops for coherency** |

Replacement is LRF (least recently filled, one bit per way, flipped on refill; loads/stores do not
touch it). Locked lines are never replaced; an invalid I-cache way is refilled first. Refill order:
missed qword first, then sequentially wrapping (EEC p.134-135). Tags are zeroed at reset.

### 6.2 Non-blocking loads, hit under miss (EEC p.134-135, p.141)

With Config.NBE=1 a GPR load miss (or uncached / UCAB-miss load) does not stall the pipe until:
an instruction depends on the pending load (loads/stores/prefetch excepted), a second D-cache
miss or UCAB miss occurs, an uncached load is issued, or pipe 0 stalls. Hit-under-miss lets later
loads/stores/prefetches proceed while a miss is outstanding. COP1/COP2 loads are always blocking.

### 6.3 Writeback and line lock (EEC p.135-137)

- A dirty line is written back when it is evicted by a read or write miss, or by DXWBIN (any dirty
  line), DHWBIN / DHWOIN (on hit).
- **Lock** a line: write TagLo (PTagLo=PA[31:12], D=V=L=1) with MTC0 $28, `sync.l`, `cache dxstg`,
  `sync.l`; then stores to it stay in cache and never set Dirty. Unlock with D=V=1, L=0. Re-locking a
  locked line or locking both ways of a set is undefined. Misses to a set with a locked way are
  blocking.

### 6.4 Data consistency with DMA and SPRAM

The manual's statements: no cache snooping, "CACHE instructions are used to keep coherency with
memory" (EEC p.130); uncached/UCA stores bypass the cache (p.138); SYNC/SYNC.L flushes the WBB and
UCAB (ISA p.121); "the capability to retain data consistency between address spaces mapped into the
caches and SPRAM is not provided" (p.138). Resulting rules **[derived]**:

| Situation | What to do |
|---|---|
| CPU wrote a buffer through a **cached** mapping, DMA (VIF1/GIF/SPR) will read it | Write back the lines: DHWBIN/DHWOIN per line, or a full DXWBIN sweep (§2.6), with SYNC.L before and after; then kick the DMA. |
| DMA will **write** a buffer that the CPU reads through a cached mapping | Invalidate the lines (DHIN, or DHWBIN if they could be dirty) **before** starting the DMA, so that no stale dirty line is evicted on top of the DMA data; do not touch the buffer until the DMA is done. |
| CPU wrote a buffer through an **uncached-accelerated** (C=7) mapping, DMA will read it | Stores sit in the WBB until gathering ends; execute **SYNC.L** before writing the DMA kick register so the data is on the bus first. |
| CPU reads DMA-produced data through a UCA mapping | UCAB may hold up to 128 stale bytes: execute SYNC.L (or any store) after the DMA completes, before reading. |
| CPU writes through an uncached (C=2) mapping | Ordered on the bus; still SYNC.L before the kick to be safe with respect to the WBB. |
| SPRAM | No coherence with the caches at all; data moves only via explicit loads/stores or the fromSPR/toSPR DMA channels. |
| New code written to memory (loader, self-modifying) | Write back D-cache lines, then IXIN/IHIN the I-cache lines and BFH the BTAC, with SYNC.L / SYNC.P fences as in §2.6. |

Uncached-accelerated is the right mode for building DMA packets: sequential stores are
gathered into qword bus writes with no write-allocate read, and the 128-byte UCAB makes sequential
reads cheap; just remember the SYNC.L before the kick and that any store invalidates the UCAB.

---

## 7. Rules that bite

1. **LQ/SQ never fault on misalignment** — the low 4 address bits are masked (ISA p.141, p.287);
   you get the wrong quadword silently. LQC2/SQC2 *do* fault (VU p.236, p.239). Align every
   128-bit object to 16 bytes.
2. **LQC2/SQC2 are blocking on a D-cache miss**, and COP1/COP2 loads are never non-blocking
   (EEC p.134, VU p.210).
3. **No LL/SC, no 64-bit MULT/DIV** (EEC p.38). GCC's `__sync_*` builtins will not work natively.
4. **MMI ops occupy both integer pipes**; ALU/MAC1/LZC ops paired with them stall 1 cycle (EEC p.26).
   A COP2 arithmetic op and a COP2 move in the same cycle also cost a 1-cycle stall; two COP2
   arithmetic ops never dual-issue.
5. **Branch delay slot restrictions**: never put SYNC.L/SYNC.P/CACHE in a delay slot; never put
   MTSA/MTSAB/MTSAH/TLBR/TLBWI/TLBWR in a branch-likely delay slot (EEC p.25).
6. **CACHE needs fences**: SYNC.L (D-cache ops) or SYNC.P (I-cache/BTAC ops) directly before, and
   after writeback/fill ops (ISA p.294-313). Hit ops on uncached/UCA/SPRAM addresses are undefined.
7. **SA register**: don't read SA (MFSA/QFSRV) in the 3 instructions before MTSAB/MTSAH; MTSA only
   restores an MFSA value (ISA p.151-153).
8. **64-bit arithmetic** on values that are not proper 32-bit sign/zero extensions gives
   unpredictable MULT/DIV results (EEC p.42).
9. **BTAC only predicts even-address branches** (EEC p.147); hot loop branches at odd word addresses
   are mispredicted.
10. **VU0 macro hazards are by register number**: vf3 and vi3 are the same register to the
    interlock logic; field masks are ignored; VF00/VI00 are exempt (VU p.210).
11. **Q is not interlocked**: always VWAITQ between VDIV/VSQRT/VRSQRT and the use of Q
    (VU p.218); and put 2 VNOPs / 5 NOPs between a Q read and the next FDIV op (W-stage-kill rule).
12. **Reading flags / auto-incremented VI with CFC2 needs 5 VNOPs** after the producing op; writing
    the Status flag with CTC2 needs 2 VNOPs; VCALLMSR needs 2 VNOPs after CTC2 CMSAR0 (VU p.214-218).
13. **Macro ops after VCALLMS wait for the micro program to finish** — VU0 micro and macro do not
    run concurrently (VU p.215). Don't VCALLMS while VIF0 might MSCAL (undefined, VU p.249).
14. **QMTC2/CTC2 without .I write VU0 registers immediately** even while a micro program runs
    (VU p.235, p.238); use .I (and the M bit on the micro side) or avoid shared registers. Once a micro
    program sets M=1 it must keep it set (VU p.217).
15. **BC2T/BC2F test VU1, not VU0** (VU p.220, p.230). Poll VPU-STAT for VU0.
16. **Control registers CCR 16-31 are CTC2/CFC2 only**; R/I/Q/TPC are inaccessible while VU0 runs
    (VU p.200-201). CMSAR1 writes are dropped while VU1 is running (VU p.201).
17. **Status.CU2 (bit 30) must be set** or every COP2 instruction raises Coprocessor Unusable
    (EEC p.73-74); same for CU1 and the FPU.
18. **FPU is not IEEE**: round toward zero only, no NaN/Inf/denormals, x/0 = ±Fmax silently
    (EEC p.162-165). Code that tests for NaN/Inf or relies on round-to-nearest misbehaves.
19. **DMA coherency is manual**: write back cached buffers (or build them in UCA/uncached space),
    SYNC.L before kicking, invalidate before DMA writes, SYNC.L before reading UCA data after DMA
    (§6.4). Any store invalidates the UCAB (EEC p.141).
20. **Dirty-line eviction can clobber DMA output**: invalidate (DHIN) the destination lines *before*
    starting a DMA that writes memory the CPU previously wrote through the cache.
21. **SPRAM TLB entry** must be 16 KB-aligned, MASK=0, S=1, with the odd partner page mapped as
    4 KB pages or not at all; the D-cache and SPRAM cannot be accessed in the same cycle (EEC p.125, p.139).
22. **Uncached-accelerated store gathering stops on any load** (EEC p.126) — interleaving reads into
    a packet-building loop costs bus transactions; batch the stores.
23. **Exceptions in a delay slot** report the branch's address with Cause.BD=1 (EEC p.91); in a
    level-2 handler, internal exceptions make ERET unusable (EEC p.92).
24. **Multiple TLB matches are undefined** (EEC p.120); 0x20000000–0x3FFFFFFF and ≥0x80000000
    *physical* are bus-error regions (EEU 2.1.2), so those windows must be TLB aliases of main RAM.

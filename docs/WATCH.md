# Watch list: PowerPC and Mac OS 9

Checked 2026-12-05.

Mac OS 8.1 is the last 68k release. 8.5 and later need PowerPC; 9.2.2
officially needs a G3.

## Emu68 PowerPC (PiStorm)

- Branch `1_1_wip` of https://github.com/michalsc/Emu68 has an active PowerPC
  JIT (`src/PPC_*.cpp`, commits up to 2026-12-04).
- Its `AGENTS.md` describes "a PowerPC-compatible CPU running alongside" the
  68040, and rules out any interface for running native ARM code.
- Reading PVR there returns `0xEE68` plus the Emu68 version, which is not a
  CPU any Mac OS release knows.
- 68040 MMU emulation is listed as planned.
- The PowerPC support found in the tree is aimed at AmigaOS use (WarpOS).

**Not checked:** how complete the supervisor mode and PowerPC MMU are, and
whether the PPC core is usable in a release.

**Idea to evaluate later (a hypothesis, nothing tested):** run Mac OS in the
style of SheepShaver, with a patched ROM, on the Emu68 PowerPC core. SheepShaver
itself stops at Mac OS 9.0.4.

Re-check when Emu68 1.1 is released.

## PowerPC accelerator boards

**Idea to evaluate later (a hypothesis, nothing tested):** CyberStorm PPC and
Blizzard PPC boards carry a 603e or 604e, CPUs that Mac OS knows. The same
SheepShaver-style backend could in principle run on them, giving PowerPC work
real hardware before Emu68's PowerPC core is released.

To check first: how the 68k and PowerPC sides share memory and keep caches
coherent on these boards, and what WarpOS and PowerUP let a program control
on the PowerPC side (supervisor mode, exception vectors, memory mapping).

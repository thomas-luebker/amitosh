# Provenance

| Path | Origin | Licence |
|---|---|---|
| `src/basilisk/` | Basilisk II, https://github.com/cebix/macemu at `0fc600a0ea8424130dbde627f6f3f752a229e978`; modified for Amitosh | GPL v2 or later |
| `upstream/shapeshifter/` | ShapeShifter 3.11 source, Aminet `misc/emu/ShapeShifter_src.lha`; unmodified reference | ISC, Copyright (c) 2001 Christian Bauer |
| `src/amiga/ReserveLow.asm` | ReserveLow 1.1 by Laine Jones, https://github.com/lainejones/ShapeShifter at `7b8373d`; adapted for Amitosh | ISC, Copyright (c) 2001 Christian Bauer (licence of that repository; later changes by Laine Jones) |
| `src/amiga/PrepareEmul.asm` | ShapeShifter 3.11 `PrepareEmul.asm`, Christian Bauer and Dirk-Michael Brosig; adapted | ISC |
| `docs/BasiliskII-*` | documentation from the Basilisk II repository | GPL v2 or later |
| `src/amiga/` | new for Amitosh, except the two files above | GPL v2 or later |

The direct A-line handler in `src/basilisk/AmigaOS/asm_support.asm` follows
ShapeShifter's A-line vector (`MacEmul.asm`, Copyright (c) Christian Bauer, ISC).

The supervisor mode (`src/basilisk/AmigaOS/super_asm.asm`, `super_amiga.cpp`)
ports from ShapeShifter, Copyright (c) 2001 Christian Bauer, ISC: the
`ExitIntr`/`LaunchPoint` scheduler patches and the switch into exec's `Switch`
and the vector handler with a task test (`MacEmul.asm`). The ISC permission notice is in
`super_asm.asm`.

From the ShapeShifter continuation (same repository and commit as above, Laine
Jones), besides `ReserveLow.asm`: the `_DisposeHandle` check and the vector 16
fix (`emul_op.cpp`), the fake SCC read value (`rom_patches.cpp`), the SANA-II
receive length (`ether_amiga.cpp`) and the slow-seek test (`gui/precheck.c`).
Their licence:

    ISC License

    Copyright (c) 2001 Christian Bauer <www.cebix.net>

    Permission to use, copy, modify, and/or distribute this software for any
    purpose with or without fee is hereby granted, provided that the above
    copyright notice and this permission notice appear in all copies.

    THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
    WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
    MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
    ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
    WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
    ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
    OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

Following https://github.com/kanjitalk755/macemu (`cd4d1505`, GPL v2 or later):
`ADBOp()` without a completion routine returns `noErr`, Time Manager tasks that
are due now expire, and `PrimeTime(0)` continues the delay left in `tmCount`.
Queueing mouse button changes is that repository's idea too; the code is ours.

QuickDraw acceleration (`src/basilisk/AmigaOS/qdaccel_amiga.cpp`, `include/qdaccel.h`, the `_QDBlt*`
stubs in `asm_support.asm`) follows ShapeShifter's `MacEmulQDAccel.asm` (ISC, notice above): the BitBlt
vector at `$1A00`, its caller's frame offsets (transfer mode, pattern, clip rectangle) and the card calls
used. The code is ours.

The `ltlk` and `ppci -16409` patches (`rsrc_patches.cpp`, `hwpatch.h`) follow
ShapeShifter's `MacEmulPatches.asm` (ISC, notice above).

Some ShapeShifter files also name other authors (PrepareEmul.asm: Dirk-Michael
Brosig). Keep file headers intact when porting code.

ISC code may be moved into the GPL parts if its copyright notice goes with it.
GPL code must not be moved the other way.

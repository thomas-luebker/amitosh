/*
 *  boot_wait.h - the Mac ROM's wait for a SCSI startup disk
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  No system calls: used by main.cpp, emul_op.cpp, rom_patches.cpp and by
 *  tests/bootwait_test.c.
 *
 *  What the ROM does (Quadra 700/900 ROM, Start Manager at $1460, reached
 *  from the boot code at $135C before it looks for a startup disk):
 *
 *    _InternalWait GetWaitFlags (XPRAM $01 & $E0). Bit 7 set = "dynamic
 *    wait disabled": return at once. Otherwise
 *    _InternalWait GetTimeout   (XPRAM $01 & $1F seconds, 0 = 20 s), and
 *    take the default startup SCSI ID from low memory $0C2F (XPRAM $03 & 7,
 *    or the SCSI ID of the default startup driver refnum -33..-40 in XPRAM
 *    $7A-$7B). Then poll the drive queue every 15 ticks for a drive whose
 *    dQRefNum is -33-ID, until Ticks passes the timeout. On timeout it sets
 *    bit 7 itself (DisableDynWait).
 *
 *  Amitosh's disks are .Disk/.AppleCD/.Sony drives, never a SCSI driver
 *  refnum, so whenever the ROM decides to wait it waits out the whole
 *  timeout (up to 31 s) before the Happy Mac. Bit 7 did not stay set: EmulOp
 *  CLKNOMEM clobbered d0, so every multi-byte _ReadXPRam/_WriteXPRam turned
 *  its later bytes into writes to XPRAM $01 ($8438, see clknomem.h; on the
 *  Amigo guest $01 held $0E, a 14 s wait), and the Mac clears it
 *  (EnableDynWait) when a SCSI device answers at the default ID.
 *
 *  Amitosh turns the wait off twice: the bne.s after GetWaitFlags becomes a
 *  bra.s (found by pattern, so any ROM with the same code), and XPRAM $01
 *  keeps bit 7 set on load and on every write, for ROMs where the pattern is
 *  not found. The Startup Disk control panel is not affected: it writes the
 *  default device at XPRAM $78-$7B, which the wait does not use for our disks.
 */
#ifndef BOOT_WAIT_H
#define BOOT_WAIT_H

#define BW_XPRAM_FLAGS		0x01	/* InternalWaitFlags (bits 5-7) and timeout (bits 0-4) */
#define BW_DYNWAIT_OFF		0x80	/* bit 7: do not wait for the default SCSI startup device */

/* Seconds the ROM would wait, from XPRAM $01 (0 means the ROM's default of 20) */
static inline unsigned bw_timeout_secs(unsigned char flags)
{
	unsigned t = flags & 0x1f;
	return t ? t : 20;
}

static inline int bw_wait_enabled(unsigned char flags)
{
	return (flags & BW_DYNWAIT_OFF) == 0;
}

/* SCSI ID of a SCSI driver refnum (-33..-40), or -1 for any other driver */
static inline int bw_refnum_scsi_id(int refnum)
{
	return (refnum <= -33 && refnum >= -40) ? -33 - refnum : -1;
}

/*
 *  The start of the wait:
 *    move.w #2,a0 ; _InternalWait (GetWaitFlags) ; andi.b #$80,d0 ; bne.s done
 *    suba.l a0,a0 ; _InternalWait (GetTimeout)
 *  Returns the ROM offset of the bne.s opcode byte ($66), or 0.
 */
static inline unsigned long bw_find_wait(const unsigned char *rom, unsigned long size)
{
	static const unsigned char pat[] = {0x30, 0x7c, 0x00, 0x02, 0xa0, 0x7f, 0x02, 0x00, 0x00, 0x80, 0x66};
	static const unsigned char tail[] = {0x91, 0xc8, 0xa0, 0x7f};
	unsigned long i, k;
	if (size < sizeof(pat) + 1 + sizeof(tail))
		return 0;
	for (i = 0; i + sizeof(pat) + 1 + sizeof(tail) <= size; i += 2) {	/* code is word aligned */
		for (k = 0; k < sizeof(pat) && rom[i + k] == pat[k]; k++)
			;
		if (k < sizeof(pat) || rom[i + sizeof(pat)] == 0)	/* bne.s needs an 8-bit displacement */
			continue;
		for (k = 0; k < sizeof(tail) && rom[i + sizeof(pat) + 1 + k] == tail[k]; k++)
			;
		if (k == sizeof(tail))
			return i + sizeof(pat) - 1;
	}
	return 0;
}

/* Turns the bne.s found by bw_find_wait() into bra.s (same displacement). Returns 1 if patched. */
static inline int bw_patch_wait(unsigned char *rom, unsigned long size)
{
	unsigned long at = bw_find_wait(rom, size);
	if (!at)
		return 0;
	rom[at] = 0x60;
	return 1;
}

#endif

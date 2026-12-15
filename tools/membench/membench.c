/*
 *  membench - read, compare and write speed of each Fast RAM region and of RTG
 *  card memory, to see what the chunky presenter's change detection costs where
 *  (Amitosh 0.2.4). Read-only on the Workbench screen; writes only to a bitmap
 *  of its own.
 *
 *  Build:  m68k-amigaos-gcc -O2 -m68020 -noixemul -Ivendor/include -o membench tools/membench/membench.c
 *  Run:    membench          (from a Shell; takes a few seconds)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#include <exec/types.h>
#include <exec/memory.h>
#include <exec/execbase.h>
#include <devices/timer.h>
#include <graphics/gfx.h>
#include <intuition/intuitionbase.h>
#include <intuition/screens.h>
#include <cybergraphx/cybergraphics.h>
#include <proto/exec.h>
#include <proto/dos.h>
#include <proto/timer.h>
#include <proto/graphics.h>
#include <proto/intuition.h>
#include <proto/cybergraphics.h>
#include <stdio.h>
#include <string.h>

#define SIZE (1024 * 1024)
#define ROUNDS 4

extern struct ExecBase *SysBase;
struct Library *CyberGfxBase;
struct Device *TimerBase;
static ULONG efreq;

static ULONG now(void)
{
	struct EClockVal v;
	efreq = ReadEClock(&v);
	return v.ev_lo;
}

static ULONG mbs(ULONG bytes, ULONG clocks)	/* MB/s * 10 */
{
	if (!clocks)
		return 0;
	return (ULONG)((unsigned long long)bytes * efreq * 10 / clocks / 1048576);
}

static volatile ULONG sink;

static ULONG t_read(const ULONG *p, ULONG n)
{
	ULONG t = now(), s = 0, r, i;
	for (r = 0; r < ROUNDS; r++)
		for (i = 0; i < n / 4; i += 4)
			s += p[i] + p[i + 1] + p[i + 2] + p[i + 3];
	sink = s;
	return mbs(n * ROUNDS, now() - t);
}

static ULONG t_cmp(const ULONG *a, const ULONG *b, ULONG n)	/* like the presenter: two streams */
{
	ULONG t = now(), r, i, d = 0;
	for (r = 0; r < ROUNDS; r++)
		for (i = 0; i < n / 4; i++)
			if (a[i] != b[i])
				d++;
	sink = d;
	return mbs(2 * n * ROUNDS, now() - t);
}

static ULONG t_write(ULONG *p, ULONG n)
{
	ULONG t = now(), r, i;
	for (r = 0; r < ROUNDS; r++)
		for (i = 0; i < n / 4; i += 4) {
			p[i] = r; p[i + 1] = r; p[i + 2] = r; p[i + 3] = r;
		}
	return mbs(n * ROUNDS, now() - t);
}

static void line(const char *what, ULONG addr, const ULONG *p, ULONG *w, ULONG n, const ULONG *other)
{
	ULONG rd = t_read(p, n);
	ULONG wr = w ? t_write(w, n) : 0;
	ULONG cm = other ? t_cmp(p, other, n) : 0;
	printf("%-34s %08x  read %4u.%u  write %4u.%u  compare with Fast %4u.%u MB/s\n", what, addr,
		rd / 10, rd % 10, wr / 10, wr % 10, cm / 10, cm % 10);
}

int main(void)
{
	struct timerequest tr;
	ULONG *ref;
	struct MemHeader *mh;
	int k = 0;

	if (OpenDevice((STRPTR)TIMERNAME, UNIT_MICROHZ, (struct IORequest *)&tr, 0))
		return 20;
	TimerBase = tr.tr_node.io_Device;
	CyberGfxBase = OpenLibrary((STRPTR)"cybergraphics.library", 40);

	ref = (ULONG *)AllocVec(SIZE, MEMF_FAST | MEMF_CLEAR);
	if (!ref) {
		printf("no 1 MB of Fast RAM\n");
		return 20;
	}
	now();
	printf("membench: %d rounds of %d KB, E clock %u Hz\n", ROUNDS, SIZE / 1024, efreq);
	line("AllocVec MEMF_FAST", (ULONG)ref, ref, ref, SIZE, NULL);

	/* each Fast RAM region with a free MB of its own */
	for (mh = (struct MemHeader *)SysBase->MemList.lh_Head; mh->mh_Node.ln_Succ && k < 8;
			mh = (struct MemHeader *)mh->mh_Node.ln_Succ, k++) {
		struct MemChunk *mc;
		ULONG *p = NULL;
		char name[64];
		if (!(mh->mh_Attributes & (MEMF_FAST | MEMF_CHIP)))
			continue;
		Forbid();
		for (mc = mh->mh_First; mc && !p; mc = mc->mc_Next)
			if (mc->mc_Bytes >= SIZE)
				p = (ULONG *)AllocAbs(SIZE, (APTR)mc);
		Permit();
		snprintf(name, sizeof(name), "%s (pri %d, %s)", mh->mh_Node.ln_Name ? mh->mh_Node.ln_Name : "?",
			mh->mh_Node.ln_Pri, mh->mh_Attributes & MEMF_CHIP ? "Chip" : "Fast");
		if (!p) {
			printf("%-34s %08x  no free MB\n", name, (ULONG)mh->mh_Lower);
			continue;
		}
		line(name, (ULONG)p, p, p, SIZE, ref);
		FreeMem(p, SIZE);
	}

	/* card memory: the Workbench screen (read only) and a bitmap of our own */
	if (CyberGfxBase) {
		struct Screen *wb = LockPubScreen(NULL);
		if (wb) {
			ULONG base = 0, bpr = 0, h = 0;
			APTR lock = LockBitMapTags(wb->RastPort.BitMap, LBMI_BASEADDRESS, (ULONG)&base,
				LBMI_BYTESPERROW, (ULONG)&bpr, LBMI_HEIGHT, (ULONG)&h, TAG_END);
			if (lock) {
				ULONG n = bpr * h < SIZE ? bpr * h : SIZE;
				ULONG rd = t_read((ULONG *)base, n & ~15UL);
				UnLockBitMap(lock);
				printf("%-34s %08x  read %4u.%u MB/s (%u KB)\n", "Workbench screen (card)", base,
					rd / 10, rd % 10, n / 1024);
			}
			{
				struct BitMap *bm = AllocBitMap(1024, 512, GetBitMapAttr(wb->RastPort.BitMap, BMA_DEPTH),
					BMF_MINPLANES | BMF_DISPLAYABLE, wb->RastPort.BitMap);
				if (bm) {
					lock = LockBitMapTags(bm, LBMI_BASEADDRESS, (ULONG)&base, LBMI_BYTESPERROW, (ULONG)&bpr,
						LBMI_HEIGHT, (ULONG)&h, TAG_END);
					if (lock) {
						ULONG n = bpr * h < SIZE ? bpr * h : SIZE;
						line("own bitmap (card)", base, (ULONG *)base, (ULONG *)base, n & ~15UL, ref);
						UnLockBitMap(lock);
					}
					FreeBitMap(bm);
				}
			}
			UnlockPubScreen(NULL, wb);
		}
		CloseLibrary(CyberGfxBase);
	}
	FreeVec(ref);
	CloseDevice((struct IORequest *)&tr);
	return 0;
}

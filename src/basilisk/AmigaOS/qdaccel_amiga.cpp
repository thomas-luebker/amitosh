/*
 *  qdaccel_amiga.cpp - QuickDraw acceleration (pref qdaccel)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  The technique is ShapeShifter's (MacEmulQDAccel.asm, Christian Bauer, ISC;
 *  see NOTICE.md): Color QuickDraw sends a copy or pattern fill with a
 *  rectangular clip through its BitBlt routine, whose address is in the low
 *  memory vector $1A00. Once the System is up (the first accRun of a disk
 *  driver, as ShapeShifter does) the vector points at our code
 *  (asm_support.asm):
 *
 *  - Direct: the Mac draws straight into the card's memory (own RTG screen in
 *    the Mac's pixel format, driver_screen_cgfx). Solid fills (EraseRect,
 *    PaintRect, FillRect with a one-colour pattern), inverts (InvertRect) and
 *    screen-to-screen srcCopy (ScrollRect, window moves, CopyBits) go to the
 *    card's blitter: RectFill / FillPixelArray / InvertPixelArray / BltBitMap.
 *    The CPU then never reads card memory over Zorro for them. The host waits
 *    for the blitter (WaitBlit, and a LockBitMap/UnLockBitMap pair, which waits
 *    for the card on CyberGraphX and Picasso96) before the Mac runs on, so the
 *    Mac never touches the frame buffer while the card still writes it. Mac
 *    interrupts (its cursor) are held off for the duration (EmulOp).
 *  - Buffered: the Mac draws into Fast RAM and the presenter copies changes.
 *    The Mac's own routine draws (the CPU is fast on Fast RAM); the 16-row
 *    bands of the destination are marked, and the presenter looks at those at
 *    its next tick (present_sched.h ps_hint) instead of when they are due.
 *
 *  Everything else goes on to the Mac's routine: other transfer modes, patterns
 *  of more than one colour, copies from or to off-screen memory, copies with
 *  colours other than black on white (colorize), small fills, anything that
 *  would reach outside the screen. Non-rectangular clip regions never get here.
 *
 *  The decision is include/qdaccel.h (host test tests/qdaccel_test.c).
 */

#include <exec/types.h>
#include <graphics/rastport.h>
#include <graphics/gfx.h>
#include <cybergraphics/cybergraphics.h>
#include <devices/timer.h>
#define __USE_SYSBASE
#include <proto/exec.h>
#include <proto/graphics.h>
#include <proto/cybergraphics.h>
#include <proto/timer.h>
#include <inline/exec.h>
#include <inline/cybergraphics.h>
#include <inline/timer.h>

#include <stdio.h>
#include <stdarg.h>
#include <string.h>

#include "sysdeps.h"
#include "cpu_emulation.h"
#include "main.h"
#include "prefs.h"
#include "emul_op.h"
#include "present_sched.h"
#include "qdaccel.h"
#include "qdaccel_amiga.h"

extern "C" void mlog(const char *, ...);
extern "C" void hlog(const char *, ...);

// Shared with asm_support.asm (_QDBltDirect, _QDBltDirty)
extern "C" {
	uint32 QDBltOld = 0;			// the Mac's BitBlt before ours
	volatile uint32 QDScreenBase = 0;	// the Mac's frame buffer; 0 = every call to the old routine
	volatile uint32 QDHeight = 0;		// buffered: rows of the frame
	volatile uint32 QDSkips = 0;		// direct: calls the quick tests sent on at once (not the screen, mode)
	volatile uint32 QDSmall = 0;		// ... the same, rectangle too small
	uint32 QDMinPix = 0, QDMinHalf = 0;	// direct: smallest fill, copy/invert in pixels (before the clip)
	uint32 QDAll = 0;			// pref qdaccellog: no quick tests, every call is seen (and logged)
	volatile uint8 QDDirtyBands[PS_MAX_BANDS];	// buffered: band drawn into since the presenter looked
	void QDBltDirect(void);
	void QDBltDirty(void);
	extern uint16 QDBltOp[];		// the EmulOp word in _QDBltDirect
}

enum { QK_NONE, QK_DIRECT, QK_BUFFERED };
static int qd_kind = QK_NONE;
static struct qd_screen scr;
static struct BitMap *qd_bm = NULL;
static struct RastPort qd_rp;		// our own, on the screen's bitmap: no layers, Intuition's RastPort untouched
static int log_left = -1;		// pref qdaccellog: calls still to log
static bool told_off = false;
// Lines from Mac context, printed by the presenter (mlog's queue holds 8 lines)
#define QD_LOG_LINES 128
#define QD_LOG_LEN 320
static char log_lines[QD_LOG_LINES][QD_LOG_LEN];
static volatile uint32 log_in, log_out;
static void qlog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void qlog(const char *fmt, ...)
{
	if (log_in - log_out >= QD_LOG_LINES)
		return;
	va_list ap;
	va_start(ap, fmt);
	vsnprintf(log_lines[log_in % QD_LOG_LINES], QD_LOG_LEN, fmt, ap);
	va_end(ap);
	log_in++;
}

// Counters (Mac context writes, presenter reads; a lost count does not matter)
static struct {
	uint32 calls;				// EmulOps
	uint32 done[QD_COPY + 1];		// by kind (QD_EMPTY, QD_FILL, QD_INVERT, QD_COPY)
	uint32 kpix_frac[QD_COPY + 1];		// pixels, below 1000
	uint32 kpix[QD_COPY + 1];		// thousands of pixels
	uint32 fallback[QDR_COUNT];
	uint32 eclocks;				// in the host, accelerated calls
	uint32 eclock_max;
} st;
static uint32 rep_calls, rep_skips, rep_ds, rep_hints;
static uint32 eclock_freq = 0;

void QDAccelSetDirect(struct BitMap *bm, uint32 base, uint32 bpr, uint32 w, uint32 h, int depth)
{
	QDScreenBase = 0;
	qd_bm = bm;
	InitRastPort(&qd_rp);
	qd_rp.BitMap = bm;
	scr.base = base;
	scr.rb = bpr;
	scr.w = (int)w;
	scr.h = (int)h;
	scr.depth = depth;
	int32 min = PrefsFindInt32("qdaccelmin");
	scr.min_bytes = min > 0 ? (unsigned)min : 0;
	QDMinPix = scr.min_bytes / (depth >= 8 ? depth / 8 : 1);
	QDMinHalf = QDMinPix / 2;
	qd_kind = (depth == 8 || depth == 16 || depth == 32) && bm && base ? QK_DIRECT : QK_NONE;
}

void QDAccelSetBuffered(uint32 base, uint32 height)
{
	QDScreenBase = 0;
	qd_bm = NULL;
	scr.base = base;
	scr.depth = 0;
	QDHeight = height > PS_MAX_BANDS * 16 ? PS_MAX_BANDS * 16 : height;
	for (int i = 0; i < PS_MAX_BANDS; i++)
		QDDirtyBands[i] = 0;
	qd_kind = base ? QK_BUFFERED : QK_NONE;
	if (QDBltOld && qd_kind == QK_BUFFERED && ReadMacInt32(0x1a00) == (uint32)QDBltDirty)
		QDScreenBase = base;		// a new buffer while the hook is in (depth change)
}

void QDAccelClear(void)
{
	QDScreenBase = 0;
	qd_kind = QK_NONE;
	qd_bm = NULL;
}

/*
 *  Mac context (the accRun EmulOp of a disk driver): the System is loaded and
 *  QuickDraw's vectors are final. Again after a Mac restart (the ROM rebuilt
 *  the vectors); nothing to do if ours is still in.
 */
void QDAccelInstall(void)
{
	if (!PrefsFindBool("qdaccel")) {
		if (!told_off)
			qlog("INIT qdaccel: off (pref qdaccel false)");
		told_off = true;
		return;
	}
	if (qd_kind == QK_NONE) {
		if (!told_off)
			qlog("INIT qdaccel: off (this display: the 1-bit window)");
		told_off = true;
		return;
	}
	const uint32 stub = qd_kind == QK_DIRECT ? (uint32)QDBltDirect : (uint32)QDBltDirty;
	const uint32 cur = ReadMacInt32(0x1a00);
	if (cur == stub)
		return;
	if (cur == 0 || (cur & 1)) {
		qlog("INIT qdaccel: off, the BitBlt vector ($1A00) holds %08lx", cur);
		return;
	}
	if (log_left < 0)
		log_left = PrefsFindInt32("qdaccellog");
	QDAll = log_left > 0;
	QDBltOld = cur;
	if (qd_kind == QK_DIRECT) {
		QDBltOp[0] = EmulOpWord(M68K_EMUL_OP_QDACCEL);
		CacheClearU();
	}
	QDScreenBase = scr.base;
	WriteMacInt32(0x1a00, stub);
	const bool rom = cur >= ROMBaseMac && cur < ROMBaseMac + ROMSize;
	if (qd_kind == QK_DIRECT)
		qlog("INIT qdaccel: on, own screen %ldx%ld at %ld bits, the Mac draws into card memory at %08lx: solid fills, "
			"inverts and screen-to-screen copies on the card (fills from %lu bytes); BitBlt was %08lx (%s+%lx)",
			(long)scr.w, (long)scr.h, (long)scr.depth, (ULONG)scr.base, (ULONG)scr.min_bytes, cur,
			rom ? "rom" : "ram", rom ? cur - ROMBaseMac : cur - RAMBaseMac);
	else
		qlog("INIT qdaccel: on, frame buffer in Fast RAM at %08lx: QuickDraw drawing marks its bands for the "
			"presenter (nothing on the card); BitBlt was %08lx (%s+%lx)", (ULONG)scr.base, cur,
			rom ? "rom" : "ram", rom ? cur - ROMBaseMac : cur - RAMBaseMac);
}

static inline ULONG eclock(void)
{
	if (!TimerBase)
		return 0;
	struct EClockVal v;
	eclock_freq = ReadEClock(&v);
	return v.ev_lo;
}

static void read_rect(uint32 a, struct qd_rect *r)
{
	r->top = (int16)ReadMacInt16(a);
	r->left = (int16)ReadMacInt16(a + 2);
	r->bottom = (int16)ReadMacInt16(a + 4);
	r->right = (int16)ReadMacInt16(a + 6);
}

static bool mac_ram(uint32 p, uint32 len)
{
	return p >= RAMBaseMac && p + len <= RAMBaseMac + RAMSize && !(p & 1);
}

static void log_call(const struct qd_in &in, const struct qd_op &o, const M68kRegisters *r)
{
	qlog("QDACCEL mode %ld patflag %ld dst %ld,%ld,%ld,%ld clip %ld,%ld,%ld,%ld bounds %ld,%ld src %ld,%ld,%ld,%ld "
		"sbounds %ld,%ld base %08lx/%08lx rb %lu/%lu fg %lx bk %lx%s -> kind %ld reason %s at %ld,%ld %ldx%ld from %ld,%ld "
		"colour %lx; frame -578 %ld -580 %ld",
		(long)in.mode, (long)in.patflag, (long)in.dst.top, (long)in.dst.left, (long)in.dst.bottom, (long)in.dst.right,
		(long)in.clip.top, (long)in.clip.left, (long)in.clip.bottom, (long)in.clip.right,
		(long)in.dstb.top, (long)in.dstb.left, (long)in.src.top, (long)in.src.left, (long)in.src.bottom,
		(long)in.src.right, (long)in.srcb.top, (long)in.srcb.left, (ULONG)in.dstbase, (ULONG)in.srcbase,
		(ULONG)in.dst_rb, (ULONG)in.src_rb, (ULONG)in.fg, (ULONG)in.bk, in.old_port ? " (GrafPort)" : "", (long)o.kind, qd_reason_names[o.reason],
		(long)o.x, (long)o.y, (long)o.w, (long)o.h, (long)o.sx, (long)o.sy, (ULONG)o.color,
		(long)(int16)ReadMacInt16(r->a[6] - 578), (long)(int16)ReadMacInt16(r->a[6] - 580));
	if (in.pat && in.mode != QD_SRCCOPY) {
		const uint8 *p = in.pat;
		const int n = (int)qd_pat_bytes(scr.depth);		// the 8x8 pattern at this depth
		for (int i = 0; i < n; i += 32)
			qlog("QDACCEL pattern +%3ld: %08lx %08lx %08lx %08lx %08lx %08lx %08lx %08lx", (long)i,
				qd_be32(p + i), qd_be32(p + i + 4), qd_be32(p + i + 8), qd_be32(p + i + 12),
				qd_be32(p + i + 16), qd_be32(p + i + 20), qd_be32(p + i + 24), qd_be32(p + i + 28));
	}
}

/*
 *  EMUL_OP_QDACCEL, from _QDBltDirect. d0 = 1: done (the Mac's routine is
 *  skipped), 0: the Mac's routine runs. No other register changes.
 */
void QDAccelOp(M68kRegisters *r)
{
	r->d[0] = 0;
	st.calls++;
	if (qd_kind != QK_DIRECT || !qd_bm)
		return;

	struct qd_in in;
	const uint32 a6 = r->a[6];
	in.mode = (int16)ReadMacInt16(a6 + QD_F_MODE);
	in.patflag = (int16)ReadMacInt16(a6 + QD_F_PATFLAG);
	const uint32 pat = ReadMacInt32(a6 + QD_F_PATPTR);
	in.pat = in.mode != QD_SRCCOPY && pat && !(pat & 1) ? (const unsigned char *)Mac2HostAddr(pat) : NULL;
	read_rect(a6 + QD_F_CLIP, &in.clip);
	read_rect(r->a[3], &in.dst);
	read_rect(r->a[2], &in.src);
	in.dstbase = ReadMacInt32(r->a[5]);
	in.srcbase = ReadMacInt32(r->a[4]);
	in.dst_rb = ReadMacInt16(r->a[5] + 4) & 0x3fff;
	in.src_rb = ReadMacInt16(r->a[4] + 4) & 0x3fff;
	read_rect(r->a[5] + 6, &in.dstb);
	read_rect(r->a[4] + 6, &in.srcb);
	// thePort's pixel values for the foreground and background colours: a copy
	// with others than black and white is colorized
	in.port_ok = in.old_port = 0;
	in.fg = in.bk = 0;
	if (in.mode == QD_SRCCOPY) {
		const uint32 a5 = ReadMacInt32(0x904);		// CurrentA5: (a5) = &thePort
		const uint32 pp = mac_ram(a5, 4) ? ReadMacInt32(a5) : 0;
		const uint32 port = mac_ram(pp, 4) ? ReadMacInt32(pp) : 0;
		if (mac_ram(port, 88)) {
			in.fg = ReadMacInt32(port + 80);
			in.bk = ReadMacInt32(port + 84);
			in.old_port = (ReadMacInt16(port + 6) & 0xc000) != 0xc000;	// portVersion of a CGrafPort
			in.port_ok = 1;
		}
	}

	const struct qd_op o = qd_plan(&in, &scr);
	// into the screen only, and a call like one of the last 8 logged (a clock, a benchmark) once
	static uint32 last_sig[8][4];
	static int sig_n = 0;
	const uint32 sig[4] = { (uint32)in.mode, (uint32)in.srcbase, ((uint32)(uint16)in.dst.top << 16) | (uint16)in.dst.left,
		((uint32)(uint16)in.src.top << 16) | (uint16)in.src.left };
	bool seen = false;
	for (int i = 0; i < 8; i++)
		if (!memcmp(sig, last_sig[i], sizeof(sig)))
			seen = true;
	if (log_left > 0 && in.dstbase == scr.base && !seen) {
		memcpy(last_sig[sig_n++ & 7], sig, sizeof(sig));
		log_left--;
		log_call(in, o, r);
		if (!log_left)
			QDAll = 0;
	}
	if (o.kind == QD_FALLBACK) {
		st.fallback[o.reason]++;
		return;
	}
	r->d[0] = 1;
	st.done[o.kind]++;
	if (o.kind == QD_EMPTY)
		return;

	const ULONG t0 = eclock();
	switch (o.kind) {
		case QD_FILL:
			if (scr.depth == 8) {
				SetAPen(&qd_rp, o.color);
				SetDrMd(&qd_rp, JAM1);
				RectFill(&qd_rp, o.x, o.y, o.x + o.w - 1, o.y + o.h - 1);
			} else
				FillPixelArray(&qd_rp, o.x, o.y, o.w, o.h, o.color);
			break;
		case QD_INVERT:
			if (scr.depth == 8) {
				SetDrMd(&qd_rp, COMPLEMENT);
				RectFill(&qd_rp, o.x, o.y, o.x + o.w - 1, o.y + o.h - 1);
				SetDrMd(&qd_rp, JAM1);
			} else
				InvertPixelArray(&qd_rp, o.x, o.y, o.w, o.h);
			break;
		case QD_COPY:
			BltBitMap(qd_bm, o.sx, o.sy, qd_bm, o.x, o.y, o.w, o.h, 0xc0, 0xff, NULL);
			break;
	}
	// The Mac goes on drawing into this memory with the CPU: the card must be done
	WaitBlit();
	ULONG dummy = 0;
	APTR lock = LockBitMapTags(qd_bm, LBMI_BASEADDRESS, (ULONG)&dummy, TAG_END);
	if (lock)
		UnLockBitMap(lock);
	const ULONG dt = eclock() - t0;
	st.eclocks += dt;
	if (dt > st.eclock_max)
		st.eclock_max = dt;
	const uint32 px = (uint32)o.w * (uint32)o.h;
	st.kpix[o.kind] += px / 1000;
	st.kpix_frac[o.kind] += px % 1000;
	if (st.kpix_frac[o.kind] >= 1000) {
		st.kpix[o.kind]++;
		st.kpix_frac[o.kind] -= 1000;
	}
}

unsigned QDAccelTakeBands(unsigned nb, void (*mark)(unsigned band, void *ctx), void *ctx)
{
	unsigned n = 0;
	if (qd_kind != QK_BUFFERED || !QDScreenBase)
		return 0;
	if (nb > PS_MAX_BANDS)
		nb = PS_MAX_BANDS;
	for (unsigned i = 0; i < nb; i++)
		if (QDDirtyBands[i]) {
			QDDirtyBands[i] = 0;
			mark(i, ctx);
			n++;
		}
	rep_hints += n;
	return n;
}

void QDAccelReport(uint32 now_ds)
{
	while (log_out != log_in) {
		hlog("%s", log_lines[log_out % QD_LOG_LINES]);
		log_out++;
	}
	if (!QDBltOld || now_ds - rep_ds < 500)
		return;
	if (st.calls == rep_calls && QDSkips + QDSmall == rep_skips && !rep_hints)
		return;
	rep_ds = now_ds;
	rep_calls = st.calls;
	rep_skips = QDSkips + QDSmall;
	if (qd_kind == QK_BUFFERED) {
		hlog("PROF qdaccel: buffered, %lu bands marked by QuickDraw since the last line", (ULONG)rep_hints);
		rep_hints = 0;
		return;
	}
	ULONG fb = 0;
	for (int i = 0; i < QDR_COUNT; i++)
		fb += st.fallback[i];
	const ULONG accel = st.done[QD_FILL] + st.done[QD_INVERT] + st.done[QD_COPY];
	const ULONG us_avg = accel && eclock_freq ? (ULONG)((unsigned long long)st.eclocks * 1000000 / eclock_freq / accel) : 0;
	const ULONG us_max = eclock_freq ? (ULONG)((unsigned long long)st.eclock_max * 1000000 / eclock_freq) : 0;
	hlog("PROF qdaccel: on the card: fill %lu (%lu kpix), invert %lu (%lu kpix), copy %lu (%lu kpix), clipped away %lu; "
		"%lu us avg, max %lu us; to the Mac: %lu not for the card, %lu too small, %lu declined by the host",
		(ULONG)st.done[QD_FILL], (ULONG)st.kpix[QD_FILL], (ULONG)st.done[QD_INVERT], (ULONG)st.kpix[QD_INVERT],
		(ULONG)st.done[QD_COPY], (ULONG)st.kpix[QD_COPY], (ULONG)st.done[QD_EMPTY], us_avg, us_max,
		(ULONG)QDSkips, (ULONG)QDSmall, fb);
	hlog("PROF qdaccel fallbacks: mode %lu, dst %lu, src %lu, patflag %lu, pattern %lu, colors %lu, small %lu, outside %lu",
		(ULONG)st.fallback[QDR_MODE], (ULONG)st.fallback[QDR_NOTSCREEN], (ULONG)st.fallback[QDR_SRC],
		(ULONG)st.fallback[QDR_PATFLAG], (ULONG)st.fallback[QDR_PATTERN], (ULONG)st.fallback[QDR_COLORS],
		(ULONG)st.fallback[QDR_SMALL], (ULONG)st.fallback[QDR_OUTSIDE]);
}

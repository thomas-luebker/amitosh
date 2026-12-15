/*
 *  qdaccel_amiga.h - QuickDraw acceleration (pref qdaccel)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#ifndef QDACCEL_AMIGA_H
#define QDACCEL_AMIGA_H

struct BitMap;
struct M68kRegisters;

// The display drivers (video_amiga.cpp) say what the Mac draws into.
// Direct: the Mac's frame buffer is this card bitmap (own screen, Mac pixel format)
void QDAccelSetDirect(struct BitMap *bm, uint32 base, uint32 bpr, uint32 w, uint32 h, int depth);
// Buffered: a frame buffer in Fast RAM that the presenter copies; "height" rows
void QDAccelSetBuffered(uint32 base, uint32 height);
void QDAccelClear(void);					// the display is going away

void QDAccelInstall(void);					// Mac context, accRun of a disk driver
void QDAccelOp(struct M68kRegisters *r);			// EMUL_OP_QDACCEL
// Presenter process: hand over the bands the Mac drew into (buffered); returns
// how many were set, each passed to "mark"
unsigned QDAccelTakeBands(unsigned nb, void (*mark)(unsigned band, void *ctx), void *ctx);
void QDAccelReport(uint32 now_ds);				// presenter process: PROF qdaccel, at most every 10 s

#endif

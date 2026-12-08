/*
 *  super.h - the Mac in 68k supervisor mode (pref supervisor), docs/SUPERVISOR.md
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */

#ifndef SUPER_H
#define SUPER_H

#include "sysdeps.h"

// Set before InitAll(): patch privileged instructions out of ROM and System
extern bool SuperPatching;
// 0 = off, 1 = patches only, 2 = + hooks installed but passing through, 3 = supervisor mode
extern int SuperStage;

// ROM_VERSION_32 ROMs, before the other ROM patches
extern void SuperPatchROM(uint8 *rom, uint32 size);
// Every resource the Mac loads (vCheckLoad)
extern void SuperPatchResource(uint32 type, int16 id, uint8 *p, uint32 size);

#endif

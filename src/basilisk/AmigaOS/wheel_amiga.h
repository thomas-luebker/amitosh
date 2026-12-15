/*
 *  wheel_amiga.h - the mouse wheel scrolls Mac windows (pref "wheel")
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  Mac OS 7.5 to 8.1 has no mouse wheel. Each wheel step becomes clicks on a scroll
 *  arrow of the active Mac window (wheel_logic.h picks it), with the Mac's mouse moved
 *  there and back while its cursor stays put (ADBMouseWarp). Wheel steps come as the
 *  NewMouse raw keys $7A-$7D (Poseidon, FreeWheel, the MouseWheel commodity, ...) or as
 *  IDCMP_EXTENDEDMOUSE with IntuiWheelData (Intuition V47, AmigaOS 3.2).
 *  Everything here runs in the presenter process (video_amiga.cpp).
 */
#ifndef WHEEL_AMIGA_H
#define WHEEL_AMIGA_H

extern void wheel_init(void);				// reads the prefs (VideoInit)
extern unsigned long wheel_idcmp(void);		// IDCMP_EXTENDEDMOUSE when Intuition has it, else 0
extern bool wheel_rawkey(unsigned code);	// a raw key: true = it was a wheel key (handled or ignored)
extern void wheel_extended(int dx, int dy);	// IDCMP_EXTENDEDMOUSE (IntuiWheelData)
extern bool wheel_mouse(int x, int y);		// the user moved the mouse: true = held back until the clicks are done
extern void wheel_button(void);				// the user pressed or released a button: stop at once
extern void wheel_tick(void);				// every frame
extern bool wheel_busy(void);				// clicks under way (the presenter needs frame ticks)
extern void wheel_stop(void);				// the presenter ends, or the display changes

#endif

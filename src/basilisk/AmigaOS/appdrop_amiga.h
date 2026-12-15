/*
 *  appdrop_amiga.h - drag and drop from Workbench onto the Amitosh window (pref "appdrop")
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  The Mac window (window mode, on the Workbench screen) is an AppWindow. Icons dropped on it:
 *    - a Mac disk or CD image (mountcmd.h, drop_classify) is mounted read-only, as the Mount tab of
 *      Amitosh Control does;
 *    - any other file is copied into the drop folder (pref "dropdir"; default "Dropped" in the
 *      shared drawer, i.e. the folder "Dropped" on the Mac volume "Amiga");
 *    - a drawer is copied with everything in it if it is small enough (DROP_MAX_*), else refused.
 *  Four parties, none of them waits for another:
 *    presenter process  owns the AppWindow, turns AppMessages into paths, shows the status in the
 *                       window title (video_amiga.cpp calls the appdrop_* functions below);
 *    "Amitosh drop"     a process of its own that examines and copies;
 *    emulation task     60 Hz interrupt: asks the Mac for task time (Notification Manager), then at
 *                       task time mounts the images and writes the Mac log lines (agent_amiga.cpp);
 *    main task          starts and ends the drop process.
 */
#ifndef APPDROP_AMIGA_H
#define APPDROP_AMIGA_H

struct Window;

// Main task: after agent_init(), before the stack swap / at the quit after ExitAll()
extern void AppDropInit(void);
extern void AppDropExit(void);

// A double-clicked image (main task, main_amiga.cpp). Kind: -1 not found, 0 not a Mac disk image,
// else MNT_FLOPPY, MNT_CD or MNT_HD (mountcmd.h).
extern int AppDropImageKind(const char *path);
// The running Amitosh publishes these in its instance port; a second start hands an image over
// to its drop process, which mounts it read-only (like a drop on the window) and replies.
struct MsgPort;
extern struct MsgPort *volatile *AppDropPortVar(void);
extern unsigned long AppDropJobSize(void);
enum { APPDROP_HO_MOUNTING, APPDROP_HO_NOT_IMAGE, APPDROP_HO_FAILED, APPDROP_HO_NO_DROP, APPDROP_HO_NO_ANSWER };
extern int AppDropHandOver(struct MsgPort *volatile *port_var, const char *path);

// Presenter process (video_amiga.cpp)
extern unsigned long appdrop_open(void);		// signal mask of the AppMessage port, 0 = off
extern void appdrop_sync(struct Window *w);		// the AppWindow follows the current Mac window
extern void appdrop_forget(struct Window *w);	// before w is closed
extern void appdrop_messages(void);				// the port's signal arrived
extern void appdrop_title(struct Window *w);	// every frame: status text in the title bar
extern void appdrop_close(void);

// Emulation task
extern volatile int appdrop_pending;			// something waits for Mac task time
extern void appdrop_irq(void);					// from the 60 Hz interrupt (Mac interrupt level)
extern void appdrop_tasktime(void);				// agent function AGENT_FN_TASKTIME, at Mac task time
extern int appdrop_take_shutdown(void);			// after appdrop_tasktime: 1 = the Mac is to shut down now

// Any process: ask the Mac for Special > Shut Down (quit requester)
extern void appdrop_request_shutdown(void);
extern int appdrop_cancel_shutdown(void);		// 1 = it had not been taken yet

// agent_amiga.cpp, emulation task at Mac task time only
extern void agent_log(const char *text);		// one line into the Mac log (RAM:Amitosh-Mac.log)
extern int agent_mount(const char *path, int flags, char *err, int errsize);	// > 0 handle, else MNT_E_*

#endif

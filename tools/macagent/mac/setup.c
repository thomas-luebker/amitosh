/*
 *  setup.c - the actions of Amitosh Control that are written in C and linked into it
 *  as a blob (see control.s "setup_call"): the remote control switch and Install / Remove of Control and AmitoshAgent on the boot disk.
 *  Nothing here runs by itself; everything is a click of the user.
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#include "mac.h"

enum {				/* control.s: setup_ids. All return a message (Pascal string) */
	A_TOGGLE = 1,
	A_INSTALL_CONTROL = 2,
	A_REMOVE_CONTROL = 3,
	A_INSTALL_AGENT = 4,
	A_REMOVE_AGENT = 5
};

static unsigned char msg[96];
static int pending;			/* the Install that asked "replace?" */

static const unsigned char *say(const char *a, const char *b)
{
	char t[90];
	t[0] = 0;
	m_cat(t, a, sizeof(t));
	m_cat(t, b, sizeof(t));
	msg[0] = (unsigned char)m_len(t);
	m_copy(msg + 1, t, msg[0]);
	return msg;
}

static const unsigned char *say_err(int err)
{
	char n[12];
	const char *e = m_errcode(err);
	while (*e && *e != ' ')		/* the text after the code word */
		e++;
	n[0] = 0;
	m_cat_num(n, err, sizeof(n));
	if (err == E_DISKFULL || err == E_WRITEPROT || err == E_VOLLOCKED || err == E_BUSY)
		return say("Failed: ", e + 1);
	return say("Failed: Mac OS error ", n);
}

typedef struct {
	const char *name;
	unsigned long creator, folder;
	const char *where;
} target;

static int is_ours(const mac_spec *s, const target *t)
{
	mac_info i;
	return mx_info(s, &i) == 0 && !i.is_dir && i.type == 'APPL' && i.creator == t->creator;
}

static int try_source(const char *path, const target *t, const mac_spec *dest, mac_spec *src)
{
	if (mx_spec(path, src) != 0 || !is_ours(src, t))
		return 0;
	return !(src->vref == dest->vref && src->dir == dest->dir);	/* not the installed copy */
}

/* The copy to install from: next to this program, else in the root (or the folder
   "AmitoshAgent") of a volume - the shared drawer is one */
static int find_source(const target *t, const mac_spec *dest, mac_spec *src)
{
	char path[100], vol[32];
	short vref;
	unsigned long a, b;
	int i, k;
	if (try_source(t->name, t, dest, src))
		return 1;
	path[0] = 0;
	m_cat(path, ":AmitoshAgent:", sizeof(path));
	m_cat(path, t->name, sizeof(path));
	if (try_source(path, t, dest, src))
		return 1;
	for (i = 1; i < 32 && mx_volume(i, vol, &vref, &a, &b) == 0; i++)
		for (k = 0; k < 2; k++) {
			path[0] = 0;
			m_cat(path, vol, sizeof(path));
			m_cat(path, k ? ":AmitoshAgent:" : ":", sizeof(path));
			m_cat(path, t->name, sizeof(path));
			if (try_source(path, t, dest, src))
				return 1;
		}
	return 0;
}

static int dest_spec(const target *t, mac_spec *d)
{
	int err = mx_find_folder(t->folder, &d->vref, &d->dir);
	d->name[0] = 0;
	m_cat(d->name, t->name, sizeof(d->name));
	return err;
}

static const unsigned char *install(const target *t, int action)
{
	mac_spec dest, src, tmp;
	mac_info i;
	int err, exists;
	if (dest_spec(t, &dest))
		return say("Failed: no System Folder: ", t->where);
	exists = mx_info(&dest, &i) == 0;
	if (!find_source(t, &dest, &src))
		return say(t->name, ": no copy to install from in the shared folder.");
	if (exists && pending != action) {
		pending = action;
		return say("Already installed. Click Install again to replace it.", "");
	}
	pending = 0;
	if (exists && !is_ours(&dest, t))
		return say("Not replaced: another file has this name in ", t->where);
	tmp = dest;
	tmp.name[0] = 0;
	m_cat(tmp.name, "Amitosh install temp", sizeof(tmp.name));
	mx_delete(&tmp);
	err = m_copy_file(&src, &tmp);		/* the old copy stays until the new one is complete */
	if (!err && exists)
		err = mx_delete(&dest);
	if (!err)
		err = mx_rename(&tmp, dest.name);
	if (err) {
		mx_delete(&tmp);
		return say_err(err);
	}
	mx_flush(dest.vref);
	return say("Installed in ", t->where);
}

static const unsigned char *remove_it(const target *t)
{
	mac_spec dest;
	mac_info i;
	mac_proc p;
	int err, n;
	pending = 0;
	if (dest_spec(t, &dest) || mx_info(&dest, &i) != 0)
		return say("Not installed in ", t->where);
	if (!is_ours(&dest, t))
		return say("Not removed: that file is not ours, in ", t->where);
	if (t->creator == 'AMRA') {		/* a running agent keeps its file open */
		p.psn[0] = p.psn[1] = 0;
		while (mx_proc_next(&p) == 0)
			if (p.sig == 'AMRA') {
				mx_quit(p.psn);
				for (n = 0; n < 10; n++)
					mx_wait(12);
				break;
			}
	}
	err = mx_delete(&dest);
	if (err == E_BUSY)
		return say("In use. Restart holding Shift, then Remove.", "");
	if (err)
		return say_err(err);
	mx_flush(dest.vref);
	return say("Removed from ", t->where);
}

long setup_action(long action, long host)
{
	static const target control = {"Amitosh Control", 'AMAG', 'amnu', "Apple Menu Items"};
	static const target agent = {"AmitoshAgent", 'AMRA', 'strt', "Startup Items"};
	long state;
	if (action >= A_INSTALL_CONTROL && mx_gestalt('sysv', 0) < 0x0700)
		return (long)say("Install and Remove need System 7.", "");
	switch (action) {
		case A_TOGGLE:
			state = host ? host_call(19, 2, 0, 0, 0, 0, 0) : -1;
			if (state != 0 && state != 1)
				return (long)say("Remote control is off on the Amiga side (pref remote).", "");
			state = host_call(19, !state, 0, 0, 0, 0, 0);
			return (long)say("Remote control switched ", state == 1 ? "on." : "off.");
		case A_INSTALL_CONTROL:
			return (long)install(&control, action);
		case A_REMOVE_CONTROL:
			return (long)remove_it(&control);
		case A_INSTALL_AGENT:
			return (long)install(&agent, action);
		case A_REMOVE_AGENT:
			return (long)remove_it(&agent);
	}
	return -1;
}

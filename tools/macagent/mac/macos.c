/*
 *  macos.c - mac.h on the real Toolbox (68k). Parameter blocks are filled by offset
 *  (Inside Macintosh: Files, Processes, Interapplication Communication). The traps
 *  themselves are in traps.s.
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#include "mac.h"

typedef unsigned char u8;

extern long t_read(void *pb), t_write(void *pb), t_close(void *pb), t_flushvol(void *pb);
extern long t_hcreate(void *pb), t_hdelete(void *pb), t_hrename(void *pb), t_hgetvinfo(void *pb);
extern long t_hgetfinfo(void *pb), t_hsetfinfo(void *pb), t_hopenrf(void *pb);
extern long t_hfsdispatch(long selector, void *pb);
extern long t_fsmakefsspec(long vref, long dir, const u8 *name, void *spec);
extern long t_process(long selector, void *a, void *b);
extern long t_frontprocess(void *psn);
extern long t_launch(void *pb);
extern long t_aecreatedesc(long type, const void *data, long size, void *desc);
extern long t_aecreateevent(long cls, long id, const void *target, long returnid, long transaction, void *event);
extern long t_aesend(const void *event, void *reply, long mode, long priority, long timeout);
extern long t_aedispose(void *desc);
extern long t_gestalt(long selector, long *value);
extern long t_findfolder(long vref, long type, long create, short *vrefp, long *dirp);
extern void t_waitnextevent(long mask, void *event, long sleep);
extern void t_postevent(long what, long message);
extern long t_tickcount(void);
extern void t_initgraf(void);

static u8 pb[128];		/* the largest: HVolumeParam, 122 bytes */
static short fsid;
static u8 pname[256];

#define W(o) (*(short *)(pb + (o)))
#define L(o) (*(long *)(pb + (o)))

static void c2p(u8 *p, const char *c, int max)
{
	int n = 0;
	while (c[n] && n < max) {
		p[n + 1] = (u8)c[n];
		n++;
	}
	p[0] = (u8)n;
}

static void p2c(char *c, const u8 *p, int max)
{
	int n = p[0] < max - 1 ? p[0] : max - 1;
	m_copy(c, p + 1, n);
	c[n] = 0;
}

static void pb_named(short vref, long dir, const char *name)
{
	m_zero(pb, sizeof(pb));
	c2p(pname, name, 255);
	*(u8 **)(pb + 18) = pname;
	W(22) = vref;
	L(48) = dir;
}

int mx_spec(const char *path, mac_spec *s)
{
	static u8 full[256], spec[70];
	int err;
	if (m_len(path) > 255)
		return E_PARAM;
	c2p(full, path, 255);
	m_zero(spec, sizeof(spec));
	err = (int)t_fsmakefsspec(0, 0, full, spec);
	if (err == 0 || err == E_NOTFOUND) {
		s->vref = *(short *)spec;
		s->dir = *(long *)(spec + 2);
		p2c(s->name, spec + 6, sizeof(s->name));
	}
	return err;
}

/* pb after PBGetCatInfo */
static void cat_result(mac_info *i)
{
	i->is_dir = (pb[30] & 0x10) != 0;
	m_copy(i->finfo, pb + 32, 16);
	i->type = (unsigned long)L(32);
	i->creator = (unsigned long)L(36);
	i->dirid = L(48);
	i->dlen = i->is_dir ? 0 : (unsigned long)L(54);
	i->rlen = i->is_dir ? 0 : (unsigned long)L(64);
}

int mx_info(const mac_spec *s, mac_info *i)
{
	int err;
	pb_named(s->vref, s->dir, s->name);
	err = (int)t_hfsdispatch(9, pb);	/* PBGetCatInfo */
	if (!err)
		cat_result(i);
	return err;
}

int mx_index(short vref, long dir, int index, char name[64], mac_info *i)
{
	int err;
	m_zero(pb, sizeof(pb));
	pname[0] = 0;
	*(u8 **)(pb + 18) = pname;
	W(22) = vref;
	W(28) = (short)index;
	L(48) = dir;
	err = (int)t_hfsdispatch(9, pb);
	if (!err) {
		p2c(name, pname, 64);
		cat_result(i);
	}
	return err;
}

int mx_volume(int index, char name[32], short *vref, unsigned long *freekb, unsigned long *totalkb)
{
	int err;
	unsigned long blk;
	m_zero(pb, sizeof(pb));
	pname[0] = 0;
	*(u8 **)(pb + 18) = pname;
	W(28) = (short)index;
	err = (int)t_hgetvinfo(pb);
	if (!err) {
		p2c(name, pname, 32);
		*vref = W(22);
		fsid = W(70);			/* ioVFSID */
		blk = (unsigned long)L(48) / 512;	/* allocation block in half KB */
		*totalkb = (unsigned long)(unsigned short)W(46) * blk / 2;
		*freekb = (unsigned long)(unsigned short)W(62) * blk / 2;
	}
	return err;
}

int mx_fsid(void)
{
	return fsid;
}

int mx_create(const mac_spec *s)
{
	pb_named(s->vref, s->dir, s->name);
	return (int)t_hcreate(pb);
}

int mx_mkdir(const mac_spec *s)
{
	pb_named(s->vref, s->dir, s->name);
	return (int)t_hfsdispatch(6, pb);	/* PBDirCreate */
}

int mx_delete(const mac_spec *s)
{
	pb_named(s->vref, s->dir, s->name);
	return (int)t_hdelete(pb);
}

int mx_rename(const mac_spec *s, const char *newname)
{
	static u8 nn[64];
	c2p(nn, newname, 63);
	pb_named(s->vref, s->dir, s->name);
	*(u8 **)(pb + 28) = nn;			/* ioMisc */
	return (int)t_hrename(pb);
}

int mx_set_finfo(const mac_spec *s, const unsigned char finfo[16])
{
	int err;
	pb_named(s->vref, s->dir, s->name);
	err = (int)t_hgetfinfo(pb);
	if (err)
		return err;
	m_copy(pb + 32, finfo, 16);
	L(48) = s->dir;				/* PBHGetFInfo returned the file number here */
	return (int)t_hsetfinfo(pb);
}

int mx_open(const mac_spec *s, int rsrc, int write)
{
	int err;
	pb_named(s->vref, s->dir, s->name);
	pb[27] = write ? 3 : 1;			/* fsRdWrPerm : fsRdPerm */
	err = (int)(rsrc ? t_hopenrf(pb) : t_hfsdispatch(0x1a, pb));	/* PBHOpenRF : PBHOpenDF */
	return err ? err : W(24);
}

long mx_read(int ref, void *buf, long len)
{
	int err;
	m_zero(pb, sizeof(pb));
	W(24) = (short)ref;
	*(void **)(pb + 32) = buf;
	L(36) = len;
	err = (int)t_read(pb);			/* from the current mark */
	if (err && err != E_EOF)
		return err;
	return L(40);
}

int mx_write(int ref, const void *buf, long len)
{
	int err;
	m_zero(pb, sizeof(pb));
	W(24) = (short)ref;
	*(const void **)(pb + 32) = buf;
	L(36) = len;
	err = (int)t_write(pb);
	return err ? err : L(40) != len ? E_DISKFULL : 0;
}

int mx_close(int ref)
{
	m_zero(pb, sizeof(pb));
	W(24) = (short)ref;
	return (int)t_close(pb);
}

void mx_flush(short vref)
{
	m_zero(pb, sizeof(pb));
	W(22) = vref;
	t_flushvol(pb);
}

int mx_proc_next(mac_proc *p)
{
	static u8 info[60];
	static u8 name[34];
	int err = (int)t_process(0x38, p->psn, 0);		/* GetNextProcess */
	if (err)
		return err;
	m_zero(info, sizeof(info));
	*(long *)info = sizeof(info);
	name[0] = 0;
	*(u8 **)(info + 4) = name;
	err = (int)t_process(0x3a, p->psn, info);		/* GetProcessInformation */
	if (err)
		return err;
	p2c(p->name, name, sizeof(p->name));
	p->type = *(unsigned long *)(info + 16);
	p->sig = *(unsigned long *)(info + 20);
	p->size = *(unsigned long *)(info + 32);
	p->free = *(unsigned long *)(info + 36);
	return 0;
}

int mx_proc_front(long psn[2])
{
	return (int)t_frontprocess(psn);
}

int mx_proc_raise(const long psn[2])
{
	return (int)t_process(0x3b, (void *)psn, 0);		/* SetFrontProcess */
}

int mx_quit(const long psn[2])
{
	static long target[2], event[2], reply[2];		/* AEDesc: type, handle */
	int err = (int)t_aecreatedesc('psn ', psn, 8, target);
	if (err)
		return err;
	err = (int)t_aecreateevent('aevt', 'quit', target, -1, 0, event);
	if (!err) {
		err = (int)t_aesend(event, reply, 0x21, 0, -1);	/* no reply, may interact */
		t_aedispose(event);
	}
	t_aedispose(target);
	return err;
}

int mx_launch(const mac_spec *s)
{
	static u8 spec[70], lpb[44];
	m_zero(spec, sizeof(spec));
	*(short *)spec = s->vref;
	*(long *)(spec + 2) = s->dir;
	c2p(spec + 6, s->name, 63);
	m_zero(lpb, sizeof(lpb));
	*(unsigned short *)(lpb + 6) = 0x4c43;			/* extendedBlock */
	*(long *)(lpb + 8) = sizeof(lpb) - 12;
	*(unsigned short *)(lpb + 14) = 0x4800;			/* launchContinue, launchNoFileFlags */
	*(u8 **)(lpb + 16) = spec;
	return (int)t_launch(lpb);
}

void mx_post_key(int c)
{
	t_postevent(3, c & 255);				/* keyDown */
	t_postevent(4, c & 255);				/* keyUp */
}

long mx_gestalt(unsigned long selector, long deflt)
{
	long v;
	return t_gestalt((long)selector, &v) ? deflt : v;
}

int mx_find_folder(unsigned long type, short *vref, long *dir)
{
	return (int)t_findfolder(-32768, (long)type, 1, vref, dir);	/* kOnSystemDisk, create */
}

int mx_wait(long ticks)
{
	static u8 ev[16];
	static int quit;			/* sticky: TYPE waits too and must not lose it */
	m_zero(ev, sizeof(ev));
	t_waitnextevent(-1, ev, ticks);
	/* the quit Apple event (Shut Down, Restart, or a request): class in message, ID in where */
	if (*(short *)ev == 23 && *(long *)(ev + 2) == 'aevt' && *(long *)(ev + 10) == 'quit')
		quit = 1;
	return quit;
}

void mx_init(void)
{
	t_initgraf();
}

unsigned long mx_ticks(void)
{
	return (unsigned long)t_tickcount();
}

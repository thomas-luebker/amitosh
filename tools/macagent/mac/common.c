/*
 *  common.c - small helpers shared by AmitoshAgent and the Control actions.
 *  No C library: this code is linked into Mac programs.
 */
#include "mac.h"

void m_zero(void *p, long n)
{
	char *c = p;
	while (n-- > 0)
		*c++ = 0;
}

void m_copy(void *d, const void *s, long n)
{
	char *a = d;
	const char *b = s;
	while (n-- > 0)
		*a++ = *b++;
}

int m_len(const char *s)
{
	int n = 0;
	while (s[n])
		n++;
	return n;
}

static int low(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

int m_same(const char *a, const char *b)
{
	while (*a && *b)
		if (low((unsigned char)*a++) != low((unsigned char)*b++))
			return 0;
	return !*a && !*b;
}

void m_cat(char *d, const char *s, int max)
{
	int n = m_len(d);
	while (*s && n < max - 1)
		d[n++] = *s++;
	d[n] = 0;
}

void m_cat_num(char *d, long v, int max)
{
	char t[12];
	unsigned long u = v < 0 ? 0UL - (unsigned long)v : (unsigned long)v;
	int n = 11;
	t[11] = 0;
	do {
		t[--n] = (char)('0' + u % 10);
		u /= 10;
	} while (u);
	if (v < 0)
		t[--n] = '-';
	m_cat(d, t + n, max);
}

void m_cat_type(char *d, unsigned long type, int max)
{
	char t[5];
	int i;
	for (i = 0; i < 4; i++) {
		unsigned c = (type >> (24 - 8 * i)) & 255;
		t[i] = (char)(c < 32 ? '?' : c);
	}
	t[4] = 0;
	m_cat(d, t, max);
}

/* The host keeps the file "Amitosh Host Agent" in the shared drawer, which is a volume
   of the Mac. Only when it is there may the illegal opcode be executed. Other disks do
   not count: a copy of the file on a real Mac would crash it. */
int mx_host_present(void)
{
	int i;
	char name[32];
	short vref;
	unsigned long a, b;
	for (i = 1; i < 32 && mx_volume(i, name, &vref, &a, &b) == 0; i++) {
		mac_spec s;
		mac_info info;
		if (mx_fsid() != 0x6261)	/* 'ba', extfs.cpp MY_FSID */
			continue;
		s.vref = vref;
		s.dir = 2;		/* the root directory */
		s.name[0] = 0;
		m_cat(s.name, "Amitosh Host Agent", sizeof(s.name));
		if (mx_info(&s, &info) == 0 && !info.is_dir)
			return 1;
	}
	return 0;
}

const char *m_errcode(int err)
{
	switch (err) {
		case E_DISKFULL: return "diskfull the disk is full";
		case E_NOTFOUND: case E_NODIR: return "notfound no such file or folder";
		case E_WRITEPROT: case E_VOLLOCKED: return "locked the disk is write protected";
		case E_BUSY: return "busy the file is in use (or the folder is not empty)";
		case E_EXISTS: return "exists it is already there";
		default: return "macerr Mac OS error";
	}
}

static int copy_fork(const mac_spec *from, const mac_spec *to, int rsrc)
{
	static char buf[4096];
	long n;
	int in, out, err = 0;
	in = mx_open(from, rsrc, 0);
	if (in < 0)
		return in;
	out = mx_open(to, rsrc, 1);
	if (out < 0) {
		mx_close(in);
		return out;
	}
	while (!err && (n = mx_read(in, buf, sizeof(buf))) != 0)
		err = n < 0 ? (int)n : mx_write(out, buf, n);
	mx_close(in);
	n = mx_close(out);
	return err ? err : (int)n;
}

/* Copy to a file that must not exist yet. Nothing is left behind on failure. */
int m_copy_file(const mac_spec *from, const mac_spec *to)
{
	mac_info i;
	unsigned char finfo[16];
	int err = mx_info(from, &i);
	if (err)
		return err;
	if (i.is_dir)
		return E_PARAM;
	err = mx_create(to);
	if (err)
		return err;
	if (i.dlen)
		err = copy_fork(from, to, 0);
	if (!err && i.rlen)
		err = copy_fork(from, to, 1);
	if (!err) {
		m_copy(finfo, i.finfo, 16);
		finfo[8] &= ~1;			/* "has been inited" off: the Finder places it anew */
		m_zero(finfo + 10, 6);		/* icon position and window */
		err = mx_set_finfo(to, finfo);
	}
	if (err)
		mx_delete(to);
	else
		mx_flush(to->vref);
	return err;
}

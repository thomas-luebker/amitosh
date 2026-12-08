/*
 *  agent.c - AmitoshAgent: a faceless background application (APPL 'AMRA') that does
 *  for the Amiga side what only code inside the Mac can: processes, launching, files
 *  on Mac volumes, typing text. Requests and replies go through the Amitosh host
 *  channel (docs/MACAGENT.md, "Remote control"). It is optional: nothing else needs it.
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#include "mac.h"

#define SELF "AmitoshAgent"
#define HOST_MAGIC 0x414d4954L

static char out[2048];
static long req_id;
static char chunk[8192];

static void flush_out(void)
{
	if (out[0])
		host_call(15, m_len(out), req_id, 0, 0, out, 0);
	out[0] = 0;
}

static void row(const char *line)
{
	if (m_len(out) + m_len(line) + 2 >= (int)sizeof(out))
		flush_out();
	m_cat(out, line, sizeof(out));
	m_cat(out, "\n", sizeof(out));
}

static void done(const char *status)
{
	flush_out();
	host_call(16, 0, req_id, 0, 0, (void *)status, 0);
}

static void done_err(int err)
{
	char s[120];
	s[0] = 0;
	m_cat(s, "ERR ", sizeof(s));
	m_cat(s, m_errcode(err), sizeof(s));
	m_cat(s, " (", sizeof(s));
	m_cat_num(s, err, sizeof(s));
	m_cat(s, ")", sizeof(s));
	done(s);
}

static void result(int err)
{
	if (err)
		done_err(err);
	else
		done("OK");
}

static void kv(const char *key, long v)
{
	char s[80];
	s[0] = 0;
	m_cat(s, key, sizeof(s));
	m_cat(s, "=", sizeof(s));
	m_cat_num(s, v, sizeof(s));
	row(s);
}

static void sysinfo(void)
{
	long v = mx_gestalt('sysv', 0);
	char s[80];
	long psn[2];
	mac_proc p;
	s[0] = 0;
	m_cat(s, "system_version=", sizeof(s));
	m_cat_num(s, (v >> 8) & 15, sizeof(s));
	m_cat(s, ".", sizeof(s));
	m_cat_num(s, (v >> 4) & 15, sizeof(s));
	m_cat(s, ".", sizeof(s));
	m_cat_num(s, v & 15, sizeof(s));
	row(s);
	kv("machine_id", mx_gestalt('mach', 0));
	kv("cpu_type", mx_gestalt('cput', 0));
	kv("physical_ram", mx_gestalt('ram ', 0));
	kv("logical_ram", mx_gestalt('lram', 0));
	kv("fpu_type", mx_gestalt('fpu ', 0));
	kv("quickdraw_version", mx_gestalt('qd  ', 0));
	kv("ticks", (long)mx_ticks());
	if (mx_proc_front(psn) == 0) {
		p.psn[0] = p.psn[1] = 0;
		while (mx_proc_next(&p) == 0)
			if (p.psn[0] == psn[0] && p.psn[1] == psn[1]) {
				s[0] = 0;
				m_cat(s, "front_application=", sizeof(s));
				m_cat(s, p.name, sizeof(s));
				row(s);
				break;
			}
	}
	done("OK");
}

/* name, type, signature, partition KB, free KB, front */
static void ps(void)
{
	mac_proc p;
	long front[2] = {0, 0};
	mx_proc_front(front);
	p.psn[0] = p.psn[1] = 0;
	while (mx_proc_next(&p) == 0) {
		char s[120];
		s[0] = 0;
		m_cat(s, p.name, sizeof(s));
		m_cat(s, "\t", sizeof(s));
		m_cat_type(s, p.type, sizeof(s));
		m_cat(s, "\t", sizeof(s));
		m_cat_type(s, p.sig, sizeof(s));
		m_cat(s, "\t", sizeof(s));
		m_cat_num(s, (long)(p.size / 1024), sizeof(s));
		m_cat(s, "\t", sizeof(s));
		m_cat_num(s, (long)(p.free / 1024), sizeof(s));
		m_cat(s, "\t", sizeof(s));
		m_cat_num(s, p.psn[0] == front[0] && p.psn[1] == front[1], sizeof(s));
		row(s);
	}
	done("OK");
}

static int find_proc(const char *name, mac_proc *p)
{
	p->psn[0] = p->psn[1] = 0;
	while (mx_proc_next(p) == 0)
		if (m_same(p->name, name))
			return 1;
	return 0;
}

static void volumes(void)
{
	int i;
	char name[32];
	short vref;
	unsigned long freekb, totalkb;
	for (i = 1; i < 32 && mx_volume(i, name, &vref, &freekb, &totalkb) == 0; i++) {
		char s[100];
		s[0] = 0;
		m_cat(s, name, sizeof(s));
		m_cat(s, ":\t", sizeof(s));
		m_cat_num(s, (long)freekb, sizeof(s));
		m_cat(s, "\t", sizeof(s));
		m_cat_num(s, (long)totalkb, sizeof(s));
		row(s);
	}
	done("OK");
}

/* kind, data bytes, resource bytes, type, creator, name */
static void list(const char *path)
{
	mac_spec spec;
	mac_info dir, i;
	char name[64];
	int n, err = mx_spec(path, &spec);
	if (!err)
		err = mx_info(&spec, &dir);
	if (!err && !dir.is_dir)
		err = E_NODIR;
	if (err) {
		done_err(err);
		return;
	}
	for (n = 1; n < 1000 && mx_index(spec.vref, dir.dirid, n, name, &i) == 0; n++) {
		char s[140];
		s[0] = 0;
		m_cat(s, i.is_dir ? "D\t" : "F\t", sizeof(s));
		m_cat_num(s, (long)i.dlen, sizeof(s));
		m_cat(s, "\t", sizeof(s));
		m_cat_num(s, (long)i.rlen, sizeof(s));
		m_cat(s, "\t", sizeof(s));
		if (!i.is_dir)
			m_cat_type(s, i.type, sizeof(s));
		m_cat(s, "\t", sizeof(s));
		if (!i.is_dir)
			m_cat_type(s, i.creator, sizeof(s));
		m_cat(s, "\t", sizeof(s));
		m_cat(s, name, sizeof(s));
		row(s);
	}
	done("OK");
}

static void copy(const char *from, const char *to)
{
	mac_spec a, b;
	int err = mx_spec(from, &a);
	if (!err) {
		err = mx_spec(to, &b);
		if (!err)
			err = E_EXISTS;			/* nothing is overwritten */
		else if (err == E_NOTFOUND)
			err = m_copy_file(&a, &b);
	}
	result(err);
}

/* Mac file -> Amiga file (the host knows the Amiga name) */
static void get(const char *path)
{
	mac_spec s;
	mac_info i;
	int fork, err = mx_spec(path, &s);
	if (!err)
		err = mx_info(&s, &i);
	if (!err && i.is_dir)
		err = E_PARAM;
	if (err) {
		done_err(err);
		return;
	}
	for (fork = 0; fork < 2; fork++) {
		long off = 0, n = 0;
		int ref;
		if (fork && !i.rlen)
			continue;
		ref = mx_open(&s, fork, 0);
		if (ref < 0) {
			done_err(ref);
			return;
		}
		do {
			n = mx_read(ref, chunk, sizeof(chunk));
			if (n < 0)
				break;
			/* the first write creates the file, also when it is empty */
			if ((n || !off) && host_call(18, n, req_id, fork, off, chunk, 0) != n) {
				mx_close(ref);
				done("ERR io writing the Amiga file failed");
				return;
			}
			off += n;
		} while (n > 0);
		mx_close(ref);
		if (n < 0) {
			done_err((int)n);
			return;
		}
	}
	if (host_call(18, 16, req_id, 2, 0, i.finfo, 0) != 16) {
		done("ERR io writing the Finder info failed");
		return;
	}
	done("OK");
}

/* Amiga file -> Mac file. An existing file is only replaced with "force", and only
   after the new one is complete. */
static void put(const char *path, int force)
{
	mac_spec dst, tmp;
	mac_info i;
	unsigned char finfo[16];
	int fork, exists, err = mx_spec(path, &dst);
	if (err && err != E_NOTFOUND) {
		done_err(err);
		return;
	}
	exists = !err;
	if (exists && (!force || (mx_info(&dst, &i) == 0 && i.is_dir))) {
		done_err(E_EXISTS);
		return;
	}
	tmp = dst;
	tmp.name[0] = 0;
	m_cat(tmp.name, "Amitosh transfer temp", sizeof(tmp.name));
	mx_delete(&tmp);
	err = mx_create(&tmp);
	for (fork = 0; fork < 2 && !err; fork++) {
		long off = 0, n;
		int ref = 0;
		while (!err) {
			n = host_call(17, sizeof(chunk), req_id, fork, off, 0, chunk);
			if (n < 0) {
				mx_delete(&tmp);
				done("ERR io reading the Amiga file failed");
				return;
			}
			if (!n)
				break;
			if (!ref) {
				ref = mx_open(&tmp, fork, 1);
				if (ref < 0) {
					err = ref;
					ref = 0;
					break;
				}
			}
			err = mx_write(ref, chunk, n);
			off += n;
		}
		if (ref) {
			int e = mx_close(ref);
			if (!err)
				err = e;
		}
	}
	if (!err) {
		if (host_call(17, 16, req_id, 2, 0, 0, finfo) != 16) {
			m_zero(finfo, 16);
			m_copy(finfo, "????????", 8);
		}
		finfo[8] &= ~1;
		err = mx_set_finfo(&tmp, finfo);
	}
	if (!err && exists)
		err = mx_delete(&dst);
	if (!err)
		err = mx_rename(&tmp, dst.name);
	if (err)
		mx_delete(&tmp);
	else
		mx_flush(dst.vref);
	result(err);
}

/* line: id TAB VERB [TAB arg]... */
static void handle(char *line)
{
	char *f[6];
	int n = 0, i;
	mac_spec s;
	mac_proc p;
	const char *verb, *a1, *a2;
	f[n++] = line;
	for (; *line && n < 6; line++)
		if (*line == '\t') {
			*line = 0;
			f[n++] = line + 1;
		}
	req_id = 0;
	for (i = 0; f[0][i] >= '0' && f[0][i] <= '9'; i++)
		req_id = (long)((unsigned long)req_id * 10 + (f[0][i] - '0'));
	verb = n > 1 ? f[1] : "";
	a1 = n > 2 ? f[2] : "";
	a2 = n > 3 ? f[3] : "";
	out[0] = 0;

	if (m_same(verb, "SYSINFO"))
		sysinfo();
	else if (m_same(verb, "PS"))
		ps();
	else if (m_same(verb, "VOLUMES"))
		volumes();
	else if (m_same(verb, "LS"))
		list(a1);
	else if (m_same(verb, "MKDIR")) {
		int err = mx_spec(a1, &s);
		result(!err ? E_EXISTS : err == E_NOTFOUND ? mx_mkdir(&s) : err);
	} else if (m_same(verb, "DELETE")) {
		int err = mx_spec(a1, &s);
		if (!err && s.dir == 1)
			err = E_PARAM;			/* never a volume */
		result(err ? err : mx_delete(&s));
	} else if (m_same(verb, "COPY"))
		copy(a1, a2);
	else if (m_same(verb, "GET"))
		get(a1);
	else if (m_same(verb, "PUT"))
		put(a1, m_same(a2, "force"));
	else if (m_same(verb, "LAUNCH")) {
		int err = mx_spec(a1, &s);
		result(err ? err : mx_launch(&s));
	} else if (m_same(verb, "QUITAPP") || m_same(verb, "FRONT")) {
		if (!find_proc(a1, &p))
			done("ERR notfound no such process (see PS)");
		else if (m_same(verb, "FRONT"))
			result(mx_proc_raise(p.psn));
		else if (m_same(p.name, SELF))
			done("ERR args the agent does not quit itself");
		else
			result(mx_quit(p.psn));		/* OK = asked; it may still ask to save */
	} else if (m_same(verb, "TYPE")) {
		for (i = 0; a1[i]; i++) {
			mx_post_key((unsigned char)a1[i]);
			mx_wait(1);
		}
		done("OK");
	} else
		done("ERR unknown this AmitoshAgent does not know the request");
}

/* One round: fetch and execute a request. Returns the ticks to sleep afterwards */
int agent_step(void)
{
	static char line[640];
	long n = host_call(14, sizeof(line), 0, 0, 0, line, 0);
	if (n > 0 && n < (long)sizeof(line)) {
		line[n] = 0;
		handle(line);
		return 2;
	}
	return n == 0 ? 20 : 120;		/* idle; switched off or no host channel */
}

void agent_main(void)
{
	int host = 0, sleep;
	mx_init();
	if (mx_wait(300))			/* let the boot finish first */
		return;
	for (;;) {
		if (!host && mx_host_present())
			host = host_call(0, 0, 0, 0, 0, 0, 0) == HOST_MAGIC;
		sleep = host ? agent_step() : 600;
		if (mx_wait(sleep))
			return;
	}
}

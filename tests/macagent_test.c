/*
 *  Host test of the C code that runs inside the Mac (tools/macagent/mac: agent.c,
 *  setup.c, common.c) against an in-memory Mac and host channel. The trap glue
 *  (macos.c, traps.s) is not covered: it only runs on a Mac.
 *      cc -Wall -Wno-multichar -o /tmp/macagent_test tests/macagent_test.c && /tmp/macagent_test
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../tools/macagent/mac/common.c"
#include "../tools/macagent/mac/agent.c"
#include "../tools/macagent/mac/setup.c"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

/* ---- the fake Mac ---- */
#define NODES 64
typedef struct {
	int used, is_dir;
	short vref;
	long parent, id;
	char name[64];
	unsigned char data[20000], rsrc[20000], finfo[16];
	long dlen, rlen;
} node;
static node nodes[NODES];
static long next_id = 100;
static int vol_locked, vol_full, remote_state = 1, switch_calls;
static struct { int used, rsrc; node *n; long pos; } refs[8];
static int quit_asked, launched, typed;
static char typed_text[64];

static node *add(short vref, long parent, const char *name, int is_dir)
{
	int i;
	for (i = 0; i < NODES; i++)
		if (!nodes[i].used) {
			node *n = &nodes[i];
			memset(n, 0, sizeof(*n));
			n->used = 1;
			n->vref = vref;
			n->parent = parent;
			n->is_dir = is_dir;
			n->id = is_dir ? next_id++ : 0;
			strcpy(n->name, name);
			return n;
		}
	abort();
}

static node *find(short vref, long parent, const char *name)
{
	int i;
	for (i = 0; i < NODES; i++)
		if (nodes[i].used && nodes[i].vref == vref && nodes[i].parent == parent && m_same(nodes[i].name, name))
			return &nodes[i];
	return NULL;
}

/* two volumes: -1 "Macintosh HD", -2 "Shared". The program was started from Shared. */
static node *vol1, *vol2, *sysf, *amenu, *startup;

int mx_spec(const char *path, mac_spec *s)
{
	char t[256], *p, *colon;
	node *cur = vol2, *n;
	strcpy(t, path);
	p = t;
	colon = strchr(p, ':');
	if (colon && colon != p) {
		*colon = 0;
		cur = find(-1, 1, p) ? find(-1, 1, p) : find(-2, 1, p);
		if (!cur)
			return E_NOTFOUND - 1000;
		p = colon + 1;
		if (!*p) {
			s->vref = cur->vref;
			s->dir = 1;
			strcpy(s->name, cur->name);
			return 0;
		}
	} else if (colon)
		p++;
	while ((colon = strchr(p, ':')) != NULL && colon[1]) {
		*colon = 0;
		cur = find(cur->vref, cur->id, p);
		if (!cur || !cur->is_dir)
			return E_NODIR;
		p = colon + 1;
	}
	if ((colon = strchr(p, ':')) != NULL)
		*colon = 0;
	s->vref = cur->vref;
	s->dir = cur->id;
	strcpy(s->name, p);
	n = find(cur->vref, cur->id, p);
	return n ? 0 : E_NOTFOUND;
}

static void fill(const node *n, mac_info *i)
{
	memset(i, 0, sizeof(*i));
	i->is_dir = n->is_dir;
	i->dirid = n->id;
	i->dlen = n->dlen;
	i->rlen = n->rlen;
	memcpy(i->finfo, n->finfo, 16);
	i->type = ((unsigned long)n->finfo[0] << 24) | (n->finfo[1] << 16) | (n->finfo[2] << 8) | n->finfo[3];
	i->creator = ((unsigned long)n->finfo[4] << 24) | (n->finfo[5] << 16) | (n->finfo[6] << 8) | n->finfo[7];
}
int mx_info(const mac_spec *s, mac_info *i)
{
	node *n = find(s->vref, s->dir, s->name);
	if (!n)
		return E_NOTFOUND;
	fill(n, i);
	return 0;
}
int mx_index(short vref, long dir, int index, char name[64], mac_info *i)
{
	int k;
	for (k = 0; k < NODES; k++)
		if (nodes[k].used && nodes[k].vref == vref && nodes[k].parent == dir && --index == 0) {
			strcpy(name, nodes[k].name);
			fill(&nodes[k], i);
			return 0;
		}
	return E_NOTFOUND;
}
static int last_vol;
int mx_fsid(void) { return last_vol == 2 ? 0x6261 : 0; }
void mx_init(void) { }
int mx_volume(int index, char name[32], short *vref, unsigned long *freekb, unsigned long *totalkb)
{
	if (index > 2)
		return -35;
	strcpy(name, index == 1 ? "Macintosh HD" : "Shared");
	*vref = -index;
	last_vol = index;
	*freekb = 10;
	*totalkb = 20;
	return 0;
}
static int writable(short vref) { return vref == -1 && vol_locked ? E_VOLLOCKED : 0; }
static int make(const mac_spec *s, int is_dir)
{
	if (writable(s->vref))
		return E_VOLLOCKED;
	if (find(s->vref, s->dir, s->name))
		return E_EXISTS;
	add(s->vref, s->dir, s->name, is_dir);
	return 0;
}
int mx_create(const mac_spec *s) { return make(s, 0); }
int mx_mkdir(const mac_spec *s) { return make(s, 1); }
int mx_delete(const mac_spec *s)
{
	node *n = find(s->vref, s->dir, s->name);
	char nm[64];
	mac_info i;
	if (writable(s->vref))
		return E_VOLLOCKED;
	if (!n)
		return E_NOTFOUND;
	if (n->is_dir && mx_index(n->vref, n->id, 1, nm, &i) == 0)
		return E_BUSY;
	n->used = 0;
	return 0;
}
int mx_rename(const mac_spec *s, const char *newname)
{
	node *n = find(s->vref, s->dir, s->name);
	if (!n)
		return E_NOTFOUND;
	if (find(s->vref, s->dir, newname))
		return E_EXISTS;
	strcpy(n->name, newname);
	return 0;
}
int mx_set_finfo(const mac_spec *s, const unsigned char finfo[16])
{
	node *n = find(s->vref, s->dir, s->name);
	if (!n)
		return E_NOTFOUND;
	memcpy(n->finfo, finfo, 16);
	return 0;
}
int mx_open(const mac_spec *s, int rsrc, int write)
{
	node *n = find(s->vref, s->dir, s->name);
	int i;
	if (!n)
		return E_NOTFOUND;
	if (write && writable(s->vref))
		return E_VOLLOCKED;
	for (i = 1; i < 8; i++)
		if (!refs[i].used) {
			refs[i].used = 1;
			refs[i].n = n;
			refs[i].rsrc = rsrc;
			refs[i].pos = 0;
			return i;
		}
	return -42;
}
long mx_read(int ref, void *buf, long len)
{
	node *n = refs[ref].n;
	long have = (refs[ref].rsrc ? n->rlen : n->dlen) - refs[ref].pos;
	if (len > have)
		len = have;
	memcpy(buf, (refs[ref].rsrc ? n->rsrc : n->data) + refs[ref].pos, len);
	refs[ref].pos += len;
	return len;
}
int mx_write(int ref, const void *buf, long len)
{
	node *n = refs[ref].n;
	if (vol_full)
		return E_DISKFULL;
	memcpy((refs[ref].rsrc ? n->rsrc : n->data) + refs[ref].pos, buf, len);
	refs[ref].pos += len;
	if (refs[ref].rsrc)
		n->rlen = refs[ref].pos;
	else
		n->dlen = refs[ref].pos;
	return 0;
}
int mx_close(int ref) { refs[ref].used = 0; return 0; }
void mx_flush(short vref) { (void)vref; }

static const struct { const char *name; unsigned long sig; } procs[] = {{"Finder", 'MACS'}, {"AmitoshAgent", 'AMRA'}};
int mx_proc_next(mac_proc *p)
{
	long k = p->psn[1];
	if (k >= 2)
		return -600;
	p->psn[1] = k + 1;
	strcpy(p->name, procs[k].name);
	p->type = 'APPL';
	p->sig = procs[k].sig;
	p->size = 4096 * 1024;
	p->free = 1024;
	return 0;
}
int mx_proc_front(long psn[2]) { psn[0] = 0; psn[1] = 1; return 0; }
int mx_proc_raise(const long psn[2]) { (void)psn; return 0; }
int mx_quit(const long psn[2]) { quit_asked = (int)psn[1]; return 0; }
int mx_launch(const mac_spec *s) { (void)s; launched++; return 0; }
void mx_post_key(int c) { typed_text[typed++] = (char)c; }
long mx_gestalt(unsigned long sel, long d) { return sel == 'sysv' ? 0x0755 : d; }
int mx_find_folder(unsigned long type, short *vref, long *dir)
{
	*vref = -1;
	*dir = type == 'amnu' ? amenu->id : startup->id;
	return 0;
}
int mx_wait(long ticks) { (void)ticks; return 0; }
unsigned long mx_ticks(void) { return 1234; }

/* ---- the fake host channel ---- */
static char request[600], reply_data[8000], reply_status[200];
static unsigned char amiga[3][20000];
static long amiga_len[3], switch_state_arg;

long host_call(long fn, long d1, long d2, long d3, long d4, void *a0, void *a1)
{
	(void)d2;
	switch (fn) {
		case 14: {
			long n = strlen(request);
			if (remote_state != 1)
				return -2;
			memcpy(a0, request, n + 1);
			request[0] = 0;
			return n;
		}
		case 15: strncat(reply_data, a0, d1); return 0;
		case 16: strcpy(reply_status, a0); return 0;
		case 17: {
			long n = amiga_len[d3] - d4;
			if (n > d1)
				n = d1;
			if (n > 0)
				memcpy(a1, amiga[d3] + d4, n);
			return n > 0 ? n : 0;
		}
		case 18:
			if (!d4)
				amiga_len[d3] = 0;
			memcpy(amiga[d3] + d4, a0, d1);
			amiga_len[d3] = d4 + d1;
			return d1;
		case 19:
			if (remote_state < 0)
				return -2;
			if (d1 < 2) {
				switch_calls++;
				switch_state_arg = d1;
				remote_state = (int)d1;
			}
			return remote_state;
	}
	return -1;
}

static const char *run(const char *line)
{
	strcpy(request, line);
	reply_data[0] = reply_status[0] = 0;
	agent_step();
	return reply_status;
}
#define OK(line) CHECK(!strcmp(run(line), "OK"))
#define ERR(line, code) CHECK(!strncmp(run(line), "ERR " code, strlen("ERR " code)))

static void set_finfo(node *n, const char *tc) { memcpy(n->finfo, tc, 8); }
static const char *text(const unsigned char *p) { static char t[100]; memcpy(t, p + 1, p[0]); t[p[0]] = 0; return t; }
#define SAYS(action, part) CHECK(strstr(text((const unsigned char *)setup_action(action, 1)), part) != NULL)

static void world(void)
{
	node *n;
	int i;
	memset(nodes, 0, sizeof(nodes));
	vol1 = add(-1, 1, "Macintosh HD", 1); vol1->id = 2;
	vol2 = add(-2, 1, "Shared", 1); vol2->id = 2;
	sysf = add(-1, 2, "System Folder", 1);
	amenu = add(-1, sysf->id, "Apple Menu Items", 1);
	startup = add(-1, sysf->id, "Startup Items", 1);
	n = add(-2, 2, "Amitosh Host Agent", 0);
	n = add(-2, 2, "Amitosh Control", 0);
	set_finfo(n, "APPLAMAG");
	n->finfo[8] = 0x21;
	n->rlen = 9000;
	for (i = 0; i < n->rlen; i++)
		n->rsrc[i] = (unsigned char)(i * 7);
	n = add(-2, 2, "AmitoshAgent", 1);	/* the separate package: a folder */
	n = add(-2, n->id, "AmitoshAgent", 0);
	set_finfo(n, "APPLAMRA");
	n->rlen = 100;
}

int main(void)
{
	node *n;
	int i;

	world();
	CHECK(mx_host_present());
	find(-2, 2, "Amitosh Host Agent")->used = 0;	/* a copy on another disk does not count */
	add(-1, 2, "Amitosh Host Agent", 0);
	CHECK(!mx_host_present());
	world();

	/* ---- agent requests ---- */
	OK("1\tSYSINFO");
	CHECK(strstr(reply_data, "system_version=7.5.5\n") && strstr(reply_data, "front_application=Finder\n"));
	OK("2\tPS");
	CHECK(strstr(reply_data, "Finder\tAPPL\tMACS\t4096\t1\t1\n") != NULL);
	OK("3\tVOLUMES");
	CHECK(strstr(reply_data, "Shared:\t10\t20\n") != NULL);
	OK("4\tMKDIR\tMacintosh HD:Work");
	ERR("5\tMKDIR\tMacintosh HD:Work", "exists");
	n = add(-1, 2, "a.txt", 0);
	set_finfo(n, "TEXTttxt");
	n->dlen = 10000;
	for (i = 0; i < n->dlen; i++)
		n->data[i] = (unsigned char)i;
	n->rlen = 5;
	memcpy(n->rsrc, "rsrc!", 5);
	OK("6\tCOPY\tMacintosh HD:a.txt\tMacintosh HD:Work:b.txt");
	ERR("7\tCOPY\tMacintosh HD:a.txt\tMacintosh HD:Work:b.txt", "exists");
	OK("8\tLS\tMacintosh HD:Work:");
	CHECK(strstr(reply_data, "F\t10000\t5\tTEXT\tttxt\tb.txt\n") != NULL);
	ERR("9\tLS\tMacintosh HD:a.txt", "notfound");
	ERR("10\tDELETE\tMacintosh HD:Work", "busy");
	ERR("11\tDELETE\tMacintosh HD:", "macerr");
	OK("12\tDELETE\tMacintosh HD:Work:b.txt");
	ERR("13\tDELETE\tMacintosh HD:Work:b.txt", "notfound");

	/* GET: both forks and the Finder info reach the Amiga */
	OK("14\tGET\tMacintosh HD:a.txt");
	CHECK(amiga_len[0] == 10000 && amiga[0][9999] == (unsigned char)9999);
	CHECK(amiga_len[1] == 5 && !memcmp(amiga[1], "rsrc!", 5));
	CHECK(amiga_len[2] == 16 && !memcmp(amiga[2], "TEXTttxt", 8));
	/* PUT: and back, without overwriting unless forced */
	OK("15\tPUT\tMacintosh HD:c.txt");
	n = find(-1, 2, "c.txt");
	CHECK(n && n->dlen == 10000 && n->rlen == 5 && !memcmp(n->finfo, "TEXTttxt", 8));
	ERR("16\tPUT\tMacintosh HD:c.txt", "exists");
	amiga_len[0] = 3;
	OK("17\tPUT\tMacintosh HD:c.txt\tforce");
	CHECK(find(-1, 2, "c.txt")->dlen == 3 && !find(-1, 2, "Amitosh transfer temp"));
	vol_full = 1;				/* the old file survives a full disk */
	amiga_len[0] = 8;
	ERR("18\tPUT\tMacintosh HD:c.txt\tforce", "diskfull");
	CHECK(find(-1, 2, "c.txt")->dlen == 3 && !find(-1, 2, "Amitosh transfer temp"));
	vol_full = 0;

	OK("19\tLAUNCH\tMacintosh HD:a.txt");
	CHECK(launched == 1);
	OK("20\tQUITAPP\tfinder");
	CHECK(quit_asked == 1);
	ERR("21\tQUITAPP\tAmitoshAgent", "args");
	ERR("22\tQUITAPP\tNope", "notfound");
	OK("23\tTYPE\thi there");
	CHECK(!strcmp(typed_text, "hi there"));
	ERR("24\tBOGUS", "unknown");
	remote_state = 0;
	CHECK(agent_step() == 120);

	/* ---- the switch ---- */
	world();
	remote_state = 1;
	SAYS(1, "switched off");
	CHECK(remote_state == 0);
	SAYS(1, "switched on");
	remote_state = -1;			/* pref remote false */
	switch_calls = 0;
	SAYS(1, "Amiga side");
	CHECK(switch_calls == 0);

	/* ---- install and remove ---- */
	SAYS(3, "Not installed");
	SAYS(2, "Installed in Apple Menu Items");
	n = find(-1, amenu->id, "Amitosh Control");
	CHECK(n && n->rlen == 9000 && n->rsrc[8999] == (unsigned char)(8999 * 7));
	CHECK(n && !memcmp(n->finfo, "APPLAMAG", 8) && n->finfo[8] == 0x20);	/* bundle kept, inited cleared */
	SAYS(2, "Click Install again");
	SAYS(2, "Installed in");
	SAYS(2, "Click Install again");		/* asks again the next time */
	SAYS(4, "Installed in Startup Items");	/* found in the AmitoshAgent folder */
	CHECK(find(-1, startup->id, "AmitoshAgent") != NULL);
	SAYS(5, "Removed from Startup Items");
	CHECK(quit_asked == 2 && !find(-1, startup->id, "AmitoshAgent"));
	vol_locked = 1;
	SAYS(4, "write protected");
	SAYS(3, "write protected");
	vol_locked = 0;
	vol_full = 1;
	SAYS(2, "Click Install again");
	SAYS(2, "disk is full");
	CHECK(find(-1, amenu->id, "Amitosh Control")->rlen == 9000 && !find(-1, amenu->id, "Amitosh install temp"));
	vol_full = 0;
	set_finfo(find(-1, amenu->id, "Amitosh Control"), "TEXTttxt");
	SAYS(3, "not ours");
	SAYS(2, "Click Install again");
	SAYS(2, "another file");
	find(-2, 2, "Amitosh Control")->used = 0;
	SAYS(2, "no copy to install from");

	printf("%d checks, %d failed\n", checks, fails);
	return fails != 0;
}

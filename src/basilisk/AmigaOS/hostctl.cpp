/*
 *  hostctl.cpp - see hostctl.h. Pure C subset (tests/hostctl_test.c includes this file).
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#include <string.h>
#include <stdio.h>
#include "hostctl.h"

static int hc_lower(int c) { return (c >= 'A' && c <= 'Z') ? c + 32 : c; }

int hc_same(const char *a, const char *b)
{
	while (*a && *b)
		if (hc_lower((unsigned char)*a++) != hc_lower((unsigned char)*b++))
			return 0;
	return *a == 0 && *b == 0;
}

static int hc_contains(const char *hay, const char *needle)
{
	size_t i, n = strlen(needle), h = strlen(hay), k;
	if (n == 0)
		return 1;
	for (i = 0; i + n <= h; i++) {
		for (k = 0; k < n; k++)
			if (hc_lower((unsigned char)hay[i + k]) != hc_lower((unsigned char)needle[k]))
				break;
		if (k == n)
			return 1;
	}
	return 0;
}

int hc_number(const char *s, long *out)
{
	long v = 0;
	int neg = 0, n = 0;
	if (*s == '-') {
		neg = 1;
		s++;
	}
	while (*s >= '0' && *s <= '9' && n < 9) {
		v = v * 10 + (*s++ - '0');
		n++;
	}
	if (!n || *s)
		return 0;
	*out = neg ? -v : v;
	return 1;
}

/* ---- command lines ---- */
int hc_parse(const char *line, hc_cmd *c)
{
	char *w;
	const char *p = line;
	int n = 0;
	memset(c, 0, sizeof(*c));
	while (*p == ' ' || *p == '\t')
		p++;
	while (*p >= '0' && *p <= '9' && n < 10) {
		c->id = c->id * 10 + (uint32_t)(*p++ - '0');
		n++;
	}
	if (!n || (*p && *p != ' ' && *p != '\t'))
		return -1;
	while (*p == ' ' || *p == '\t')
		p++;
	n = 0;
	while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n' && n < (int)sizeof(c->verb) - 1) {
		c->verb[n++] = (*p >= 'a' && *p <= 'z') ? *p - 32 : *p;
		p++;
	}
	c->verb[n] = 0;
	if (!n || (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n'))
		return -2;
	if (strlen(p) >= sizeof(c->store))
		return -2;
	w = c->store;
	for (;;) {
		while (*p == ' ' || *p == '\t')
			p++;
		if (!*p || *p == '\r' || *p == '\n')
			return 0;
		if (c->argc == HC_MAXARG)
			return -2;
		c->argv[c->argc++] = w;
		if (*p == '"') {
			p++;
			while (*p && *p != '"' && *p != '\r' && *p != '\n')
				*w++ = *p++;
			if (*p != '"')
				return -2;
			p++;
		} else {
			while (*p && *p != ' ' && *p != '\t' && *p != '\r' && *p != '\n')
				*w++ = *p++;
		}
		*w++ = 0;
	}
}

int hc_mac_verb(const char *verb)
{
	static const struct { const char *v; int args; } t[] = {
		{"SYSINFO", 0}, {"PS", 0}, {"LAUNCH", 1}, {"QUITAPP", 1}, {"FRONT", 1}, {"VOLUMES", 0},
		{"LS", 1}, {"MKDIR", 1}, {"DELETE", 1}, {"COPY", 2}, {"TYPE", 1}, {"GET", 2}, {"PUT", 2},
		{NULL, 0}
	};
	int i;
	for (i = 0; t[i].v; i++)
		if (!strcmp(verb, t[i].v))
			return t[i].args;
	return -1;
}

/* ---- keys ---- */
int hc_char_key(unsigned char c, int *shift)
{
	/* index = key code 0x00..0x32; 0 where the code has no character */
	static const char plain[] = "asdfhgzxcv\0bqweryt123465=97-80]ou[ip\0lj'k;\\,/nm.\0\0`";
	static const char shifted[] = "ASDFHGZXCV\0BQWERYT!@#$^%+(&_*)}OU{IP\0LJ\"K:|<?NM>\0\0~";
	int i;
	*shift = 0;
	if (c == ' ') return 0x31;
	if (c == '\n' || c == '\r') return 0x24;
	if (c == '\t') return 0x30;
	if (c == 0)
		return -1;
	for (i = 0; i < 0x33; i++) {
		if ((unsigned char)plain[i] == c)
			return i;
		if ((unsigned char)shifted[i] == c) {
			*shift = 1;
			return i;
		}
	}
	return -1;
}

static int hc_key_name(const char *n)
{
	static const struct { const char *n; uint8_t code; } t[] = {
		{"return", 0x24}, {"tab", 0x30}, {"space", 0x31}, {"delete", 0x33}, {"backspace", 0x33},
		{"esc", 0x35}, {"escape", 0x35}, {"enter", 0x4c}, {"forwarddelete", 0x75}, {"help", 0x72},
		{"home", 0x73}, {"end", 0x77}, {"pageup", 0x74}, {"pagedown", 0x79},
		{"left", 0x3b}, {"right", 0x3c}, {"down", 0x3d}, {"up", 0x3e}, {"power", 0x7f},
		{"cmd", HC_MOD_CMD}, {"command", HC_MOD_CMD}, {"shift", HC_MOD_SHIFT},
		{"opt", HC_MOD_OPT}, {"option", HC_MOD_OPT}, {"alt", HC_MOD_OPT},
		{"ctrl", HC_MOD_CTRL}, {"control", HC_MOD_CTRL}, {"capslock", 0x39},
		{"f1", 0x7a}, {"f2", 0x78}, {"f3", 0x63}, {"f4", 0x76}, {"f5", 0x60}, {"f6", 0x61},
		{"f7", 0x62}, {"f8", 0x64}, {"f9", 0x65}, {"f10", 0x6d}, {"f11", 0x67}, {"f12", 0x6f},
		{NULL, 0}
	};
	int i, shift;
	for (i = 0; t[i].n; i++)
		if (hc_same(n, t[i].n))
			return t[i].code;
	if (n[0] && !n[1])
		return hc_char_key((unsigned char)hc_lower((unsigned char)n[0]), &shift);
	return -1;
}

int hc_key_combo(const char *combo, uint8_t mods[4], uint8_t *key)
{
	char part[20];
	int nm = 0;
	for (;;) {
		int n = 0, code;
		/* a "+" standing alone (or last) is the key itself */
		while (*combo && (*combo != '+' || n == 0) && n < (int)sizeof(part) - 1)
			part[n++] = *combo++;
		part[n] = 0;
		code = hc_key_name(part);
		if (code < 0)
			return -1;
		if (!*combo) {
			*key = (uint8_t)code;
			return nm;
		}
		if (*combo != '+' || nm == 4 ||
		    (code != HC_MOD_CMD && code != HC_MOD_SHIFT && code != HC_MOD_OPT && code != HC_MOD_CTRL))
			return -1;
		mods[nm++] = (uint8_t)code;
		combo++;
	}
}

/* ---- PNG ---- */
static uint32_t hc_crc(uint32_t c, const uint8_t *d, size_t n)
{
	static uint32_t t[256];
	size_t i;
	if (!t[1]) {
		uint32_t k, v;
		int b;
		for (k = 0; k < 256; k++) {
			v = k;
			for (b = 0; b < 8; b++)
				v = (v & 1) ? 0xedb88320UL ^ (v >> 1) : v >> 1;
			t[k] = v;
		}
	}
	for (i = 0; i < n; i++)
		c = t[(c ^ d[i]) & 255] ^ (c >> 8);
	return c;
}

static void hc_put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

static void hc_raw(hc_png *p, const void *d, size_t n)
{
	if (!p->failed && !p->write(p->ctx, d, n))
		p->failed = 1;
}

static void hc_body(hc_png *p, const uint8_t *d, size_t n)	/* chunk data: counted in the CRC */
{
	p->crc = hc_crc(p->crc, d, n);
	hc_raw(p, d, n);
}

static void hc_chunk_begin(hc_png *p, const char *type, uint32_t len)
{
	uint8_t l[4];
	hc_put32(l, len);
	hc_raw(p, l, 4);
	p->crc = 0xffffffffUL;
	hc_body(p, (const uint8_t *)type, 4);
}

static void hc_chunk_end(hc_png *p)
{
	uint8_t c[4];
	hc_put32(c, p->crc ^ 0xffffffffUL);
	hc_raw(p, c, 4);
}

int hc_png_begin(hc_png *p, hc_write_fn write, void *ctx, uint32_t width, uint32_t height,
	const uint8_t *palette, int ncolors)
{
	static const uint8_t sig[8] = {137, 80, 78, 71, 13, 10, 26, 10};
	uint8_t h[13], z[2] = {0x78, 0x01};
	memset(p, 0, sizeof(*p));
	p->write = write;
	p->ctx = ctx;
	p->height = height;
	p->row_bytes = palette ? width : width * 3;
	p->a1 = 1;
	if (!width || !height || p->row_bytes > 65000 || height > 8192 || (palette && (ncolors < 1 || ncolors > 256)))
		return 0;
	hc_raw(p, sig, 8);
	hc_put32(h, width);
	hc_put32(h + 4, height);
	h[8] = 8;
	h[9] = palette ? 3 : 2;
	h[10] = h[11] = h[12] = 0;
	hc_chunk_begin(p, "IHDR", 13);
	hc_body(p, h, 13);
	hc_chunk_end(p);
	if (palette) {
		hc_chunk_begin(p, "PLTE", (uint32_t)ncolors * 3);
		hc_body(p, palette, (size_t)ncolors * 3);
		hc_chunk_end(p);
	}
	hc_chunk_begin(p, "IDAT", 2 + height * (5 + 1 + p->row_bytes) + 4);
	hc_body(p, z, 2);
	return !p->failed;
}

static void hc_adler(hc_png *p, const uint8_t *d, size_t n)
{
	while (n) {
		size_t k = n > 3800 ? 3800 : n;
		n -= k;
		while (k--) {
			p->a1 += *d++;
			p->a2 += p->a1;
		}
		p->a1 %= 65521;
		p->a2 %= 65521;
	}
}

int hc_png_row(hc_png *p, const uint8_t *row)
{
	uint8_t h[6];
	uint32_t len = p->row_bytes + 1;
	if (p->rows >= p->height)
		return 0;
	p->rows++;
	h[0] = p->rows == p->height;		/* last stored block */
	h[1] = (uint8_t)len; h[2] = (uint8_t)(len >> 8);
	h[3] = (uint8_t)~len; h[4] = (uint8_t)(~len >> 8);
	h[5] = 0;				/* PNG filter: none */
	hc_body(p, h, 6);
	hc_adler(p, h + 5, 1);
	hc_body(p, row, p->row_bytes);
	hc_adler(p, row, p->row_bytes);
	return !p->failed;
}

int hc_png_end(hc_png *p)
{
	uint8_t a[4];
	if (p->rows != p->height)
		return 0;
	hc_put32(a, (p->a2 << 16) | p->a1);
	hc_body(p, a, 4);
	hc_chunk_end(p);
	hc_chunk_begin(p, "IEND", 0);
	hc_chunk_end(p);
	return !p->failed;
}

void hc_convert_row(const uint8_t *src, uint8_t *dst, uint32_t width, int depth)
{
	uint32_t x;
	if (depth <= 2) {
		unsigned bits = 1u << depth, mask = (1u << bits) - 1;
		for (x = 0; x < width; x++) {
			unsigned pos = x * bits;
			dst[x] = (uint8_t)((src[pos >> 3] >> (8 - bits - (pos & 7))) & mask);
		}
	} else if (depth == 3) {
		memcpy(dst, src, width);
	} else if (depth == 4) {		/* x1 R5 G5 B5, big endian */
		for (x = 0; x < width; x++) {
			unsigned v = ((unsigned)src[x * 2] << 8) | src[x * 2 + 1];
			unsigned r = (v >> 10) & 31, g = (v >> 5) & 31, b = v & 31;
			dst[x * 3] = (uint8_t)((r << 3) | (r >> 2));
			dst[x * 3 + 1] = (uint8_t)((g << 3) | (g >> 2));
			dst[x * 3 + 2] = (uint8_t)((b << 3) | (b >> 2));
		}
	} else {				/* x R G B */
		for (x = 0; x < width; x++) {
			dst[x * 3] = src[x * 4 + 1];
			dst[x * 3 + 1] = src[x * 4 + 2];
			dst[x * 3 + 2] = src[x * 4 + 3];
		}
	}
}

/* ---- windows and menus ---- */
void hc_read_pstr(const hc_mem *m, uint32_t a, char *out, int max)
{
	int n, i;
	out[0] = 0;
	if (!m->valid(m->ctx, a, 1))
		return;
	n = (int)m->r8(m->ctx, a);
	if (n > max - 1)
		n = max - 1;
	if (!m->valid(m->ctx, a, (uint32_t)n + 1))
		return;
	for (i = 0; i < n; i++) {
		unsigned c = m->r8(m->ctx, a + 1 + i);
		out[i] = (char)(c < 32 ? '?' : c);	/* no tabs or line ends in replies */
	}
	out[n] = 0;
}

static uint32_t hc_deref(const hc_mem *m, uint32_t handle, uint32_t len)
{
	uint32_t p;
	if (!handle || (handle & 1) || !m->valid(m->ctx, handle, 4))
		return 0;
	p = m->r32(m->ctx, handle);
	return (p && !(p & 1) && m->valid(m->ctx, p, len)) ? p : 0;
}

static void hc_rect_at(const hc_mem *m, uint32_t a, hc_rect *r)
{
	r->top = (int16_t)m->r16(m->ctx, a);
	r->left = (int16_t)m->r16(m->ctx, a + 2);
	r->bottom = (int16_t)m->r16(m->ctx, a + 4);
	r->right = (int16_t)m->r16(m->ctx, a + 6);
}

static void hc_read_windows(const hc_mem *m, hc_ui *ui)
{
	uint32_t w = m->r32(m->ctx, 0x9d6);		/* WindowList */
	while (w && !(w & 1) && ui->nwin < HC_MAXWIN && m->valid(m->ctx, w, 156)) {
		hc_window *win = &ui->win[ui->nwin];
		uint32_t cont, title, ctl;
		int guard;
		memset(win, 0, sizeof(*win));
		win->kind = (int16_t)m->r16(m->ctx, w + 108);
		win->visible = m->r8(m->ctx, w + 110) != 0;
		win->active = m->r8(m->ctx, w + 111) != 0;
		cont = hc_deref(m, m->r32(m->ctx, w + 118), 10);	/* contRgn: global coordinates */
		if (cont)
			hc_rect_at(m, cont + 2, &win->r);
		title = hc_deref(m, m->r32(m->ctx, w + 134), 1);
		if (title)
			hc_read_pstr(m, title, win->title, sizeof(win->title));
		ctl = m->r32(m->ctx, w + 140);			/* controlList */
		for (guard = 0; ctl && guard < 64 && ui->nctl < HC_MAXCTL; guard++) {
			uint32_t c = hc_deref(m, ctl, 41);
			hc_control *k;
			hc_rect r;
			int hilite;
			if (!c)
				break;
			k = &ui->ctl[ui->nctl++];
			memset(k, 0, sizeof(*k));
			k->window = ui->nwin;
			hc_rect_at(m, c + 8, &r);		/* contrlRect: window coordinates */
			k->r.top = (int16_t)(r.top + win->r.top);
			k->r.left = (int16_t)(r.left + win->r.left);
			k->r.bottom = (int16_t)(r.bottom + win->r.top);
			k->r.right = (int16_t)(r.right + win->r.left);
			k->visible = m->r8(m->ctx, c + 16) != 0 && win->visible;
			hilite = (int)m->r8(m->ctx, c + 17);
			k->enabled = hilite != 255 && hilite != 254;
			k->value = (int16_t)m->r16(m->ctx, c + 18);
		k->min = (int16_t)m->r16(m->ctx, c + 20);
		k->max = (int16_t)m->r16(m->ctx, c + 22);
			hc_read_pstr(m, c + 40, k->title, sizeof(k->title));
			ctl = m->r32(m->ctx, c);
		}
		ui->nwin++;
		w = m->r32(m->ctx, w + 144);			/* nextWindow */
	}
}

static void hc_read_menus(const hc_mem *m, hc_ui *ui)
{
	uint32_t list = hc_deref(m, m->r32(m->ctx, 0xa1c), 6);	/* MenuList */
	uint32_t last, off;
	if (!list)
		return;
	last = m->r16(m->ctx, list);				/* offset of the last menu */
	if (last > 6 * 64 || !m->valid(m->ctx, list, last + 6))
		return;
	for (off = 6; off <= last && ui->nmenu < HC_MAXMENU; off += 6) {
		uint32_t menu = hc_deref(m, m->r32(m->ctx, list + off), 16);
		uint32_t flags, p;
		hc_menu *mn;
		int item;
		if (!menu)
			continue;
		mn = &ui->menu[ui->nmenu];
		memset(mn, 0, sizeof(*mn));
		mn->id = (int16_t)m->r16(m->ctx, menu);
		mn->left = (int16_t)m->r16(m->ctx, list + off + 4);
		flags = m->r32(m->ctx, menu + 10);
		mn->enabled = (int)(flags & 1);
		hc_read_pstr(m, menu + 14, mn->title, sizeof(mn->title));
		mn->first = ui->nitem;
		p = menu + 15 + m->r8(m->ctx, menu + 14);
		for (item = 1; item < 128 && ui->nitem < HC_MAXITEM && m->valid(m->ctx, p, 1); item++) {
			uint32_t len = m->r8(m->ctx, p);
			hc_item *it;
			if (!len || !m->valid(m->ctx, p, len + 5))
				break;
			it = &ui->items[ui->nitem++];
			memset(it, 0, sizeof(*it));
			hc_read_pstr(m, p, it->text, sizeof(it->text));
			it->menu = ui->nmenu;
			it->item = item;
			it->enabled = mn->enabled && (item > 31 || ((flags >> item) & 1)) && it->text[0] != '-';
			it->key = (int)m->r8(m->ctx, p + len + 2);
			it->mark = (int)m->r8(m->ctx, p + len + 3);
			mn->count++;
			p += len + 5;
		}
		ui->nmenu++;
	}
}

void hc_ui_read(const hc_mem *m, hc_ui *ui)
{
	memset(ui, 0, sizeof(*ui));
	hc_read_pstr(m, 0x910, ui->app, sizeof(ui->app));	/* CurApName */
	hc_read_windows(m, ui);
	hc_read_menus(m, ui);
}

int hc_ui_find_control(const hc_ui *ui, const char *window, const char *control)
{
	int pass, i;
	for (pass = 0; pass < 2; pass++)
		for (i = 0; i < ui->nctl; i++) {
			const hc_control *k = &ui->ctl[i];
			const char *wt = ui->win[k->window].title;
			if (!k->visible || (window[0] && !hc_contains(wt, window)))
				continue;
			if (pass ? hc_contains(k->title, control) : hc_same(k->title, control))
				return i;
		}
	return -1;
}

int hc_ui_find_menu(const hc_ui *ui, const char *menu)
{
	int i;
	if (hc_same(menu, "apple"))
		menu = "\x14";
	for (i = 0; i < ui->nmenu; i++)
		if (hc_same(ui->menu[i].title, menu) || (menu[0] == 0x14 && ui->menu[i].title[0] == '?'))
			return i;
	for (i = 0; i < ui->nmenu; i++)
		if (menu[0] && hc_contains(ui->menu[i].title, menu))
			return i;
	return -1;
}

int hc_ui_find_item(const hc_ui *ui, int menu, const char *item)
{
	int pass, i;
	for (pass = 0; pass < 2; pass++)
		for (i = ui->menu[menu].first; i < ui->menu[menu].first + ui->menu[menu].count; i++)
			if (pass ? hc_contains(ui->items[i].text, item) : hc_same(ui->items[i].text, item))
				return i;
	return -1;
}

size_t hc_ui_format(const hc_ui *ui, char *out, size_t max)
{
	char line[200];
	size_t used = 0;
	int i;
#define HC_EMIT do { size_t n = strlen(line); if (used + n < max) { memcpy(out + used, line, n); used += n; } } while (0)
	if (!max)
		return 0;
	sprintf(line, "APP\t%s\n", ui->app);
	HC_EMIT;
	for (i = 0; i < ui->nwin; i++) {
		const hc_window *w = &ui->win[i];
		sprintf(line, "W\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%s\n", (long)i, (long)w->r.left, (long)w->r.top, (long)w->r.right,
			(long)w->r.bottom, (long)w->visible, (long)w->active, (long)w->kind, w->title);
		HC_EMIT;
	}
	for (i = 0; i < ui->nctl; i++) {
		const hc_control *k = &ui->ctl[i];
		sprintf(line, "C\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%ld\t%s\n", (long)k->window, (long)k->r.left, (long)k->r.top, (long)k->r.right,
			(long)k->r.bottom, (long)k->visible, (long)k->enabled, (long)k->value, k->title);
		HC_EMIT;
	}
	for (i = 0; i < ui->nmenu; i++) {
		const hc_menu *m = &ui->menu[i];
		sprintf(line, "M\t%ld\t%ld\t%ld\t%ld\t%s\n", (long)i, (long)m->id, (long)m->left, (long)m->enabled, m->title);
		HC_EMIT;
	}
	for (i = 0; i < ui->nitem; i++) {
		const hc_item *it = &ui->items[i];
		char key[2];
		key[0] = (char)(it->key > 32 ? it->key : '-');
		key[1] = 0;
		sprintf(line, "I\t%ld\t%ld\t%ld\t%s\t%s\n", (long)it->menu, (long)it->item, (long)it->enabled, key, it->text);
		HC_EMIT;
	}
#undef HC_EMIT
	out[used] = 0;
	return used;
}

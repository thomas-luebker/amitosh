/*
 *  Host test for src/basilisk/AmigaOS/hostctl.cpp (remote control: command lines, keys,
 *  PNG writer, reading the Mac's windows and menus).
 *      cc -Wall -o /tmp/hostctl_test tests/hostctl_test.c && /tmp/hostctl_test [out.png]
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/basilisk/AmigaOS/hostctl.cpp"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define STREQ(a, b) do { checks++; if (strcmp((a), (b))) { fails++; printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); } } while (0)

/* ---- a PNG sink ---- */
static unsigned char png[200000];
static size_t png_len;
static int sink(void *ctx, const void *d, size_t n)
{
	size_t limit = ctx ? *(size_t *)ctx : sizeof(png);
	if (png_len + n > limit)
		return 0;
	memcpy(png + png_len, d, n);
	png_len += n;
	return 1;
}
static uint32_t be32(const unsigned char *p) { return ((uint32_t)p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]; }

/* walk the chunks, check CRCs, unpack the stored blocks, check Adler-32 */
static size_t unpng(unsigned char *out)
{
	size_t at = 8, got = 0;
	while (at < png_len) {
		uint32_t len = be32(png + at);
		CHECK((hc_crc(0xffffffffUL, png + at + 4, len + 4) ^ 0xffffffffUL) == be32(png + at + 8 + len));
		if (!memcmp(png + at + 4, "IDAT", 4)) {
			const unsigned char *z = png + at + 8 + 2;
			uint32_t a = 1, b = 0;
			size_t i;
			int last = 0;
			while (!last) {
				unsigned n = z[1] | (z[2] << 8);
				last = z[0] & 1;
				CHECK((unsigned)(z[3] | (z[4] << 8)) == (~n & 0xffff));
				memcpy(out + got, z + 5, n);
				got += n;
				z += 5 + n;
			}
			for (i = 0; i < got; i++) {
				a = (a + out[i]) % 65521;
				b = (b + a) % 65521;
			}
			CHECK(be32(z) == ((b << 16) | a));
			CHECK(z + 4 == png + at + 8 + len);
		}
		at += 12 + len;
	}
	CHECK(at == png_len);
	return got;
}

/* ---- a fake Mac memory ---- */
static unsigned char mem[0x8000];
static uint32_t f8(void *c, uint32_t a) { (void)c; return mem[a]; }
static uint32_t f16(void *c, uint32_t a) { (void)c; return (mem[a] << 8) | mem[a + 1]; }
static uint32_t f32(void *c, uint32_t a) { (void)c; return be32(mem + a); }
static int fvalid(void *c, uint32_t a, uint32_t n) { (void)c; return a < sizeof(mem) && n <= sizeof(mem) - a; }
static void p16(uint32_t a, unsigned v) { mem[a] = v >> 8; mem[a + 1] = v; }
static void p32(uint32_t a, uint32_t v) { p16(a, v >> 16); p16(a + 2, v & 0xffff); }
static void pstr(uint32_t a, const char *s) { mem[a] = (unsigned char)strlen(s); memcpy(mem + a + 1, s, strlen(s)); }
static void rect(uint32_t a, int t, int l, int b, int r) { p16(a, t); p16(a + 2, l); p16(a + 4, b); p16(a + 6, r); }
static uint32_t item(uint32_t p, const char *text, int key)
{
	pstr(p, text);
	p += 1 + strlen(text);
	mem[p] = 0; mem[p + 1] = key; mem[p + 2] = 0; mem[p + 3] = 0;
	return p + 4;
}

static void build_mac(void)
{
	uint32_t p;
	pstr(0x910, "Finder");
	p32(0x9d6, 0x3000);				/* WindowList */
	p16(0x3000 + 108, 8);
	mem[0x3000 + 110] = 1; mem[0x3000 + 111] = 1;
	p32(0x3000 + 118, 0x2100); p32(0x2100, 0x3200); rect(0x3202, 40, 10, 240, 310);	/* contRgn */
	p32(0x3000 + 134, 0x2104); p32(0x2104, 0x3300); pstr(0x3300, "Save changes?");
	p32(0x3000 + 140, 0x2108); p32(0x2108, 0x3400);		/* control */
	rect(0x3408, 100, 20, 120, 80); mem[0x3410] = 255; pstr(0x3428, "Don't Save");
	p32(0x3400, 0x210c); p32(0x210c, 0x3500);
	rect(0x3508, 100, 200, 120, 260); mem[0x3510] = 255; mem[0x3511] = 255; pstr(0x3528, "Save");
	p32(0x3000 + 144, 0x3001);			/* odd next pointer: must stop */

	p32(0xa1c, 0x2110); p32(0x2110, 0x4000);	/* MenuList */
	p16(0x4000, 12);				/* two menus */
	p32(0x4006, 0x2114); p16(0x400a, 10);
	p32(0x400c, 0x2118); p16(0x4010, 38);
	p32(0x2114, 0x4100); p16(0x4100, 1); p32(0x410a, 0xffffffffUL); pstr(0x410e, "\x14");
	p = item(0x4110, "About This Computer", 0);
	mem[p] = 0;
	p32(0x2118, 0x4200); p16(0x4200, 129); p32(0x420a, 0xfffffffbUL); pstr(0x420e, "File");
	p = item(0x4213, "New Folder", 'N');
	p = item(p, "Open", 'O');			/* item 2: disabled by the flags */
	p = item(p, "-", 0);
	p = item(p, "Get Info", 0);
	mem[p] = 0;
}

int main(int argc, char **argv)
{
	hc_cmd c;
	uint8_t mods[4], key;
	int shift;
	long v;

	CHECK(hc_parse("12 shot RAM:a.png", &c) == 0 && c.id == 12 && c.argc == 1);
	STREQ(c.verb, "SHOT"); STREQ(c.argv[0], "RAM:a.png");
	CHECK(hc_parse("  3 GET \"Macintosh HD:My File\"  \"Work:x y\"\r\n", &c) == 0 && c.argc == 2);
	STREQ(c.argv[0], "Macintosh HD:My File"); STREQ(c.argv[1], "Work:x y");
	CHECK(hc_parse("4 TEXT \"\"", &c) == 0 && c.argc == 1 && !c.argv[0][0]);
	CHECK(hc_parse("SHOT x", &c) == -1);
	CHECK(hc_parse("", &c) == -1);
	CHECK(hc_parse("5", &c) == -2 && c.id == 5);
	CHECK(hc_parse("5 LS \"open", &c) == -2);
	CHECK(hc_parse("5 X 1 2 3 4 5 6 7 8 9", &c) == -2);
	{
		char big[1200] = "5 TEXT ";
		memset(big + 7, 'a', 1000);
		big[1007] = 0;
		CHECK(hc_parse(big, &c) == -2);
	}
	CHECK(hc_number("-15", &v) && v == -15);
	CHECK(!hc_number("1x", &v) && !hc_number("", &v));
	CHECK(hc_mac_verb("PS") == 0 && hc_mac_verb("COPY") == 2 && hc_mac_verb("SHOT") == -1);

	CHECK(hc_char_key('a', &shift) == 0 && !shift);
	CHECK(hc_char_key('Q', &shift) == 12 && shift);
	CHECK(hc_char_key('5', &shift) == 23 && !shift);
	CHECK(hc_char_key('?', &shift) == 44 && shift);
	CHECK(hc_char_key('`', &shift) == 50 && hc_char_key('"', &shift) == 39);
	CHECK(hc_char_key(' ', &shift) == 0x31 && hc_char_key('\n', &shift) == 0x24);
	CHECK(hc_char_key(0xe4, &shift) == -1 && hc_char_key(0, &shift) == -1);
	CHECK(hc_key_combo("cmd+q", mods, &key) == 1 && mods[0] == HC_MOD_CMD && key == 12);
	CHECK(hc_key_combo("Cmd+Shift+3", mods, &key) == 2 && key == 20);
	CHECK(hc_key_combo("return", mods, &key) == 0 && key == 0x24);
	CHECK(hc_key_combo("up", mods, &key) == 0 && key == 0x3e);
	CHECK(hc_key_combo("shift", mods, &key) == 0 && key == HC_MOD_SHIFT);
	CHECK(hc_key_combo("cmd++", mods, &key) == 1);
	CHECK(hc_key_combo("a+b", mods, &key) == -1 && hc_key_combo("nokey", mods, &key) == -1);

	/* PNG: indexed 8 bit, and RGB */
	{
		static unsigned char raw[100000];
		unsigned char pal[6] = {255, 255, 255, 0, 0, 0}, row[30], out[30];
		unsigned char bits[2] = {0xa5, 0x01};
		hc_png p;
		size_t limit = 40;
		hc_convert_row(bits, out, 16, 0);
		CHECK(out[0] == 1 && out[1] == 0 && out[2] == 1 && out[15] == 1);
		hc_convert_row(bits, out, 4, 2);
		CHECK(out[0] == 10 && out[1] == 5 && out[2] == 0 && out[3] == 1);
		{
			unsigned char p16bit[2] = {0x7c, 0x00}, x[4] = {9, 1, 2, 3};
			hc_convert_row(p16bit, out, 1, 4);
			CHECK(out[0] == 255 && out[1] == 0 && out[2] == 0);
			hc_convert_row(x, out, 1, 5);
			CHECK(out[0] == 1 && out[1] == 2 && out[2] == 3);
		}
		png_len = 0;
		CHECK(hc_png_begin(&p, sink, NULL, 10, 3, pal, 2));
		memset(row, 0, 10);
		CHECK(hc_png_row(&p, row));
		memset(row, 1, 10);
		CHECK(hc_png_row(&p, row));
		CHECK(!hc_png_end(&p));			/* a row is missing */
		CHECK(hc_png_row(&p, row));
		CHECK(!hc_png_row(&p, row));
		CHECK(hc_png_end(&p));
		CHECK(be32(png + 16) == 10 && be32(png + 20) == 3 && png[25] == 3);
		CHECK(unpng(raw) == 33 && raw[0] == 0 && raw[12] == 1);
		if (argc > 1) {
			FILE *f = fopen(argv[1], "wb");
			fwrite(png, 1, png_len, f);
			fclose(f);
		}
		png_len = 0;
		CHECK(hc_png_begin(&p, sink, NULL, 5, 2, NULL, 0));
		memset(row, 200, 15);
		CHECK(hc_png_row(&p, row) && hc_png_row(&p, row) && hc_png_end(&p));
		CHECK(png[25] == 2 && unpng(raw) == 32);
		png_len = 0;				/* disk full */
		CHECK(!hc_png_begin(&p, sink, &limit, 10, 3, pal, 2) || !hc_png_row(&p, row));
		CHECK(!hc_png_begin(&p, sink, NULL, 0, 3, NULL, 0));
	}

	/* windows, controls, menus */
	{
		hc_mem m = {f8, f16, f32, fvalid, NULL};
		static hc_ui ui;
		static char out[4000];
		int k, mn;
		build_mac();
		hc_ui_read(&m, &ui);
		STREQ(ui.app, "Finder");
		CHECK(ui.nwin == 1 && ui.nctl == 2 && ui.nmenu == 2 && ui.nitem == 5);
		STREQ(ui.win[0].title, "Save changes?");
		CHECK(ui.win[0].r.top == 40 && ui.win[0].r.right == 310 && ui.win[0].active);
		k = hc_ui_find_control(&ui, "save", "save");	/* exact title wins over "Don't Save" */
		CHECK(k == 1 && !ui.ctl[k].enabled);
		k = hc_ui_find_control(&ui, "", "don't");
		CHECK(k == 0 && ui.ctl[0].enabled && ui.ctl[0].r.left == 30 && ui.ctl[0].r.top == 140);
		CHECK(hc_ui_find_control(&ui, "other window", "Save") == -1);
		CHECK(hc_ui_find_menu(&ui, "apple") == 0);
		mn = hc_ui_find_menu(&ui, "file");
		CHECK(mn == 1 && ui.menu[1].id == 129 && ui.menu[1].left == 38);
		k = hc_ui_find_item(&ui, mn, "new folder");
		CHECK(k >= 0 && ui.items[k].key == 'N' && ui.items[k].item == 1 && ui.items[k].enabled);
		k = hc_ui_find_item(&ui, mn, "Open");
		CHECK(k >= 0 && !ui.items[k].enabled);
		k = hc_ui_find_item(&ui, mn, "info");
		CHECK(k >= 0 && ui.items[k].item == 4 && ui.items[k].enabled);
		CHECK(hc_ui_find_item(&ui, mn, "Quit") == -1);
		hc_ui_format(&ui, out, sizeof(out));
		CHECK(strstr(out, "APP\tFinder\n") == out);
		CHECK(strstr(out, "W\t0\t10\t40\t310\t240\t1\t1\t8\tSave changes?\n") != NULL);
		CHECK(strstr(out, "I\t1\t1\t1\tN\tNew Folder\n") != NULL);
		hc_ui_format(&ui, out, 20);
		CHECK(strlen(out) < 20);
		/* garbage pointers are not followed */
		memset(mem, 0xff, sizeof(mem));
		hc_ui_read(&m, &ui);
		CHECK(ui.nwin == 0 && ui.nmenu == 0);
		memset(mem, 0, sizeof(mem));
		p32(0x9d6, 0x3000);			/* a window list that loops */
		p32(0x3000 + 144, 0x3000);
		hc_ui_read(&m, &ui);
		CHECK(ui.nwin == HC_MAXWIN);
	}

	printf("%d checks, %d failed\n", checks, fails);
	return fails != 0;
}

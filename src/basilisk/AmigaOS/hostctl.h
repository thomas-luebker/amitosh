/*
 *  hostctl.h - pure parts of the remote control channel (docs/MACAGENT.md,
 *  "Remote control"): command lines, key names, PNG writing, reading the Mac's
 *  window and menu structures. No AmigaOS, no direct Mac memory access, so
 *  tests/hostctl_test.c runs it with the host compiler (C subset only).
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#ifndef HOSTCTL_H
#define HOSTCTL_H

#include <stdint.h>
#include <stddef.h>

/* ---- command lines:  <id> <VERB> [args]  ---- */
#define HC_MAXARG 8
#define HC_LINE 600

typedef struct {
	uint32_t id;
	char verb[16];			/* upper case */
	int argc;
	const char *argv[HC_MAXARG];
	char store[HC_LINE];
} hc_cmd;

/* 0 = parsed, -1 = no usable id, -2 = bad line (id is valid, so it can be answered) */
int hc_parse(const char *line, hc_cmd *c);
int hc_number(const char *s, long *out);		/* 1 = a whole decimal number */
int hc_same(const char *a, const char *b);		/* case-insensitive equality (ASCII) */
/* Is the verb one the Mac application (AmitoshAgent) executes? Returns the number of
   arguments it needs, or -1 */
int hc_mac_verb(const char *verb);

/* ---- keys: raw ADB key codes, as ADBKeyDown() wants them ---- */
#define HC_MOD_SHIFT 0x38
#define HC_MOD_CMD 0x37
#define HC_MOD_OPT 0x3a
#define HC_MOD_CTRL 0x36

/* "cmd+shift+q", "return", "f1" -> modifiers[0..3] and the key. Returns the number of
   modifiers, or -1 for an unknown name */
int hc_key_combo(const char *combo, uint8_t mods[4], uint8_t *key);
/* US layout: the key for a character, *shift set when Shift is needed. -1 = none */
int hc_char_key(unsigned char c, int *shift);

/* ---- PNG (stored deflate blocks: no compression, no memory beyond one row) ---- */
typedef int (*hc_write_fn)(void *ctx, const void *data, size_t len);	/* 0 = failed */

typedef struct {
	hc_write_fn write;
	void *ctx;
	uint32_t crc, a1, a2;
	uint32_t height, row_bytes, rows;
	int failed;
} hc_png;

/* palette != NULL: indexed 8 bit with ncolors entries; else RGB 24 bit.
   row_bytes = width (indexed) or width * 3 */
int hc_png_begin(hc_png *p, hc_write_fn write, void *ctx, uint32_t width, uint32_t height,
	const uint8_t *palette, int ncolors);
int hc_png_row(hc_png *p, const uint8_t *row);
int hc_png_end(hc_png *p);
/* One Mac frame buffer row to PNG bytes. depth: video_depth code 0..5 (0..3 indexed) */
void hc_convert_row(const uint8_t *src, uint8_t *dst, uint32_t width, int depth);

/* ---- the Mac's windows and menus, read from memory ---- */
typedef struct {
	uint32_t (*r8)(void *ctx, uint32_t a);
	uint32_t (*r16)(void *ctx, uint32_t a);
	uint32_t (*r32)(void *ctx, uint32_t a);
	int (*valid)(void *ctx, uint32_t a, uint32_t len);	/* may [a, a+len) be read? */
	void *ctx;
} hc_mem;

#define HC_NAME 64
#define HC_MAXWIN 24
#define HC_MAXCTL 96
#define HC_MAXMENU 16
#define HC_MAXITEM 192

typedef struct { int16_t top, left, bottom, right; } hc_rect;
typedef struct { char title[HC_NAME]; hc_rect r; int visible, active, kind; } hc_window;
typedef struct { int window; char title[HC_NAME]; hc_rect r; int visible, enabled, value, min, max; } hc_control;
typedef struct { char title[HC_NAME]; int id, left, enabled, first, count; } hc_menu;
typedef struct { char text[HC_NAME]; int menu, item, enabled, key, mark; } hc_item;

typedef struct {
	char app[32];			/* CurApName: whose context this was read in */
	int nwin, nctl, nmenu, nitem;
	hc_window win[HC_MAXWIN];
	hc_control ctl[HC_MAXCTL];
	hc_menu menu[HC_MAXMENU];
	hc_item items[HC_MAXITEM];
} hc_ui;

void hc_read_pstr(const hc_mem *m, uint32_t a, char *out, int max);
void hc_ui_read(const hc_mem *m, hc_ui *ui);
/* Case-insensitive: exact title first, then substring. -1 = none */
int hc_ui_find_control(const hc_ui *ui, const char *window, const char *control);
int hc_ui_find_menu(const hc_ui *ui, const char *menu);
int hc_ui_find_item(const hc_ui *ui, int menu, const char *item);
/* Tab separated W / C / M / I lines. Returns the length (cut at max-1) */
size_t hc_ui_format(const hc_ui *ui, char *out, size_t max);

#endif

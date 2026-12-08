/*
 *  mac.h - the few Mac OS services AmitoshAgent and the Install / Remove actions of
 *  Amitosh Control need, as plain C. macos.c implements them with traps (traps.s);
 *  tests/mac_fake.c implements them in memory for the host tests.
 *  Strings are C strings in Mac Roman, errors are Mac OSErr values (negative).
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 */
#ifndef MAC_H
#define MAC_H

#define E_DISKFULL (-34)
#define E_EOF (-39)
#define E_NOTFOUND (-43)
#define E_WRITEPROT (-44)
#define E_VOLLOCKED (-46)
#define E_BUSY (-47)
#define E_EXISTS (-48)
#define E_PARAM (-50)
#define E_NODIR (-120)

typedef struct {
	short vref;
	long dir;			/* parent directory */
	char name[64];
} mac_spec;

typedef struct {
	int is_dir;
	long dirid;			/* of a directory */
	unsigned long dlen, rlen;
	unsigned long type, creator;
	unsigned char finfo[16];
} mac_info;

typedef struct {
	long psn[2];
	char name[34];
	unsigned long type, sig, size, free;
} mac_proc;

/* path -> spec. 0, or E_NOTFOUND with a usable spec (the parent exists), or another error */
int mx_spec(const char *path, mac_spec *s);
int mx_info(const mac_spec *s, mac_info *i);
int mx_index(short vref, long dir, int index, char name[64], mac_info *i);	/* index from 1 */
int mx_volume(int index, char name[32], short *vref, unsigned long *freekb, unsigned long *totalkb);
int mx_fsid(void);				/* of the volume the last mx_volume() found */
int mx_create(const mac_spec *s);
int mx_mkdir(const mac_spec *s);
int mx_delete(const mac_spec *s);		/* a file or an empty folder */
int mx_rename(const mac_spec *s, const char *newname);
int mx_set_finfo(const mac_spec *s, const unsigned char finfo[16]);
int mx_open(const mac_spec *s, int rsrc, int write);	/* > 0 = reference number */
long mx_read(int ref, void *buf, long len);		/* bytes, 0 = end of file */
int mx_write(int ref, const void *buf, long len);
int mx_close(int ref);
void mx_flush(short vref);

int mx_proc_next(mac_proc *p);			/* start with psn = {0, 0} */
int mx_proc_front(long psn[2]);
int mx_proc_raise(const long psn[2]);
int mx_quit(const long psn[2]);			/* the quit Apple event */
int mx_launch(const mac_spec *s);
void mx_post_key(int c);
long mx_gestalt(unsigned long selector, long deflt);
int mx_find_folder(unsigned long type, short *vref, long *dir);
int mx_wait(long ticks);			/* sleep, handle events; 1 = asked to quit */
unsigned long mx_ticks(void);
void mx_init(void);				/* an application of our own: once, first */

/* the Amitosh host channel (opcode $7139): never call without mx_host_present() */
long host_call(long fn, long d1, long d2, long d3, long d4, void *a0, void *a1);

/* common.c */
void m_zero(void *p, long n);
void m_copy(void *d, const void *s, long n);
int m_len(const char *s);
int m_same(const char *a, const char *b);	/* case-insensitive (ASCII) */
void m_cat(char *d, const char *s, int max);
void m_cat_num(char *d, long v, int max);
void m_cat_type(char *d, unsigned long type, int max);
int mx_host_present(void);			/* the marker file on one of Amitosh's volumes */
const char *m_errcode(int err);
int m_copy_file(const mac_spec *from, const mac_spec *to);	/* both forks, Finder info */

#endif

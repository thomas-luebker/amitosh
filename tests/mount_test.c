/*
 *  Host test for src/basilisk/AmigaOS/mountcmd.cpp (verbs, records, paths, kind detection).
 *  Build and run on the Mac:
 *      cc -Wall -o /tmp/mount_test tests/mount_test.c && /tmp/mount_test
 *  The .cpp files are included as C on purpose: they are kept a C subset.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/basilisk/AmigaOS/imagefmt.cpp"
#include "../src/basilisk/AmigaOS/mountcmd.cpp"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)
#define STREQ(a, b) do { checks++; if (strcmp((a), (b))) { fails++; printf("FAIL %s:%d: \"%s\" != \"%s\"\n", __FILE__, __LINE__, (a), (b)); } } while (0)

static mnt_cmd C;
static int P(const char *s) { return mnt_parse_cmd(s, &C); }

int main(void)
{
	uint8_t rec[MNT_MEDIA_REC], hdr[512];
	char out[512];
	mnt_ent e[4];

	/* verbs */
	CHECK(P("RUNBENCH") == MV_NONE);
	CHECK(P("") == MV_NONE);
	CHECK(P("QUIT") == MV_NONE);
	CHECK(P("MEDIA") == MV_MEDIA);
	CHECK(P("  media  ") == MV_MEDIA);

	CHECK(P("MOUNT Share:Mac/Disc 4.iso") == MV_MOUNT);
	STREQ(C.path, "Share:Mac/Disc 4.iso"); CHECK(C.kind == MNT_AUTO); CHECK(C.flags == MNT_F_RO);
	CHECK(P("mount Work:a.iso cd") == MV_MOUNT);
	STREQ(C.path, "Work:a.iso"); CHECK(C.kind == MNT_CD); CHECK(C.flags == MNT_F_RO);
	CHECK(P("MOUNT Work:disk image.hfv hd rw") == MV_MOUNT);
	STREQ(C.path, "Work:disk image.hfv"); CHECK(C.kind == MNT_HD); CHECK(C.flags == MNT_F_WRITE);
	CHECK(P("MOUNT Work:x.dsk rw floppy") == MV_MOUNT);
	STREQ(C.path, "Work:x.dsk"); CHECK(C.kind == MNT_FLOPPY); CHECK(C.flags == MNT_F_WRITE);
	CHECK(P("MOUNT \"Net:My Share/x cd.iso\" cd ro") == MV_MOUNT);
	STREQ(C.path, "Net:My Share/x cd.iso"); CHECK(C.kind == MNT_CD);
	CHECK(P("MOUNT \"Net:x.iso\" bogus") == MV_BAD);
	CHECK(P("MOUNT \"Net:x.iso") == MV_BAD);
	CHECK(P("MOUNT") == MV_BAD);
	CHECK(P("MOUNT cd") == MV_MOUNT);		/* a single word is the path even when it looks like an option */
	STREQ(C.path, "cd");
	CHECK(P("MOUNT ro") == MV_MOUNT); STREQ(C.path, "ro");
	CHECK(P("MOUNT   Work:a.iso    ro  ") == MV_MOUNT); STREQ(C.path, "Work:a.iso");

	CHECK(P("EJECT 3") == MV_EJECT); CHECK(C.handle == 3); STREQ(C.path, "");
	CHECK(P("EJECT 3 force") == MV_EJECT); CHECK(C.handle == 3); CHECK(C.flags & MNT_F_FORCE);
	CHECK(P("EJECT Work:a.iso") == MV_EJECT); CHECK(C.handle == 0); STREQ(C.path, "Work:a.iso");
	CHECK(P("EJECT Work:a.iso force") == MV_EJECT); STREQ(C.path, "Work:a.iso"); CHECK(C.flags & MNT_F_FORCE);
	CHECK(P("EJECT") == MV_BAD);
	CHECK(P("EJECT \"7\"") == MV_EJECT); CHECK(C.handle == 0); STREQ(C.path, "7");

	/* names */
	CHECK(mnt_kind_from_name("CD") == MNT_CD); CHECK(mnt_kind_from_name("floppy") == MNT_FLOPPY);
	CHECK(mnt_kind_from_name("hd") == MNT_HD); CHECK(mnt_kind_from_name("auto") == MNT_AUTO);
	CHECK(mnt_kind_from_name("tape") == -1);
	STREQ(mnt_err_name(MNT_E_BUSY), "busy"); STREQ(mnt_kind_name(MNT_CD), "cd");

	/* directory records */
	mnt_pack_dirent(rec, MNT_T_FILE, 0x01020304, "Disc.iso");
	CHECK(rec[0] == MNT_T_FILE); CHECK(rec[1] == 1 && rec[2] == 2 && rec[3] == 3 && rec[4] == 4);
	STREQ((char *)rec + 5, "Disc.iso"); CHECK(rec[35] == 0);
	mnt_pack_dirent(rec, MNT_T_DIR, 0, "0123456789012345678901234567890123456789");
	CHECK(rec[0] == (MNT_T_DIR | MNT_T_TRUNC)); CHECK(strlen((char *)rec + 5) == 30); CHECK(rec[35] == 0);

	memset(e, 0, sizeof(e));
	e[0].type = MNT_T_FILE; strcpy(e[0].name, "b.iso");
	e[1].type = MNT_T_DIR; strcpy(e[1].name, "Zeta");
	e[2].type = MNT_T_FILE; strcpy(e[2].name, "A.iso");
	e[3].type = MNT_T_DIR; strcpy(e[3].name, "alpha");
	mnt_sort(e, 4);
	STREQ(e[0].name, "alpha"); STREQ(e[1].name, "Zeta"); STREQ(e[2].name, "A.iso"); STREQ(e[3].name, "b.iso");

	/* likely disk images come before the other files */
	CHECK(mnt_is_image("System 7.5.3.ISO", 0)); CHECK(mnt_is_image("Disk.img", 0));
	CHECK(mnt_is_image("MacOS8.hfv", 0)); CHECK(mnt_is_image("Tools.dsk", 0));
	CHECK(mnt_is_image("noext", 1474560)); CHECK(mnt_is_image("x.dc42", 3));
	CHECK(!mnt_is_image("ReadMe.txt", 1000)); CHECK(!mnt_is_image("Amitosh", 200000));
	CHECK(!mnt_is_image("", 0));
	memset(e, 0, sizeof(e));
	e[0].type = MNT_T_FILE; strcpy(e[0].name, "a.txt");
	e[1].type = MNT_T_FILE | MNT_T_IMAGE; strcpy(e[1].name, "z.iso");
	e[2].type = MNT_T_DIR; strcpy(e[2].name, "m");
	e[3].type = MNT_T_FILE | MNT_T_IMAGE; strcpy(e[3].name, "B.img");
	mnt_sort(e, 4);
	STREQ(e[0].name, "m"); STREQ(e[1].name, "B.img"); STREQ(e[2].name, "z.iso"); STREQ(e[3].name, "a.txt");
	mnt_pack_dirent(rec, MNT_T_FILE | MNT_T_IMAGE, 5, "z.iso");
	CHECK((rec[0] & 3) == MNT_T_FILE && (rec[0] & MNT_T_IMAGE));

	/* media records */
	mnt_pack_media(rec, 3, MNT_CD, 1, MNT_S_MOUNTED, 9, -5, "Share:Mac/Disc 4.iso", "Mac Software");
	CHECK(rec[0] == 3 && rec[1] == MNT_CD && rec[2] == 1 && rec[3] == MNT_S_MOUNTED);
	CHECK(rec[4] == 0 && rec[5] == 9 && rec[6] == 0xff && rec[7] == 0xfb);
	STREQ((char *)rec + 8, "Share:Mac/Disc 4.iso"); STREQ((char *)rec + 136, "Mac Software");
	{
		char longp[300];
		memset(longp, 'a', 299); longp[299] = 0; longp[298] = 'Z';
		mnt_pack_media(rec, 1, MNT_HD, 0, 0, 0, 0, longp, "");
		CHECK(strlen((char *)rec + 8) == 127); CHECK(rec[8 + 126] == 'Z');
	}

	/* paths */
	CHECK(mnt_path_join("", "Work:", out, sizeof(out)) > 0); STREQ(out, "Work:");
	mnt_path_join("Work:", "x", out, sizeof(out)); STREQ(out, "Work:x");
	mnt_path_join("Work:a", "x y", out, sizeof(out)); STREQ(out, "Work:a/x y");
	mnt_path_join("Work:a/", "x", out, sizeof(out)); STREQ(out, "Work:a/x");
	CHECK(mnt_path_join("Work:aaaa", "bbbbbbbb", out, 10) < 0);
	mnt_path_parent("Work:a/b", out, sizeof(out)); STREQ(out, "Work:a");
	mnt_path_parent("Work:a", out, sizeof(out)); STREQ(out, "Work:");
	mnt_path_parent("Work:", out, sizeof(out)); STREQ(out, "");
	mnt_path_parent("", out, sizeof(out)); STREQ(out, "");
	mnt_path_parent("Work:a/b/", out, sizeof(out)); STREQ(out, "Work:a");

	/* kind detection */
	memset(hdr, 0, sizeof(hdr));
	CHECK(mnt_pick_kind("Net:x.iso", 650 * 1024 * 1024, hdr, 512) == MNT_CD);
	CHECK(mnt_pick_kind("Net:x.CUE", 300, hdr, 300) == MNT_CD);
	CHECK(mnt_pick_kind("Net:x.toast", 1000, hdr, 512) == MNT_CD);
	CHECK(mnt_pick_kind("Net:x.bin", 12345, hdr, 512) == MNT_CD);
	CHECK(mnt_pick_kind("Net:x.dsk", 1474560, hdr, 512) == MNT_FLOPPY);
	CHECK(mnt_pick_kind("Net:x.img", 819200, hdr, 512) == MNT_FLOPPY);
	CHECK(mnt_pick_kind("Net:x.image", 409600, hdr, 512) == MNT_FLOPPY);
	CHECK(mnt_pick_kind("Net:x.dc42", 838484, hdr, 512) == MNT_FLOPPY);
	CHECK(mnt_pick_kind("Net:x.hfv", 20 * 1024 * 1024, hdr, 512) == MNT_HD);
	CHECK(mnt_pick_kind("Net:Mac OS 8.1", 100 * 1000 * 1000 + 512, hdr, 512) == MNT_HD);
	CHECK(mnt_pick_kind("Net:x.img", 2048 * 100000, hdr, 512) == MNT_HD);	/* 2048-multiple, no CD extension, no partition map */
	CHECK(mnt_effective_ro(MNT_CD, MNT_F_WRITE) == 1);
	CHECK(mnt_effective_ro(MNT_HD, MNT_F_RO) == 1);
	CHECK(mnt_effective_ro(MNT_HD, 0) == 1);
	CHECK(mnt_effective_ro(MNT_HD, MNT_F_WRITE) == 0);
	CHECK(mnt_effective_ro(MNT_FLOPPY, MNT_F_WRITE | MNT_F_RO) == 1);

	/* drag and drop: mount or copy */
	{
		static uint8_t h[4096];
		char nm[64];
		memset(h, 0, sizeof(h));
		CHECK(drop_classify("Work:x.iso", 650 * 1024 * 1024, h, sizeof(h)) == DROP_MOUNT);
		CHECK(drop_classify("Work:x.TOAST", 1000, h, sizeof(h)) == DROP_MOUNT);
		CHECK(drop_classify("Work:x.cue", 300, h, 300) == DROP_MOUNT);
		CHECK(drop_classify("Work:x.hfv", 20 << 20, h, sizeof(h)) == DROP_MOUNT);
		CHECK(drop_classify("Work:x.dc42", 838484, h, sizeof(h)) == DROP_MOUNT);
		/* no signature: copied, whatever the name or size says */
		CHECK(drop_classify("Work:x.img", 819200, h, sizeof(h)) == DROP_COPY);
		CHECK(drop_classify("Work:x.dsk", 1474560, h, sizeof(h)) == DROP_COPY);
		CHECK(drop_classify("Work:Game.hdf", 100 << 20, h, sizeof(h)) == DROP_COPY);	/* Amiga hard file */
		CHECK(drop_classify("Work:Read Me", 819200, h, sizeof(h)) == DROP_COPY);
		CHECK(drop_classify("Work:Tool.bin", 12345, h, sizeof(h)) == DROP_COPY);		/* MacBinary */
		CHECK(drop_classify("Work:x.smi", 1474560, h, sizeof(h)) == DROP_COPY);
		CHECK(drop_classify("Work:x.img", 819200, h, 100) == DROP_COPY);			/* short header */
		/* HFS volume header at 1024 */
		h[1024] = 'B'; h[1025] = 'D';
		CHECK(drop_classify("Work:x.img", 819200, h, sizeof(h)) == DROP_MOUNT);
		CHECK(drop_classify("Work:Disk 1", 819200, h, sizeof(h)) == DROP_MOUNT);
		CHECK(drop_classify("Work:x.img", 819200, h, 1025) == DROP_COPY);
		h[1024] = 'H'; h[1025] = '+';
		CHECK(drop_classify("Work:big.hda", 500 << 20, h, sizeof(h)) == DROP_MOUNT);
		h[1024] = 0xd2; h[1025] = 0xd7;
		CHECK(drop_classify("Work:mfs.dsk", 409600, h, sizeof(h)) == DROP_MOUNT);
		h[1024] = h[1025] = 0;
		/* Apple partition map */
		h[0] = 'E'; h[1] = 'R'; h[2] = 2; h[3] = 0;
		CHECK(drop_classify("Work:mac.hdf", 100 << 20, h, sizeof(h)) == DROP_MOUNT);
		CHECK(drop_classify("Work:mac", 100 << 20, h, sizeof(h)) == DROP_MOUNT);
		h[2] = 3;		/* not a block size */
		CHECK(drop_classify("Work:mac", 100 << 20, h, sizeof(h)) == DROP_COPY);
		memset(h, 0, 16);
		/* raw CD sectors in a .bin */
		memset(h + 1, 0xff, 10); h[15] = 1;
		CHECK(drop_classify("Work:cd.bin", 2352 * 1000, h, sizeof(h)) == DROP_MOUNT);
		CHECK(drop_classify("Work:cd.bin", 2352 * 1000 + 1, h, sizeof(h)) == DROP_COPY);
		memset(h, 0, 16);

		CHECK(drop_tree_verdict(0, 0, 0) == DROP_OK);
		CHECK(drop_tree_verdict(DROP_MAX_FILES, DROP_MAX_BYTES, DROP_MAX_DEPTH) == DROP_OK);
		CHECK(drop_tree_verdict(DROP_MAX_FILES + 1, 0, 0) == DROP_TOO_MANY);
		CHECK(drop_tree_verdict(1, DROP_MAX_BYTES + 1, 0) == DROP_TOO_BIG);
		CHECK(drop_tree_verdict(1, 1, DROP_MAX_DEPTH + 1) == DROP_TOO_DEEP);
		STREQ(drop_verdict_text(DROP_TOO_BIG), "more than 64 MB");
		STREQ(drop_verdict_text(DROP_OK), "");

		drop_name("Work:Docs/Read Me.txt", 1, nm, sizeof(nm)); STREQ(nm, "Read Me.txt");
		drop_name("Work:Docs/Read Me.txt", 2, nm, sizeof(nm)); STREQ(nm, "Read Me 2.txt");
		drop_name("Read Me", 12, nm, sizeof(nm)); STREQ(nm, "Read Me 12");
		drop_name("Work:Docs/", 1, nm, sizeof(nm)); STREQ(nm, "Docs");
		drop_name("Work:", 1, nm, sizeof(nm)); STREQ(nm, "Work");
		drop_name("RAM:.hidden", 1, nm, sizeof(nm)); STREQ(nm, "_hidden");
		drop_name("RAM:x.", 1, nm, sizeof(nm)); STREQ(nm, "x.");
		drop_name("RAM:A very long file name that goes on and on.lha", 1, nm, sizeof(nm));
		STREQ(nm, "A very long file name that .lha"); CHECK(strlen(nm) == DROP_NAME_MAX);
		drop_name("RAM:A very long file name that goes on and on.lha", 3, nm, sizeof(nm));
		STREQ(nm, "A very long file name tha 3.lha"); CHECK(strlen(nm) == DROP_NAME_MAX);
		drop_name("RAM:A very long file name without any extension at all", 1, nm, sizeof(nm));
		CHECK(strlen(nm) == DROP_NAME_MAX);
		drop_name("RAM:file.averyverylongextension", 1, nm, sizeof(nm));
		STREQ(nm, "file.averyverylongextension");
		drop_name("RAM:Some.txt", 2, nm, 6); STREQ(nm, "Som 2");
	}

	/* RESULT lines */
	mnt_fmt_mount_ok(out, sizeof(out), 3, MNT_CD, 1, 9, "Net:x.iso");
	STREQ(out, "RESULT MOUNT ok handle=3 kind=cd ro=1 mac=drive 9 path=Net:x.iso");
	mnt_fmt_mount_ok(out, sizeof(out), 4, MNT_HD, 0, 0, "Net:x.hfv");
	STREQ(out, "RESULT MOUNT ok handle=4 kind=hd ro=0 mac=pending path=Net:x.hfv");
	mnt_fmt_error(out, sizeof(out), "MOUNT", MNT_E_BUSY, "", "");
	STREQ(out, "RESULT MOUNT error busy");
	mnt_fmt_error(out, sizeof(out), "EJECT", MNT_E_MAC, "Mac error -47", "Net:x.iso");
	STREQ(out, "RESULT EJECT error macerror (Mac error -47) path=Net:x.iso");
	mnt_fmt_eject_ok(out, sizeof(out), 3, 0); STREQ(out, "RESULT EJECT ok handle=3");
	mnt_fmt_eject_ok(out, sizeof(out), 3, 1); STREQ(out, "RESULT EJECT ok handle=3 forced=1");
	mnt_fmt_media_head(out, sizeof(out), 2); STREQ(out, "RESULT MEDIA count=2");
	mnt_fmt_media_row(out, sizeof(out), 3, MNT_CD, 1, MNT_S_MOUNTED, 9, -5, "Mac Software", "Net:x.iso");
	STREQ(out, "RESULT MEDIA handle=3 kind=cd ro=1 state=mounted mac=drive 9 vref=-5 vol=\"Mac Software\" path=Net:x.iso");
	mnt_fmt_media_row(out, sizeof(out), 4, MNT_HD, 0, MNT_S_PENDING, 0, 0, "", "Net:y");
	STREQ(out, "RESULT MEDIA handle=4 kind=hd ro=0 state=pending mac=pending path=Net:y");
	mnt_fmt_mounted(out, sizeof(out), 3, "Mac Software", -5, 9);
	STREQ(out, "RESULT MOUNTED handle=3 vol=\"Mac Software\" vref=-5 drive=9");
	mnt_fmt_mount_ok(out, 20, 3, MNT_CD, 1, 9, "Net:x.iso");
	CHECK(strlen(out) == 19);

	printf("mount_test: %d checks, %d failures\n", checks, fails);
	return fails != 0;
}

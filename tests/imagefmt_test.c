/*
 *  Host test for src/basilisk/AmigaOS/imagefmt.cpp (pure image-format logic).
 *  Build and run on the Mac:
 *      cc -Wall -o /tmp/imagefmt_test tests/imagefmt_test.c && /tmp/imagefmt_test
 *  The .cpp is included as C on purpose: the file is kept a C subset.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../src/basilisk/AmigaOS/imagefmt.cpp"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void be32(uint8_t *p, uint32_t v) { p[0] = v >> 24; p[1] = v >> 16; p[2] = v >> 8; p[3] = v; }
static void be16(uint8_t *p, uint32_t v) { p[0] = v >> 8; p[1] = v; }

static uint8_t hdr[IMGFMT_HDR_BYTES];

/* In-memory image for imgfmt_find_hfs */
static uint8_t *mem; static uint64_t memlen;
static int memrd(void *c, void *buf, uint64_t off, uint32_t len)
{
	(void)c;
	if (off + len > memlen) return 0;
	memcpy(buf, mem + off, len);
	return (int)len;
}

static void pm_entry(uint8_t *e, uint32_t start, uint32_t n, const char *type)
{
	memset(e, 0, 512);
	e[0] = 'P'; e[1] = 'M';
	be32(e + 4, 3); be32(e + 8, start); be32(e + 12, n);
	strcpy((char *)e + 48, type);
}

int main(void)
{
	imgfmt_layout l;
	uint64_t phys, a, b;

	/* flat 20 MB hard disk image (size divides by 2048, not a CD) */
	memset(hdr, 0, sizeof(hdr));
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 20u * 1024 * 1024, "disk.img", &l) == IMG_RAW);
	CHECK(l.start == 0 && l.length == 20u * 1024 * 1024 && !l.is_cd && !l.read_only);

	/* old rule: 0..511 header bytes */
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 1000 * 512 + 100, "x", &l) == IMG_RAW);
	CHECK(l.start == 100 && l.length == 1000 * 512);

	/* DiskCopy 4.2, 800K and 1440K */
	memset(hdr, 0, sizeof(hdr));
	hdr[0] = 5; memcpy(hdr + 1, "Disk1", 5);
	be32(hdr + 64, 819200); be32(hdr + 68, 19200); be16(hdr + 82, 0x0100);
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 84 + 819200 + 19200, "d.dc42", &l) == IMG_DC42);
	CHECK(l.start == 84 && l.length == 819200 && l.read_only && !l.is_cd);
	CHECK(imgfmt_contig(&l, 1024, &phys) == 819200 - 1024 && phys == 84 + 1024);
	be32(hdr + 64, 1474560); be32(hdr + 68, 0);
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 84 + 1474560, NULL, &l) == IMG_DC42 && l.length == 1474560);
	/* truncated image is not DC42 */
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 84 + 1000000, NULL, &l) != IMG_DC42);
	/* wrong magic falls back to the legacy 400K/800K rule */
	be16(hdr + 82, 0);
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 838484, NULL, &l) == IMG_RAW && l.start == 84 && l.length == 819200);

	/* cooked ISO, by extension */
	memset(hdr, 0, sizeof(hdr));
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 2048 * 330000ull, "disc.ISO", &l) == IMG_ISO);
	CHECK(l.is_cd && l.sector_size == 2048 && l.data_size == 2048 && l.length == 2048 * 330000ull && l.start == 0);
	/* Toast / .cdr */
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 2048 * 1000, "x.cdr", &l) == IMG_ISO && l.is_cd);

	/* hybrid ISO with Apple partition map, 2048 byte blocks (like macos8.iso) */
	memset(hdr, 0, sizeof(hdr));
	hdr[0] = 'E'; hdr[1] = 'R'; be16(hdr + 2, 2048);
	hdr[2048] = 'P'; hdr[2049] = 'M';
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 2048 * 200000ull, "macos8", &l) == IMG_ISO);
	CHECK(l.apm_block == 2048 && l.is_cd);
	/* same map with 512 byte blocks on a hard disk image */
	memset(hdr, 0, sizeof(hdr));
	hdr[0] = 'E'; hdr[1] = 'R'; be16(hdr + 2, 512);
	hdr[512] = 'P'; hdr[513] = 'M';
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 512 * 50001ull, "hd", &l) == IMG_RAW && l.apm_block == 512 && !l.is_cd);

	/* raw 2352 Mode 1 and Mode 2 */
	memset(hdr, 0, sizeof(hdr));
	hdr[0] = 0; memset(hdr + 1, 0xff, 10); hdr[11] = 0; hdr[15] = 1;
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 2352ull * 100, "a.bin", &l) == IMG_BIN2352);
	CHECK(l.data_off == 16 && l.sector_size == 2352 && l.length == 2048ull * 100 && l.read_only && l.is_cd);
	/* logical byte 2048 + 10 is in sector 1, physical 2352 + 16 + 10 */
	CHECK(imgfmt_contig(&l, 2048 + 10, &phys) == 2048 - 10 && phys == 2352 + 16 + 10);
	CHECK(imgfmt_contig(&l, l.length, &phys) == 0);
	hdr[15] = 2;
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 2352ull * 100, "a.bin", &l) == IMG_BIN2352 && l.data_off == 24);
	/* sync pattern but size not a multiple of 2352: not claimed */
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 2352ull * 100 + 7, "a.bin", &l) != IMG_BIN2352);

	/* 2336 */
	memset(hdr, 0, sizeof(hdr));
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 2336ull * 101, "m.bin", &l) == IMG_MODE2_2336);
	CHECK(l.sector_size == 2336 && l.data_off == 8 && l.length == 2048ull * 101);
	CHECK(imgfmt_contig(&l, 2048, &phys) == 2048 && phys == 2336 + 8);

	/* cue: single bin, data track 1, audio track 2 */
	{
		const char *cue =
			"REM GENRE x\r\nFILE \"my disc.bin\" BINARY\r\n"
			"  TRACK 01 MODE1/2352\r\n    INDEX 01 00:00:00\r\n"
			"  TRACK 02 AUDIO\r\n    INDEX 00 00:20:00\r\n    INDEX 01 00:22:00\r\n";
		imgfmt_cue c;
		CHECK(imgfmt_cue_parse(cue, strlen(cue), &c) == 1);
		CHECK(!strcmp(c.file, "my disc.bin") && c.track == 1 && c.sector_size == 2352 && c.data_off == 16);
		CHECK(c.start_sector == 0 && c.end_sector == 20 * 75);
		imgfmt_cue_layout(&c, 2352ull * 60000, &l);
		CHECK(l.start == 0 && l.length == 2048ull * 1500 && l.is_cd && l.read_only);
	}
	/* cue: audio first, data second, unquoted name, lowercase keywords */
	{
		const char *cue =
			"file disc.img binary\ntrack 01 audio\nindex 01 00:00:00\n"
			"track 02 mode2/2352\nindex 00 01:00:00\nindex 01 01:02:00\n";
		imgfmt_cue c;
		CHECK(imgfmt_cue_parse(cue, strlen(cue), &c) == 1);
		CHECK(!strcmp(c.file, "disc.img") && c.track == 2 && c.data_off == 24);
		CHECK(c.start_sector == (60 + 2) * 75 && c.end_sector == 0);
		imgfmt_cue_layout(&c, 2352ull * 10000, &l);
		CHECK(l.start == 2352ull * 4650 && l.length == 2048ull * (10000 - 4650));
	}
	/* cue: per-track files, cooked 2048 data track */
	{
		const char *cue = "FILE \"t1.iso\" BINARY\nTRACK 01 MODE1/2048\nINDEX 01 00:00:00\n"
				  "FILE \"t2.wav\" WAVE\nTRACK 02 AUDIO\nINDEX 01 00:00:00\n";
		imgfmt_cue c;
		CHECK(imgfmt_cue_parse(cue, strlen(cue), &c) == 1);
		CHECK(!strcmp(c.file, "t1.iso") && c.sector_size == 2048 && c.end_sector == 0);
		imgfmt_cue_layout(&c, 2048ull * 300, &l);
		CHECK(l.length == 2048ull * 300 && !l.read_only);
	}
	/* cue: audio only, and garbage */
	{
		const char *cue = "FILE \"a.wav\" WAVE\nTRACK 01 AUDIO\nINDEX 01 00:00:00\n";
		imgfmt_cue c;
		CHECK(imgfmt_cue_parse(cue, strlen(cue), &c) == 0);
		CHECK(imgfmt_cue_parse("hello\n", 6, &c) == 0);
	}
	CHECK(imgfmt_detect(hdr, sizeof(hdr), 300, "x.CUE", &l) == IMG_CUE);

	/* Apple partition map search: 2048 byte blocks, HFS at block 64 (in 2048 units) */
	{
		uint32_t size = 2048 * 200;
		mem = (uint8_t *)calloc(1, size); memlen = size;
		mem[0] = 'E'; mem[1] = 'R'; be16(mem + 2, 2048);
		pm_entry(mem + 2048, 1, 3, "Apple_partition_map");
		pm_entry(mem + 4096, 4, 20, "Apple_Driver43");
		pm_entry(mem + 6144, 64, 100, "Apple_HFS");
		CHECK(imgfmt_find_hfs(memrd, NULL, &a, &b) == 1);
		CHECK(a == 64 * 2048ull && b == 100 * 2048ull);
		free(mem);
	}
	/* no driver descriptor, 512 byte map */
	{
		uint32_t size = 512 * 300;
		mem = (uint8_t *)calloc(1, size); memlen = size;
		pm_entry(mem + 512, 1, 2, "Apple_partition_map");
		pm_entry(mem + 1024, 96, 150, "Apple_HFS");
		CHECK(imgfmt_find_hfs(memrd, NULL, &a, &b) == 1 && a == 96 * 512ull && b == 150 * 512ull);
		free(mem);
	}
	/* no driver descriptor, map in 2048 blocks: block size from where the map sits */
	{
		uint32_t size = 2048 * 100;
		mem = (uint8_t *)calloc(1, size); memlen = size;
		pm_entry(mem + 2048, 1, 2, "Apple_partition_map");
		pm_entry(mem + 4096, 8, 50, "Apple_HFS");
		CHECK(imgfmt_find_hfs(memrd, NULL, &a, &b) == 1 && a == 8 * 2048ull && b == 50 * 2048ull);
		free(mem);
	}
	/* several HFS partitions (and an Apple_HFSX one, not ours): each found by index, in map order */
	{
		uint32_t size = 512 * 600;
		mem = (uint8_t *)calloc(1, size); memlen = size;
		mem[0] = 'E'; mem[1] = 'R'; be16(mem + 2, 512);
		pm_entry(mem + 512, 1, 5, "Apple_partition_map");
		pm_entry(mem + 1024, 64, 100, "Apple_HFS");
		pm_entry(mem + 1536, 164, 50, "Apple_HFSX");
		pm_entry(mem + 2048, 214, 200, "Apple_HFS");
		pm_entry(mem + 2560, 414, 30, "Apple_HFS");
		CHECK(imgfmt_count_hfs(memrd, NULL) == 3);
		CHECK(imgfmt_find_hfs_n(memrd, NULL, 0, &a, &b) == 1 && a == 64 * 512ull && b == 100 * 512ull);
		CHECK(imgfmt_find_hfs_n(memrd, NULL, 1, &a, &b) == 1 && a == 214 * 512ull && b == 200 * 512ull);
		CHECK(imgfmt_find_hfs_n(memrd, NULL, 2, &a, &b) == 1 && a == 414 * 512ull && b == 30 * 512ull);
		CHECK(imgfmt_find_hfs_n(memrd, NULL, 3, &a, &b) == 0);
		CHECK(imgfmt_find_hfs(memrd, NULL, &a, &b) == 1 && a == 64 * 512ull);
		free(mem);
	}
	/* flat volume: nothing found */
	{
		mem = (uint8_t *)calloc(1, 512 * 100); memlen = 512 * 100;
		CHECK(imgfmt_count_hfs(memrd, NULL) == 0);
		free(mem);
	}
	{
		mem = (uint8_t *)calloc(1, 512 * 100); memlen = 512 * 100;
		CHECK(imgfmt_find_hfs(memrd, NULL, &a, &b) == 0);
		free(mem);
	}

	/* TOC: data track 1 starting at 0, 1000 sectors */
	{
		uint8_t toc[804];
		imgfmt_make_toc(toc, 1, 0, 1000);
		CHECK(toc[0] == 0 && toc[1] == 18 && toc[2] == 1 && toc[3] == 1);
		CHECK(toc[5] == 0x14 && toc[6] == 1 && toc[9] == 0 && toc[10] == 2 && toc[11] == 0);
		CHECK(toc[14] == 0xaa);
		/* 1150 frames = 0:15:25 */
		CHECK(toc[17] == 0 && toc[18] == 15 && toc[19] == 25);
	}

	/* READ CAPACITY */
	{
		uint8_t r[32]; uint64_t blocks; uint32_t bs;
		memset(r, 0, sizeof(r));
		be32(r, 0x0fffffff); be32(r + 4, 512);
		CHECK(imgfmt_parse_cap10(r, &blocks, &bs) == 1 && blocks == 0x10000000ull && bs == 512);
		be32(r, 0xffffffff);
		CHECK(imgfmt_parse_cap10(r, &blocks, &bs) == 2);
		be32(r + 4, 777);
		CHECK(imgfmt_parse_cap10(r, &blocks, &bs) == 0);
		memset(r, 0, sizeof(r));
		be32(r, 1); be32(r + 4, 0x00000000); be32(r + 8, 4096);	/* last LBA 0x100000000 */
		CHECK(imgfmt_parse_cap16(r, &blocks, &bs) == 1 && blocks == 0x100000001ull && bs == 4096);
	}

	/* The >4 GB rule: never wrap */
	CHECK(imgfmt_dev_access(0, 4000000000ull, 0, 0) == IMG_ACC_OK);
	CHECK(imgfmt_dev_access(0, 0x100000000ull, 0, 0) == IMG_ACC_OK);		/* last byte is 0xFFFFFFFF */
	CHECK(imgfmt_dev_access(0, 0x100000001ull, 0, 0) == IMG_ACC_NEED64);
	CHECK(imgfmt_dev_access(0x100000000ull, 512, 0, 0) == IMG_ACC_NEED64);
	CHECK(imgfmt_dev_access(0, 500ull << 30, 1, 0) == IMG_ACC_OK);
	CHECK(imgfmt_dev_access(0, 500ull << 30, 0, 1) == IMG_ACC_OK);
	{
		uint64_t sz = 1000;
		CHECK(imgfmt_clamp_range(0, &sz, 2000) == 0 && sz == 1000);
		CHECK(imgfmt_clamp_range(1500, &sz, 2000) == 1 && sz == 500);
		CHECK(imgfmt_clamp_range(2000, &sz, 2000) == -1);
	}

	/* 64-bit file access: DosPacket64 overlay (AmigaOS 4 / AROS layout) */
	{
		uint8_t pkt[FIO_OS4_PKT_BYTES];
		uint64_t r1; uint32_t r2;
		fio64_os4_build(pkt, FIO_ACTION_CHANGE_POSITION64, 0x00123456, 0x1234567890ull, 0xffffffffu);
		CHECK(pkt[8] == 0 && pkt[9] == 0 && pkt[10] == 0x1f && pkt[11] == 0x41);		/* 8001 */
		CHECK(pkt[12] == 0xff && pkt[13] == 0xff && pkt[14] == 0xff && pkt[15] == 0xfd);	/* -3 */
		CHECK(pkt[20] == 0 && pkt[21] == 0x12 && pkt[22] == 0x34 && pkt[23] == 0x56);
		CHECK(pkt[32] == 0 && pkt[33] == 0x12 && pkt[34] == 0x34 && pkt[35] == 0x56);
		CHECK(pkt[40] == 0 && pkt[41] == 0 && pkt[42] == 0 && pkt[43] == 0x12 && pkt[44] == 0x34 && pkt[47] == 0x90);
		CHECK(pkt[48] == 0xff && pkt[51] == 0xff && pkt[52] == 0 && pkt[56] == 0 && pkt[63] == 0);
		/* a handler that understands it keeps the marker and answers at 24/16 */
		fio64_put64(pkt + 24, 0x300000000ull);
		pkt[16] = pkt[17] = pkt[18] = 0; pkt[19] = 0;
		CHECK(fio64_os4_reply(pkt, &r1, &r2) == 1 && r1 == 0x300000000ull && r2 == 0);
		/* a handler that does not know it overwrites the marker with Res1 = DOSFALSE, Res2 = 209 */
		memset(pkt + 12, 0, 4);
		pkt[19] = 209;
		CHECK(fio64_os4_reply(pkt, &r1, &r2) == 0 && r1 == 0 && r2 == 209);
		CHECK(fio64_unsupported(r1, r2));
		memset(pkt + 12, 0xff, 4);				/* -1 */
		CHECK(fio64_os4_reply(pkt, &r1, &r2) == 0 && r1 == ~(uint64_t)0 && fio64_unsupported(r1, r2));
		CHECK(!fio64_unsupported(0, 0) && !fio64_unsupported(4000000000ull, 5));
		CHECK(fio64_get64((const uint8_t *)"\0\0\0\1\0\0\0\2") == 0x100000002ull);
	}
	/* sizes: trust the 64-bit answer only when it fits the 32-bit one */
	CHECK(fio64_pick_size(1000, 0, 0) == 1000);
	CHECK(fio64_pick_size(1000, 1, 1000) == 1000);
	CHECK(fio64_pick_size(0x80000000u, 1, 0x80000000ull) == 0x80000000ull);
	CHECK(fio64_pick_size(0x10000000u, 1, 0x110000000ull) == 0x110000000ull);	/* 4.25 GB, fib wrapped */
	CHECK(fio64_pick_size(0xffffffffu, 1, 0x500000000ull) == 0x500000000ull);	/* sentinel */
	CHECK(fio64_pick_size(1000, 1, 0x500000000ull) == 1000);			/* mismatch: distrust */
	/* when a seek needs the 64-bit path */
	CHECK(!fio64_needs64(0, 0x7fffffff) && fio64_needs64(0, 0x80000000ull));
	CHECK(!fio64_needs64(0x7ffffdff, 512) && fio64_needs64(0x7ffffe00, 512));
	CHECK(fio64_needs64(0x100000000ull, 1));

	printf("%d checks, %d failed\n", checks, fails);
	return fails != 0;
}

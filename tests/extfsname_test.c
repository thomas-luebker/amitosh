/*
 *  Host test for src/basilisk/AmigaOS/extfsname.h (names in the shared volume "Amiga":
 *  Mac Roman <-> ISO-8859-1 with %XX for characters without a twin). Build and run on the Mac:
 *      cc -Wall -o /tmp/extfsname_test tests/extfsname_test.c && /tmp/extfsname_test
 */
#include <stdio.h>
#include <string.h>
#include "../src/basilisk/AmigaOS/extfsname.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static char mac[64], ami[128], back[128];

/* Amiga name -> Mac -> Amiga must give the same name (when it fits in 31 Mac characters) */
static int amiga_round_trip(const char *a)
{
	int n = fsname_amiga_to_mac(a, mac);
	if (strchr(mac, ':'))
		return 0;
	if (n == EXTFSNAME_MACMAX)
		return 1;	/* may be cut; checked separately */
	fsname_mac_to_amiga(mac, back, sizeof(back));
	return strcmp(a, back) == 0;
}

/* Mac name -> Amiga -> Mac must give the same name */
static int mac_round_trip(const char *m)
{
	fsname_mac_to_amiga(m, ami, sizeof(ami));
	if (strchr(ami, '/') || strchr(ami, ':'))
		return 0;
	fsname_amiga_to_mac(ami, back);
	return strcmp(m, back) == 0;
}

static void show(const char *what, const char *s)
{
	printf("  %s: \"", what);
	for (; *s; s++)
		if ((unsigned char)*s >= 32 && (unsigned char)*s < 127)
			putchar(*s);
		else
			printf("\\x%02x", (unsigned char)*s);
	printf("\"\n");
}

int main(void)
{
	int a, b, c, twins = 0, bad = 0;
	char s[8];

	/* the reported case: "Größe" written by the Mac */
	fsname_mac_to_amiga("Gr\x9a\xa7" "e", ami, sizeof(ami));
	CHECK(strcmp(ami, "Gr\xf6\xdf" "e") == 0);
	fsname_amiga_to_mac("Gr\xf6\xdf" "e", mac);
	CHECK(strcmp(mac, "Gr\x9a\xa7" "e") == 0);
	/* a whole Latin-1 name with umlauts, accents and the NBSP */
	fsname_amiga_to_mac("\xc4rger \xe9t\xe9\xa0\xc7" "a", mac);
	CHECK(strcmp(mac, "\x80rger \x8et\x8e\xca\x82" "a") == 0);

	/* characters without a twin */
	fsname_mac_to_amiga("A/B", ami, sizeof(ami));
	CHECK(strcmp(ami, "A%2FB") == 0);
	fsname_mac_to_amiga("Trade\xaa", ami, sizeof(ami));		/* TM */
	CHECK(strcmp(ami, "Trade%AA") == 0);
	fsname_mac_to_amiga("\x14 Apple", ami, sizeof(ami));		/* a control character passes */
	CHECK(strcmp(ami, "\x14 Apple") == 0);
	fsname_mac_to_amiga("\xf0", ami, sizeof(ami));			/* the Apple */
	CHECK(strcmp(ami, "%F0") == 0);
	fsname_amiga_to_mac("\xbd \xb2", mac);				/* 1/2, superscript 2 */
	CHECK(strcmp(mac, "%BD %B2") == 0);
	fsname_amiga_to_mac("x\x85y", mac);				/* C1 control */
	CHECK(strcmp(mac, "x%85y") == 0);
	fsname_amiga_to_mac("Icon\r", mac);
	CHECK(strcmp(mac, "Icon\r") == 0);
	/* the escapes come back */
	fsname_mac_to_amiga("%BD", ami, sizeof(ami));
	CHECK(strcmp(ami, "\xbd") == 0);
	fsname_amiga_to_mac("A%2FB", mac);
	CHECK(strcmp(mac, "A/B") == 0);

	/* '%' keeps its spelling unless it would be read as an escape */
	fsname_mac_to_amiga("100%", ami, sizeof(ami));
	CHECK(strcmp(ami, "100%") == 0);
	fsname_mac_to_amiga("50%25off", ami, sizeof(ami));
	CHECK(strcmp(ami, "50%25off") == 0);
	fsname_mac_to_amiga("%41", ami, sizeof(ami));			/* 'A' has a twin: no escape */
	CHECK(strcmp(ami, "%41") == 0);
	fsname_mac_to_amiga("%2F", ami, sizeof(ami));			/* would read as '/' */
	CHECK(strcmp(ami, "%252F") == 0);
	fsname_amiga_to_mac("%BD", mac);				/* Mac $BD (Omega) has no twin: an escape */
	CHECK(strcmp(mac, "\xbd") == 0);
	fsname_amiga_to_mac("%A6", mac);				/* would read as Latin-1 $A6 on the Mac */
	CHECK(strcmp(mac, "%25A6") == 0);
	fsname_mac_to_amiga("%25A6", ami, sizeof(ami));
	CHECK(strcmp(ami, "%A6") == 0);
	fsname_amiga_to_mac("%2F", mac);				/* lower case is no escape */
	CHECK(strcmp(mac, "/") == 0);
	fsname_amiga_to_mac("%2f", mac);
	CHECK(strcmp(mac, "%2f") == 0);

	/* twins are pairs: the conversion is the same as the clipboard's where both have the character */
	for (c = 0x80; c <= 0xff; c++)
		if (fsname_lat_of_mac((unsigned char)c)) {
			twins++;
			CHECK(fsname_mac_of_lat(fsname_lat_of_mac((unsigned char)c)) == c);
		}
	CHECK(twins == 96 - 15);	/* 96 Latin-1 characters minus the 15 Mac Roman 8.1 lacks */

	/* every one- and two-character name, both directions */
	for (a = 1; a < 256; a++) {
		for (b = 0; b < 256; b++) {
			if (a == ':' || b == ':')
				continue;
			s[0] = (char)a;
			s[1] = (char)b;
			s[2] = 0;
			if (!mac_round_trip(s)) {
				if (bad++ < 5) {
					printf("FAIL Mac round trip\n");
					show("mac", s);
					show("amiga", ami);
					show("back", back);
				}
			}
			if (a == '/' || b == '/')
				continue;
			if (!amiga_round_trip(s)) {
				if (bad++ < 5) {
					printf("FAIL Amiga round trip\n");
					show("amiga", s);
					show("mac", mac);
					show("back", back);
				}
			}
		}
	}
	checks++;
	if (bad)
		fails++;

	/* every name of up to 6 characters over the characters that make escapes tricky */
	{
		static const char alpha[] = "%25FBDA/\xbd\xaa\xf6";
		int len, k, total, idx[6];
		bad = 0;
		for (len = 1; len <= 6; len++) {
			for (total = 1, k = 0; k < len; k++)
				total *= (int)(sizeof(alpha) - 1);
			for (c = 0; c < total; c++) {
				int r = c, has_slash = 0;
				for (k = 0; k < len; k++) {
					idx[k] = r % (int)(sizeof(alpha) - 1);
					r /= (int)(sizeof(alpha) - 1);
					s[k] = alpha[idx[k]];
					if (s[k] == '/')
						has_slash = 1;
				}
				s[len] = 0;
				if (!mac_round_trip(s) && bad++ < 5) {
					printf("FAIL Mac round trip\n");
					show("mac", s);
					show("amiga", ami);
					show("back", back);
				}
				if (!has_slash && !amiga_round_trip(s) && bad++ < 5) {
					printf("FAIL Amiga round trip\n");
					show("amiga", s);
					show("mac", mac);
					show("back", back);
				}
			}
		}
		checks++;
		if (bad)
			fails++;
	}

	/* 31-character limit: never cut inside an escape, never more than 31 */
	{
		char longname[64];
		memset(longname, 'x', 30);
		longname[30] = (char)0xbd;		/* escape needs 3, only 1 left */
		longname[31] = 0;
		CHECK(fsname_amiga_to_mac(longname, mac) == 30);
		CHECK(strlen(mac) == 30 && mac[29] == 'x');
		memset(longname, 'y', 40);
		longname[40] = 0;
		CHECK(fsname_amiga_to_mac(longname, mac) == 31);
		/* a full 31-character Mac name of escapes fits the Amiga buffer */
		memset(longname, (char)0xaa, 31);
		longname[31] = 0;
		CHECK(fsname_mac_to_amiga(longname, ami, 3 * 31 + 1) == 93);
		/* a tiny buffer: whole characters only */
		CHECK(fsname_mac_to_amiga("\xaa\xaa", ami, 5) == 3 && strcmp(ami, "%AA") == 0);
	}

	printf("%d checks, %d failed\n", checks, fails);
	return fails != 0;
}

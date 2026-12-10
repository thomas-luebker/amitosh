/*
 *  Host test for src/basilisk/AmigaOS/cliptext.h (clipboard text: Mac Roman <-> ISO-8859-1,
 *  CR <-> LF, IFF FTXT). Build and run on the Mac:
 *      cc -Wall -o /tmp/clip_test tests/clip_test.c && /tmp/clip_test
 */
#include <stdio.h>
#include <string.h>
#include "../src/basilisk/AmigaOS/cliptext.h"

static int fails, checks;
#define CHECK(c) do { checks++; if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static unsigned char out[4096], back[4096];

static unsigned long m2a(const char *s, int flags)
{
	unsigned long n = clip_mac_to_amiga((const unsigned char *)s, strlen(s), out, sizeof(out) - 1, flags);
	out[n] = 0;
	return n;
}

static unsigned long a2m(const char *s, int flags)
{
	unsigned long n = clip_amiga_to_mac((const unsigned char *)s, strlen(s), out, sizeof(out) - 1, flags);
	out[n] = 0;
	return n;
}

#define SAME(s) (strcmp((const char *)out, (s)) == 0)

int main(void)
{
	int c, mac_only = 0, lat_only = 0;
	unsigned char one[1];

	/* every Mac character with an ISO-8859-1 twin comes back unchanged */
	for (c = 0x80; c <= 0xff; c++) {
		unsigned long n, m;
		one[0] = (unsigned char)c;
		n = clip_mac_to_amiga(one, 1, out, sizeof(out), 0);
		CHECK(n >= 1 && n <= CLIP_GROWTH);
		/* bullet and ring above are only spelled with a look-alike (middle dot, degree sign) */
		if (n == 1 && out[0] >= 0xa0 && c != 0xa5 && c != 0xfb) {
			m = clip_amiga_to_mac(out, 1, back, sizeof(back), 0);
			if (!(m == 1 && back[0] == c))
				printf("  Mac %02x -> Latin-1 %02x -> Mac %02x\n", c, out[0], back[0]);
			CHECK(m == 1 && back[0] == c);
		} else
			mac_only++;
	}
	/* and every ISO-8859-1 character with a Mac twin */
	for (c = 0xa0; c <= 0xff; c++) {
		unsigned long n, m;
		one[0] = (unsigned char)c;
		n = clip_amiga_to_mac(one, 1, out, sizeof(out), 0);
		CHECK(n >= 1 && n <= CLIP_GROWTH);
		if (n == 1 && out[0] >= 0x80) {
			m = clip_mac_to_amiga(out, 1, back, sizeof(back), 0);
			if (!(m == 1 && back[0] == c))
				printf("  Latin-1 %02x -> Mac %02x -> Latin-1 %02x\n", c, out[0], back[0]);
			CHECK(m == 1 && back[0] == c);
		} else
			lat_only++;
	}
	CHECK(mac_only == 47);		/* Mac Roman characters ISO-8859-1 does not have */
	CHECK(lat_only == 15);		/* and the other way round (the currency sign is $DB in 8.1) */

	/* known characters */
	m2a("Caf\216 \212 \247 \244", 0); CHECK(SAME("Caf\351 \344 \337 \247"));	/* e acute, a umlaut, sharp s, section */
	a2m("Stra\337e \374ber \351t\351", 0); CHECK(SAME("Stra\247e \237ber \216t\216"));
	m2a("Apple\252 \311 \322q\323 \324s\325 \320 \321", 0); CHECK(SAME("AppleTM ... \"q\" 's' - -"));
	a2m("\275 \274 \276 \327 \271\262\263 \246", 0); CHECK(SAME("1/2 1/4 3/4 x 123 |"));
	a2m("\244", 0); CHECK(SAME("\333"));	/* currency sign, Mac OS 8.1 table */
	m2a("\333", 0); CHECK(SAME("\244"));
	a2m("\240", 0); CHECK(SAME("\312"));	/* no-break space */

	/* line ends */
	m2a("a\rb\r\rc\r\nd\n", 0); CHECK(SAME("a\nb\n\nc\nd\n"));
	a2m("a\nb\n\nc\r\nd\re", 0); CHECK(SAME("a\rb\r\rc\rd\re"));
	m2a("tab\there\fff", 0); CHECK(SAME("tab\there\fff"));
	a2m("tab\there", 0); CHECK(SAME("tab\there"));

	/* control characters and escape sequences are left out */
	a2m("\033[1mBold\033[0m plain", 0); CHECK(SAME("Bold plain"));
	a2m("\2333mItalic\2330m!", 0); CHECK(SAME("Italic!"));
	a2m("x\033cy", 0); CHECK(SAME("xy"));		/* two-character escape */
	a2m("x\033", 0); CHECK(SAME("x"));
	a2m("x\033[12;3", 0); CHECK(SAME("x"));		/* cut off sequence */
	a2m("a\001\002\177b\205c", 0); CHECK(SAME("abc"));
	{
		static const unsigned char nul[] = { 'a', 0, 'b' };
		unsigned long n = clip_mac_to_amiga(nul, 3, out, sizeof(out), 0);
		CHECK(n == 2 && out[0] == 'a' && out[1] == 'b');
	}

	/* noclipconversion: characters stay, line ends still change */
	m2a("\216\r", CLIP_NOCHARSET); CHECK(SAME("\216\n"));
	a2m("\351\n", CLIP_NOCHARSET); CHECK(SAME("\351\r"));
	a2m("\033[1m\351", CLIP_NOCHARSET); CHECK(SAME("\351"));

	/* outmax is never passed */
	{
		unsigned char small[4];
		unsigned long n = clip_mac_to_amiga((const unsigned char *)"\311\311", 2, small, 4, 0);
		CHECK(n == 4 && memcmp(small, "....", 4) == 0);
		n = clip_amiga_to_mac((const unsigned char *)"abcdef", 6, small, 3, 0);
		CHECK(n == 3);
		n = clip_mac_to_amiga((const unsigned char *)"abc", 3, small, 0, 0);
		CHECK(n == 0);
	}

	/* FTXT */
	{
		unsigned char form[256], text[64];
		int cut;
		unsigned long n = ftxt_build((const unsigned char *)"Hello", 5, form);
		long t;
		CHECK(n == ftxt_size(5) && n == 26);
		CHECK(memcmp(form, "FORM", 4) == 0 && clip_get32(form + 4) == 18);
		CHECK(memcmp(form + 8, "FTXTCHRS", 8) == 0 && clip_get32(form + 16) == 5 && form[25] == 0);
		CHECK(ftxt_form_size(form, 12) == 26);
		t = ftxt_extract(form, n, text, sizeof(text), &cut);
		CHECK(t == 5 && memcmp(text, "Hello", 5) == 0 && !cut);

		n = ftxt_build((const unsigned char *)"Even", 4, form);
		CHECK(n == 24 && clip_get32(form + 4) == 16);

		/* FONS, two CHRS (odd first), an empty CHRS */
		{
			static const unsigned char multi[] = {
				'F','O','R','M', 0,0,0,44, 'F','T','X','T',
				'F','O','N','S', 0,0,0,2, 1,2,
				'C','H','R','S', 0,0,0,3, 'a','b','c',0,
				'C','H','R','S', 0,0,0,0,
				'C','H','R','S', 0,0,0,2, 'd','e'
			};
			CHECK(ftxt_form_size(multi, sizeof(multi)) == sizeof(multi));
			t = ftxt_extract(multi, sizeof(multi), text, sizeof(text), &cut);
			CHECK(t == 5 && memcmp(text, "abcde", 5) == 0 && !cut);
			t = ftxt_extract(multi, sizeof(multi), text, 4, &cut);
			CHECK(t == 4 && cut);
			/* a chunk that claims more than there is */
			t = ftxt_extract(multi, sizeof(multi) - 1, text, sizeof(text), &cut);
			CHECK(t == 4 && memcmp(text, "abcd", 4) == 0);
		}
		/* not FTXT */
		memcpy(form, "FORMxxxxILBM", 12);
		CHECK(ftxt_form_size(form, 12) == 0);
		CHECK(ftxt_extract(form, 12, text, sizeof(text), &cut) == -1);
		CHECK(ftxt_form_size((const unsigned char *)"FORM", 4) == 0);
	}

	/* a whole round trip as the clipboard sees it */
	{
		const char *mac = "Gr\232\247e aus K\232ln\r\245 Punkt\rEnde \311";
		unsigned char a[256], form[300], text[256], m[256];
		unsigned long n = clip_mac_to_amiga((const unsigned char *)mac, strlen(mac), a, sizeof(a), 0);
		unsigned long f = ftxt_build(a, n, form);
		int cut;
		long t = ftxt_extract(form, f, text, sizeof(text), &cut);
		unsigned long k = clip_amiga_to_mac(text, t, m, sizeof(m), 0);
		m[k] = 0;
		/* the bullet ($A5) went over as a middle dot and comes back as Mac's middle dot ($E1) */
		CHECK(strcmp((const char *)m, "Gr\232\247e aus K\232ln\r\341 Punkt\rEnde ...") == 0);
	}

	printf("clip_test: %d checks, %d failures\n", checks, fails);
	return fails ? 1 : 0;
}

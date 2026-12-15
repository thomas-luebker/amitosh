/* Host test for src/basilisk/AmigaOS/clocklogic.h: the Mac's time zone from the Amiga's.
   cc -Wall -o /tmp/clock_test tests/clock_test.c && /tmp/clock_test */
#include <stdio.h>
#include <string.h>
#include "../src/basilisk/AmigaOS/clocklogic.h"

static int failed;
#define CHECK(c, ...) do { if (!(c)) { printf("FAIL line %d: ", __LINE__); printf(__VA_ARGS__); printf("\n"); failed = 1; } } while (0)

/* days since 1978-01-01 */
static long days_of(int y, int m, int d)
{
	static const int md[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	long n = 0;
	int i;
	for (i = 1978; i < y; i++)
		n += ((i % 4 == 0 && i % 100 != 0) || i % 400 == 0) ? 366 : 365;
	for (i = 0; i < m - 1; i++)
		n += md[i] + (i == 1 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0));
	return n + d - 1;
}

static struct clk_date at(int y, int m, int d, int hh, int mm)
{
	struct clk_date t;
	clk_days_to_date(days_of(y, m, d), hh * 3600L + mm * 60L, &t);
	return t;
}

static int dst(const char *tz, int y, int m, int d, int hh, int mm)
{
	long s = 0, e = 0;
	struct clk_date t = at(y, m, d, hh, mm);
	return clk_tz_dst(tz, &t, &s, &e);
}

int main(void)
{
	struct clk_date t;
	long s, e;
	const char *eu = "CET-1CEST,M3.5.0,M10.5.0/3";
	const char *us = "EST5EDT,M3.2.0,M11.1.0";

	/* dates */
	clk_days_to_date(0, 0, &t);
	CHECK(t.year == 1978 && t.month == 1 && t.day == 1 && t.wday == 0, "1978-01-01 %d-%d-%d wd %d", t.year, t.month, t.day, t.wday);
	t = at(2026, 12, 9, 22, 30);
	CHECK(t.year == 2026 && t.month == 12 && t.day == 9 && t.wday == 3, "2026-12-09 is a Wednesday: %d-%d-%d wd %d", t.year, t.month, t.day, t.wday);
	t = at(2024, 2, 29, 0, 0);
	CHECK(t.month == 2 && t.day == 29 && t.wday == 4, "2024-02-29 Thursday: %d-%d wd %d", t.month, t.day, t.wday);
	t = at(2000, 3, 1, 0, 0);
	CHECK(t.month == 3 && t.day == 1 && t.wday == 3, "2000-03-01 Wednesday: wd %d", t.wday);
	CHECK(clk_nth_weekday(2026, 3, 5, 0) == 29, "last Sunday of March 2026 = 29: %d", clk_nth_weekday(2026, 3, 5, 0));
	CHECK(clk_nth_weekday(2026, 10, 5, 0) == 25, "last Sunday of October 2026 = 25");
	CHECK(clk_nth_weekday(2026, 3, 2, 0) == 8, "second Sunday of March 2026 = 8");
	CHECK(clk_nth_weekday(2026, 11, 1, 0) == 1, "first Sunday of November 2026 = 1");
	CHECK(clk_nth_weekday(2025, 3, 5, 0) == 30, "last Sunday of March 2025 = 30");

	/* EU rule */
	CHECK(dst(eu, 2026, 12, 9, 22, 0) == 0, "EU December");
	CHECK(dst(eu, 2026, 7, 1, 12, 0) == 1, "EU July");
	CHECK(dst(eu, 2026, 3, 29, 1, 59) == 0, "EU before 2:00 on the switch day");
	CHECK(dst(eu, 2026, 3, 29, 2, 0) == 1, "EU at 2:00");
	CHECK(dst(eu, 2026, 10, 25, 2, 59) == 1, "EU 2:59 on the way back");
	CHECK(dst(eu, 2026, 10, 25, 3, 0) == 0, "EU 3:00 on the way back");
	/* US rule */
	CHECK(dst(us, 2026, 3, 8, 2, 0) == 1, "US second Sunday of March");
	CHECK(dst(us, 2026, 3, 7, 12, 0) == 0, "US the day before");
	CHECK(dst(us, 2026, 11, 1, 1, 59) == 1, "US just before the end");
	/* southern hemisphere */
	CHECK(dst("AEST-10AEDT,M10.1.0,M4.1.0/3", 2026, 1, 15, 12, 0) == 1, "Sydney January");
	CHECK(dst("AEST-10AEDT,M10.1.0,M4.1.0/3", 2026, 6, 15, 12, 0) == 0, "Sydney June");
	/* offsets */
	t = at(2026, 7, 1, 12, 0);
	CHECK(clk_tz_dst(eu, &t, &s, &e) == 1 && s == 3600 && e == 7200, "EU offsets %ld %ld", s, e);
	CHECK(clk_tz_dst("IST-5:30", &t, &s, &e) == 0 && s == 19800, "India %ld", s);
	CHECK(clk_tz_dst("<+0330>-3:30", &t, &s, &e) == 0 && s == 12600, "quoted name %ld", s);
	CHECK(clk_tz_dst("CET-1CEST", &t, &s, &e) == -1 && s == 3600 && e == 7200, "no rule -> -1");
	CHECK(clk_tz_dst("CET-1CEST,J60,J300", &t, &s, &e) == -1, "J rules -> -1");
	CHECK(clk_tz_dst("", &t, &s, &e) == -2, "empty");
	CHECK(clk_tz_dst(NULL, &t, &s, &e) == -2, "NULL");
	CHECK(clk_tz_dst(":Europe/Berlin", &t, &s, &e) == -2, "file form");
	CHECK(clk_tz_dst("12", &t, &s, &e) == -2, "garbage");

	/* XPRAM bytes */
	CHECK(clk_gmt_delta(-60, -2, 0, 0, 0) == 0x00000e10UL, "Germany winter from locale: %08lx", clk_gmt_delta(-60, -2, 0, 0, 0));
	CHECK(clk_gmt_delta(-60, -2, 0, 0, 0x80000000UL) == 0x80001c20UL, "Germany, Mac switch on: %08lx",
		clk_gmt_delta(-60, -2, 0, 0, 0x80000000UL));
	CHECK(clk_gmt_delta(300, -2, 0, 0, 0) == 0x00ffb9b0UL, "New York winter: %08lx", clk_gmt_delta(300, -2, 0, 0, 0));
	CHECK(clk_gmt_delta(0, 1, 3600, 7200, 0) == 0x80001c20UL, "TZ wins, summer");
	CHECK(clk_gmt_delta(0, 0, 3600, 7200, 0x80000000UL) == 0x00000e10UL, "TZ winter clears the Mac switch");
	CHECK(clk_gmt_delta(0, -1, 3600, 7200, 0x80000000UL) == 0x80001c20UL, "TZ without rules keeps the Mac switch");
	CHECK(clk_gmt_delta(0, -2, 0, 0, 0x00123456UL) == 0, "GMT");

	puts(failed ? "clock_test: FAILED" : "clock_test: ok");
	return failed;
}

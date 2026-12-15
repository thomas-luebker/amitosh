/*
 *  clocklogic.h - the Mac's time zone from the Amiga's (Map / Date & Time)
 *
 *  Amitosh. GNU General Public License v2 or later, see COPYING.
 *
 *  The Mac clock itself needs nothing: Mac OS and AmigaOS both keep local time,
 *  and the core answers every clock read with the Amiga time (TimerDateTime)
 *  and rewrites the Mac's low-memory Time once a second. What the Mac does not
 *  know is how far local time is from GMT: Mac OS keeps that in extended PRAM
 *  $E4-$EF (MachineLocation: latitude, longitude, gmtFlags/gmtDelta), set by
 *  the Map or Date & Time control panel. gmtDelta is the offset east of GMT in
 *  seconds (24 bits, signed) with daylight saving time included, and the top
 *  byte is dlsDelta: bit 7 set while daylight saving time is on. Mini vMac
 *  fills it the same way from the host's tm_gmtoff and tm_isdst.
 *
 *  AmigaOS 3.x: locale.library's loc_GMTOffset is the standard time offset in
 *  minutes WEST of GMT (Germany, CET: -60). Daylight saving time is known only
 *  from an optional ENV:TZ in POSIX form ("CET-1CEST,M3.5.0,M10.5.0/3"); without
 *  it the Mac's own daylight saving switch is kept.
 *
 *  No system calls: used by xpram_amiga.cpp and by tests/clock_test.c.
 */
#ifndef CLOCKLOGIC_H
#define CLOCKLOGIC_H

#define CLK_XPRAM_LOCATION 0xe4		/* MachineLocation, 12 bytes */
#define CLK_XPRAM_GMTDELTA 0xec		/* gmtFlags (dlsDelta) + 24 bit gmtDelta */

/* Local wall-clock date, as the Amiga clock has it */
struct clk_date {
	int year, month, day;		/* 1978.., 1..12, 1..31 */
	int wday;					/* 0 = Sunday */
	long secs;					/* seconds since midnight */
};

/* Days since 1 Jan 1978 (an Amiga DateStamp's ds_Days) to a date. */
static inline void clk_days_to_date(long days, long secs, struct clk_date *d)
{
	static const int mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	int y = 1978, m = 0;
	d->wday = (int)((days + 0) % 7);	/* 1 Jan 1978 was a Sunday */
	for (;;) {
		int leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
		long n = leap ? 366 : 365;
		if (days < n)
			break;
		days -= n;
		y++;
	}
	for (;;) {
		int leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
		int n = mdays[m] + (m == 1 && leap);
		if (days < n)
			break;
		days -= n;
		m++;
	}
	d->year = y;
	d->month = m + 1;
	d->day = (int)days + 1;
	d->secs = secs;
}

/* Day of the month of the w-th (1..5, 5 = last) weekday wd in month m of year y */
static inline int clk_nth_weekday(int y, int m, int w, int wd)
{
	static const int mdays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	long days = 0;
	int yy, mm, first, day, len;
	for (yy = 1978; yy < y; yy++)
		days += ((yy % 4 == 0 && yy % 100 != 0) || yy % 400 == 0) ? 366 : 365;
	for (mm = 0; mm < m - 1; mm++)
		days += mdays[mm] + (mm == 1 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0));
	len = mdays[m - 1] + (m == 2 && ((y % 4 == 0 && y % 100 != 0) || y % 400 == 0));
	first = (int)(days % 7);			/* weekday of the 1st */
	day = 1 + (wd - first + 7) % 7 + (w - 1) * 7;
	while (day > len)
		day -= 7;
	return day;
}

/* "[+-]hh[:mm[:ss]]" -> seconds; returns the characters used, 0 if none */
static inline int clk_parse_offset(const char *p, long *out)
{
	const char *s = p;
	int sign = 1;
	long h = 0, m = 0, sec = 0;
	if (*p == '+' || *p == '-')
		sign = *p++ == '-' ? -1 : 1;
	if (*p < '0' || *p > '9')
		return 0;
	while (*p >= '0' && *p <= '9')
		h = h * 10 + (*p++ - '0');
	if (*p == ':') {
		p++;
		while (*p >= '0' && *p <= '9')
			m = m * 10 + (*p++ - '0');
		if (*p == ':') {
			p++;
			while (*p >= '0' && *p <= '9')
				sec = sec * 10 + (*p++ - '0');
		}
	}
	if (h > 24 || m > 59 || sec > 59)
		return 0;
	*out = sign * (h * 3600 + m * 60 + sec);
	return (int)(p - s);
}

static inline int clk_parse_name(const char *p)
{
	const char *s = p;
	if (*p == '<') {
		while (*p && *p != '>')
			p++;
		return *p ? (int)(p - s) + 1 : 0;
	}
	while ((*p >= 'A' && *p <= 'Z') || (*p >= 'a' && *p <= 'z'))
		p++;
	return p - s >= 3 ? (int)(p - s) : 0;
}

/* ",Mm.w.d[/time]" -> month, week, weekday, seconds; returns characters used */
static inline int clk_parse_rule(const char *p, int *m, int *w, int *d, long *t)
{
	const char *s = p;
	if (*p++ != ',' || *p++ != 'M')
		return 0;
	*m = *w = *d = 0;
	while (*p >= '0' && *p <= '9')
		*m = *m * 10 + (*p++ - '0');
	if (*p++ != '.' || *p < '1' || *p > '5')
		return 0;
	*w = *p++ - '0';
	if (*p++ != '.' || *p < '0' || *p > '6')
		return 0;
	*d = *p++ - '0';
	if (*m < 1 || *m > 12)
		return 0;
	*t = 7200;
	if (*p == '/') {
		int n = clk_parse_offset(p + 1, t);
		if (!n)
			return 0;
		p += 1 + n;
	}
	return (int)(p - s);
}

/*
 *  Is daylight saving time on at local time *now, by the POSIX TZ string tz?
 *  1 = yes, 0 = no (also: a TZ without a daylight saving part), -1 = the
 *  offsets are known but not the switch dates (a rule form other than Mm.w.d,
 *  no rule), -2 = no usable TZ. From -1 on, *std_east has the standard offset
 *  east of GMT in seconds and *dst_east the daylight saving one.
 */
static inline int clk_tz_dst(const char *tz, const struct clk_date *now, long *std_east, long *dst_east)
{
	long off, doff;
	int n, sm, sw, sd, em, ew, ed;
	long st, et, a, b, x;
	if (!tz || !*tz || *tz == ':')
		return -2;
	if (!(n = clk_parse_name(tz)))
		return -2;
	tz += n;
	if (!(n = clk_parse_offset(tz, &off)))
		return -2;
	tz += n;
	*std_east = -off;
	*dst_east = -off;
	if (!*tz)
		return 0;
	if (!(n = clk_parse_name(tz)))
		return -1;
	tz += n;
	doff = off - 3600;
	if ((n = clk_parse_offset(tz, &doff)) != 0)
		tz += n;
	*dst_east = -doff;
	if (!(n = clk_parse_rule(tz, &sm, &sw, &sd, &st)))
		return -1;
	tz += n;
	if (!(n = clk_parse_rule(tz, &em, &ew, &ed, &et)))
		return -1;
	tz += n;
	if (*tz)
		return -1;
	/* compare on one scale: month * 32 + day, then seconds. The start is given
	   in standard time, the end in daylight saving time: the wall clock. */
	a = (sm * 32L + clk_nth_weekday(now->year, sm, sw, sd)) * 86400L + st;
	b = (em * 32L + clk_nth_weekday(now->year, em, ew, ed)) * 86400L + et;
	x = (now->month * 32L + now->day) * 86400L + now->secs;
	if (a < b)
		return x >= a && x < b;
	return x >= a || x < b;		/* southern hemisphere */
}

/*
 *  The 4 bytes for XPRAM $EC: dlsDelta (bit 7 = daylight saving time) and
 *  the 24 bit gmtDelta. gmt_offset_min: loc_GMTOffset (minutes west).
 *  tz: what clk_tz_dst returned; 1/0 = daylight saving time on/off, -1 and -2
 *  = unknown: keep the Mac's own switch (bit 7 of old). The offsets of a TZ
 *  string (tz >= -1) win over the locale's.
 */
static inline unsigned long clk_gmt_delta(long gmt_offset_min, int tz,
	long tz_std_east, long tz_dst_east, unsigned long old)
{
	long east = tz >= -1 ? tz_std_east : -gmt_offset_min * 60;
	int on = tz >= 0 ? tz : (int)((old >> 31) & 1);
	if (on)
		east = tz >= -1 ? tz_dst_east : east + 3600;
	return (on ? 0x80000000UL : 0) | ((unsigned long)east & 0x00ffffffUL);
}

#endif

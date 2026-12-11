// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "testtime.h"
#include "core/subsurface-time.h"
#include <string.h>

static timestamp_t mktime_utc(int year, int month, int day, int hour = 0, int min = 0, int sec = 0)
{
	struct tm tm;
	memset(&tm, 0, sizeof(tm));
	tm.tm_year = year;
	tm.tm_mon = month - 1;
	tm.tm_mday = day;
	tm.tm_hour = hour;
	tm.tm_min = min;
	tm.tm_sec = sec;
	return utc_mktime(&tm);
}

void TestTime::testBefore2030()
{
	QCOMPARE(mktime_utc(1970, 1, 1), (timestamp_t)0);
	QCOMPARE(mktime_utc(2000, 1, 1), (timestamp_t)946684800);
	QCOMPARE(mktime_utc(2029, 12, 31, 23, 59, 59), (timestamp_t)1893455999);
}

void TestTime::testAfter2029()
{
	// These used to return 0 because the year check stopped at 2029.
	QCOMPARE(mktime_utc(2030, 1, 1), (timestamp_t)1893456000);
	QCOMPARE(mktime_utc(2038, 1, 19, 3, 14, 8), (timestamp_t)2147483648LL);
	QCOMPARE(mktime_utc(2050, 6, 15, 12, 30, 0), (timestamp_t)2538909000LL);
	QCOMPARE(mktime_utc(2099, 12, 31, 23, 59, 59), (timestamp_t)4102444799LL);
}

void TestTime::testLeapDays()
{
	QCOMPARE(mktime_utc(2032, 2, 29), (timestamp_t)1961625600LL);
	QCOMPARE(mktime_utc(2032, 3, 1) - mktime_utc(2032, 2, 28), (timestamp_t)(2 * 86400));
	QCOMPARE(mktime_utc(2031, 3, 1) - mktime_utc(2031, 2, 28), (timestamp_t)86400);
}

void TestTime::testTwoDigitYears()
{
	// Years below 50 are taken as 20xx, years 50-99 as 19xx.
	QCOMPARE(mktime_utc(29, 1, 1), mktime_utc(2029, 1, 1));
	QCOMPARE(mktime_utc(30, 1, 1), mktime_utc(2030, 1, 1));
	QCOMPARE(mktime_utc(99, 1, 1), mktime_utc(1999, 1, 1));
}

void TestTime::testRoundTrip()
{
	// Timestamp 0 is left out: utc_mkdate() treats it as "no date".
	const timestamp_t stamps[] = { 1, 951782400, 1893456000, 1961625600LL, 3000000000LL, 4102444799LL };
	for (timestamp_t t: stamps) {
		struct tm tm;
		utc_mkdate(t, &tm);
		QCOMPARE(utc_mktime(&tm), t);
	}
}

void TestTime::testOutOfRange()
{
	QCOMPARE(mktime_utc(2100, 1, 1), (timestamp_t)0);
	QCOMPARE(mktime_utc(2030, 13, 1), (timestamp_t)0);
}

QTEST_GUILESS_MAIN(TestTime)

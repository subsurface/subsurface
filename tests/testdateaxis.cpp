// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "testdateaxis.h"
#include "stats/statsaxis.h"
#include "stats/statsvariables.h"

// Days since 1970 for a date, with month counted from 1.
static double day(int year, int month, int mday)
{
	return date_to_double(year, month - 1, mday);
}

static void checkIncreasing(const std::vector<HistogramAxisEntry> &bins)
{
	QVERIFY(bins.size() >= 2);
	for (size_t i = 1; i < bins.size(); ++i)
		QVERIFY2(bins[i].value > bins[i - 1].value,
			 qPrintable(QString("bin %1 (%2) is not after bin %3 (%4)")
				    .arg(i).arg(bins[i].value).arg(i - 1).arg(bins[i - 1].value)));
}

void TestDateAxis::testYearlyBinsEndOf2099()
{
	// Year bins add one boundary after the last year: 2100.
	auto bins = timeRangeToBins(day(2097, 1, 1), day(2099, 12, 31));
	checkIncreasing(bins);
	QCOMPARE(bins.front().name, QString("2097"));
	QCOMPARE(bins.front().value, day(2097, 1, 1));
	QCOMPARE(bins.back().name, QString("2100"));
	QCOMPARE(bins.back().value, day(2099, 12, 31) + 1.0);
}

void TestDateAxis::testMonthlyBinsEndOf2099()
{
	// Month bins add one boundary after the last month: January 2100.
	auto bins = timeRangeToBins(day(2099, 9, 1), day(2099, 12, 31));
	checkIncreasing(bins);
	QCOMPARE(bins.front().value, day(2099, 9, 1));
	QCOMPARE(bins.back().name, QString("2100"));
	QCOMPARE(bins.back().value, day(2099, 12, 31) + 1.0);
}

void TestDateAxis::testDailyBinsEndOf2099()
{
	// Day bins add one boundary after the last day: 2100-01-01.
	auto bins = timeRangeToBins(day(2099, 12, 20), day(2099, 12, 31));
	checkIncreasing(bins);
	QCOMPARE(bins.front().value, day(2099, 12, 20));
	QCOMPARE(bins.back().name, QString("2100"));
	QCOMPARE(bins.back().value, day(2099, 12, 31) + 1.0);
}

void TestDateAxis::testAfter2038()
{
	// Timestamps from 2038-01-19 03:14:08 on do not fit into a 32-bit long.
	auto days = timeRangeToBins(day(2050, 6, 1), day(2050, 6, 10));
	checkIncreasing(days);
	QCOMPARE(days.front().value, day(2050, 6, 1));
	QCOMPARE(days.back().value, day(2050, 6, 11));

	auto months = timeRangeToBins(day(2050, 2, 1), day(2050, 6, 30));
	checkIncreasing(months);
	QCOMPARE(months.front().value, day(2050, 2, 1));
	QCOMPARE(months.back().value, day(2050, 7, 1));

	auto years = timeRangeToBins(day(2040, 1, 1), day(2045, 6, 30));
	checkIncreasing(years);
	QCOMPARE(years.front().value, day(2040, 1, 1));
	QCOMPARE(years.back().value, day(2046, 1, 1));
}

// The axis must contain every dive, including one in the afternoon of
// the last day. Dive times are days since 1970, so noon is .5.
static void checkContains(double from, double to)
{
	auto bins = timeRangeToBins(from, to);
	checkIncreasing(bins);
	QVERIFY2(bins.front().value <= from,
		 qPrintable(QString("first boundary %1 is after first dive %2").arg(bins.front().value).arg(from)));
	QVERIFY2(bins.back().value > to,
		 qPrintable(QString("last boundary %1 is not after last dive %2").arg(bins.back().value).arg(to)));
}

void TestDateAxis::testLatestDiveInsideAxis()
{
	// Yearly, monthly and daily bins ending in the afternoon of 2099-12-31.
	checkContains(day(2097, 1, 1) + 0.5, day(2099, 12, 31) + 0.5);
	checkContains(day(2099, 9, 1) + 0.5, day(2099, 12, 31) + 0.5);
	checkContains(day(2099, 12, 20) + 0.5, day(2099, 12, 31) + 0.5);
	// The same for the last day of a month and year that are in range.
	checkContains(day(2020, 1, 1) + 0.5, day(2023, 12, 31) + 0.75);
	checkContains(day(2023, 3, 1) + 0.5, day(2023, 6, 30) + 0.75);
	checkContains(day(2023, 6, 1) + 0.5, day(2023, 6, 30) + 0.75);
}

void TestDateAxis::testEpochZero()
{
	// utc_mkdate() treats a timestamp of 0 as "no date". The axis must
	// not: a single dive at 00:00 on 1970-01-02 widens the day range to
	// start at exactly 1970-01-01 00:00, which is 0.0.
	auto days = timeRangeToBins(1.0, 1.0);
	QCOMPARE((int)days.size(), 4); // 1 to 4 January 1970
	QCOMPARE(days.front().name, QString("1970"));
	QCOMPARE(days.front().value, 0.0);
	QCOMPARE(days.back().value, 3.0);

	// Month and year bins starting at 0.0.
	auto months = timeRangeToBins(0.0, day(1970, 4, 1));
	QCOMPARE((int)months.size(), 5); // January to May 1970
	QCOMPARE(months.front().value, 0.0);
	QCOMPARE(months.back().value, day(1970, 5, 1));

	auto years = timeRangeToBins(0.0, day(1972, 6, 1));
	QCOMPARE((int)years.size(), 4); // 1970 to 1973
	QCOMPARE(years.front().value, 0.0);
	QCOMPARE(years.back().value, day(1973, 1, 1));

	// A range that starts just before 1970.
	checkContains(-0.5, 1.5);
	QCOMPARE((int)timeRangeToBins(-0.5, 1.5).size(), 4); // 31 Dec 1969 to 3 Jan 1970
}

void TestDateAxis::testSameValuesAsDateToDouble()
{
	// Dives are placed at their time in days since 1970, which is what
	// date_to_double() returns. Walk 1971-2099 in windows of day bins and
	// check that every boundary is exactly one day after the previous.
	for (double from = day(1971, 1, 1); from < day(2099, 11, 1); from += 40.0) {
		auto bins = timeRangeToBins(from, from + 39.0);
		QCOMPARE(bins.front().value, from);
		for (size_t i = 0; i < bins.size(); ++i)
			QCOMPARE(bins[i].value, from + i);
	}
	// Month boundaries of every month in 1971-2099 are on the 1st.
	for (int year = 1971; year <= 2099; ++year) {
		auto bins = timeRangeToBins(day(year, 1, 1), day(year, 12, 31));
		QCOMPARE((int)bins.size(), 13);
		for (int month = 0; month < 12; ++month)
			QCOMPARE(bins[month].value, date_to_double(year, month, 1));
	}
}

QTEST_GUILESS_MAIN(TestDateAxis)

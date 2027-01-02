// SPDX-License-Identifier: GPL-2.0
#include "teststrtod.h"
#include "core/subsurface-string.h"

void TestStrtod::testHugeExponent()
{
	// An exponent above 308 is clamped at 308, however many digits it has
	QCOMPARE(ascii_strtod("1e309", nullptr), ascii_strtod("1e308", nullptr));
	QCOMPARE(ascii_strtod("1e2147483648", nullptr), ascii_strtod("1e308", nullptr));
	QCOMPARE(ascii_strtod("1e4294967297", nullptr), ascii_strtod("1e308", nullptr));
	QCOMPARE(ascii_strtod("1e-4294967297", nullptr), ascii_strtod("1e-308", nullptr));
	QCOMPARE(permissive_strtod("0,5e99999999999", nullptr), permissive_strtod("0,5e308", nullptr));
}

void TestStrtod::testEndPointer()
{
	const char *text = "1e2147483648 m";
	const char *end = nullptr;
	ascii_strtod(text, &end);
	QCOMPARE(end, text + 12);
}

QTEST_GUILESS_MAIN(TestStrtod)

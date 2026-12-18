// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef TESTTIME_H
#define TESTTIME_H

#include "testbase.h"

class TestTime : public TestBase {
	Q_OBJECT
private slots:
	void testBefore2030();
	void testAfter2029();
	void testLeapDays();
	void testTwoDigitYears();
	void testRoundTrip();
	void testOutOfRange();
};

#endif

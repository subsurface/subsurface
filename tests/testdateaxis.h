// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef TESTDATEAXIS_H
#define TESTDATEAXIS_H

#include "testbase.h"

class TestDateAxis : public TestBase {
	Q_OBJECT
private slots:
	void testYearlyBinsEndOf2099();
	void testMonthlyBinsEndOf2099();
	void testDailyBinsEndOf2099();
	void testAfter2038();
	void testLatestDiveInsideAxis();
	void testEpochZero();
	void testSameValuesAsDateToDouble();
};

#endif

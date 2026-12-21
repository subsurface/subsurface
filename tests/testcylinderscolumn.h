// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef TESTCYLINDERSCOLUMN_H
#define TESTCYLINDERSCOLUMN_H
#include "testbase.h"
#include <QLocale>

class TestCylindersColumn : public TestBase {
	Q_OBJECT
private slots:
	void init();
	void cleanup();
	void testEmpty();
	void testSingleCylinder();
	void testFallbackLabels();
	void testCollapseSameTypeAndMix();
	void testGroupingIndependentOfUnits();
	void testOrderByOxygenThenSize();
	void testUnusedCylinderIncluded();
	void testColumnPosition();
	void testDisplayAndSort();
private:
	QLocale savedLocale; // the default locale before each test
};
#endif

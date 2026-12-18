// SPDX-License-Identifier: GPL-2.0
#ifndef TESTSTRTOD_H
#define TESTSTRTOD_H

#include "testbase.h"

class TestStrtod : public TestBase {
	Q_OBJECT
private slots:
	void testHugeExponent();
	void testEndPointer();
};

#endif

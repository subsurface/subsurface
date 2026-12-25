// SPDX-License-Identifier: GPL-2.0
#ifndef TESTEDITSENSORS_H
#define TESTEDITSENSORS_H

#include <QtTest>

// Tests for Command::editSensors(). This test links the real undo commands (as opposed to the
// stubs used by most other tests) and therefore does not use TestBase.
class TestEditSensors : public QObject {
	Q_OBJECT
private slots:
	void initTestCase();
	void init();
	void cleanup();

	void moveSensorSingleDc();
	void moveSensorSharedCylinderTwoDcs();
	void moveSensorUndoRedo();
	void unmapSensor();
	void unmapSensorTwoDcs();
	void unrelatedCylindersAndManualPressuresKept();
};

#endif // TESTEDITSENSORS_H

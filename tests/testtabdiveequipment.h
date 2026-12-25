// SPDX-License-Identifier: GPL-2.0
#ifndef TESTTABDIVEEQUIPMENT_H
#define TESTTABDIVEEQUIPMENT_H

#include <QtTest>

class TestTabDiveEquipment : public QObject {
	Q_OBJECT
private slots:
	void initTestCase();
	void init();
	void testSensorEditShowsCylinderOfRestoredPressures();
	void testSensorEditHidesCylinderWithoutPressures();
	void testSensorEditOfOtherComputerReconcilesRows();
	void testSensorEditOfOtherComputerKeepsPressuresOfDisplayedOne();
	void testCylinderRemovalFixupShowsCylinder();
};

#endif

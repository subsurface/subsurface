// SPDX-License-Identifier: GPL-2.0
#ifndef TESTMERGE_H
#define TESTMERGE_H

#include "testbase.h"

class TestMerge : public TestBase {
	Q_OBJECT
private slots:
	void initTestCase();
	void cleanup();

	void testMergeEmpty();
	void testMergeBackwards();
	void testReimportDoesNotReplaceUnchangedDives();
	void testMergeWeights();
	void testWriteCylinderChanges(); // AI-generated (Claude)
	void testPreferDownloadedCylindersKeepsCcrOxygen();
	void testPreferDownloadedCylindersKeepsCcrStart(); // AI-generated (Claude)
	void testMergeKeepsExplicitCcrStart(); // AI-generated (Claude)
	void testPreferDownloadedCylindersUnprovenCcrDiluent(); // AI-generated (Claude)
	void testPreferDownloadedCylindersKeepsGasChanges();
	void testPreferDownloadedCylinders();
	void testPreferDownloadedCylindersByTank();
	void testPreferDownloadedCylindersTankWithoutEvidence();
	void testPreferDownloadedCylindersUnprovenSidemount(); // AI-generated (Claude)
	void testPreferDownloadedCylindersImportFlag();
	void testPreferDownloadedCylindersPressures(); // AI-generated (Claude)
	void testPreferDownloadedCylindersClosestReadings(); // AI-generated (Claude)
	void testPreferDownloadedCylindersSidemountPair(); // AI-generated (Claude)
};

#endif

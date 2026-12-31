// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef TESTCOMMUNITYSITELINKS_H
#define TESTCOMMUNITYSITELINKS_H

#include <QtTest>

// The undo commands that link a dive site to a community site and update it
// from one. This test links the real undo commands (as opposed to the stubs
// used by most other tests) and therefore does not use TestBase.
class TestCommunitySiteLinks : public QObject {
	Q_OBJECT
private slots:
	void initTestCase();
	void init();
	void cleanup();

	void testSitesCanShareALink();
	void testUnlinkingLeavesTheOthersLinked();
	void testUpdateIsOneUndoStep();
	void testMergeKeepsTheLink();
	void testMergeKeepsASharedLink();
	void testFindsSitesAtTheSamePlace();
	void testGroupsLocationsByPlace();
};

#endif

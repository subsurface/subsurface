// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef TESTOSMDIVESITES_H
#define TESTOSMDIVESITES_H

#include "testbase.h"

class TestOsmDiveSites : public TestBase {
	Q_OBJECT
private slots:
	void initTestCase();
	void testReadsSites();
	void testDescribesSites();
	void testSkipsUnusableFeatures();
	void testRejectsWhatIsNotAFeatureCollection();
	void testFetchesTheDataBranch();
	void testReadsNothingBeforeTheFirstFetch();
};

#endif

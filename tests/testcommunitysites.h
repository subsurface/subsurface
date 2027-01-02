// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef TESTCOMMUNITYSITES_H
#define TESTCOMMUNITYSITES_H

#include "testbase.h"

class TestCommunitySites : public TestBase {
	Q_OBJECT
private slots:
	void initTestCase();
	void testReadsSites();
	void testDescribesSites();
	void testCallsSitesByWhatTheyHave();
	void testFindsTheNearestDiveSite();
	void testSkipsUnusableFeatures();
	void testRejectsWhatIsNotAFeatureCollection();
	void testSourcesNameTheirLinks();
	void testShortNamesAreNotShared();
	void testOnlyDiveSitesCanBePicked();
	void testHintsLinkToTheMappingPage();
	void testFetchesABranch();
	void testWaitsLongerAfterEachFailure();
	void testReadsNothingBeforeTheFirstFetch();
	void testKeepsSourcesInTheSettings();
	void testReadsPastedLinks();
	void testKeepsTheLinkInTheLog();
	void testOffersOnlyWhatTheSiteHas();
	void testShowsOnlyWhatIsInView();
	void testAttractionsNeverHideSites();
	void testDescribesInMappersWords();
	void testHintsAreNotGivenNames();
	void testComparesALinkedSite();
};

#endif

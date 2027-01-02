// SPDX-License-Identifier: GPL-2.0
#include "testdivefilter.h"
#include "core/dive.h"
#include "core/divefilter.h"
#include "core/divelog.h"
#include "core/divesite.h"
#include "core/filterconstraint.h"
#include "core/pref.h"

void TestDiveFilter::testDiveSiteFilterInvalidDives()
{
	prefs = default_prefs;
	divelog.clear();

	dive_site *siteA = divelog.sites.create("Site Alpha");
	dive_site *siteB = divelog.sites.create("Site Beta");

	// Dive 1: valid dive at Site Alpha
	auto d1 = std::make_unique<dive>();
	d1->number = 1;
	d1->when = 1000;
	d1->dive_site = siteA;
	d1->invalid = false;
	dive *pD1 = divelog.dives.register_dive(std::move(d1));

	// Dive 2: invalid dive at Site Alpha (regression target for PR #5055)
	auto d2 = std::make_unique<dive>();
	d2->number = 2;
	d2->when = 2000;
	d2->dive_site = siteA;
	d2->invalid = true;
	dive *pD2 = divelog.dives.register_dive(std::move(d2));

	// Dive 3: valid dive at Site Beta
	auto d3 = std::make_unique<dive>();
	d3->number = 3;
	d3->when = 3000;
	d3->dive_site = siteB;
	d3->invalid = false;
	dive *pD3 = divelog.dives.register_dive(std::move(d3));

	QCOMPARE(divelog.dives.size(), 3);

	// Initially enable display_invalid_dives so all 3 dives are shown in unfiltered state
	prefs.display_invalid_dives = true;
	DiveFilter *filter = DiveFilter::instance();
	filter->reset();
	QCOMPARE(filter->shownDives(), 3);
	QVERIFY(!pD1->hidden_by_filter);
	QVERIFY(!pD2->hidden_by_filter);
	QVERIFY(!pD3->hidden_by_filter);

	filter->startFilterDiveSites({ siteA });
	QVERIFY(filter->diveSiteMode());

	// Scenario 1: prefs.display_invalid_dives is true.
	// When display_invalid_dives is enabled, invalid dive at Site Alpha (pD2) is shown.
	prefs.display_invalid_dives = true;
	filter->updateAll();
	QVERIFY(!pD1->hidden_by_filter); // site matches -> shown
	QVERIFY(!pD2->hidden_by_filter); // site matches, invalid & display_invalid_dives=true -> shown
	QVERIFY(pD3->hidden_by_filter);  // site does not match -> hidden
	QCOMPARE(filter->shownDives(), 2);

	// Scenario 2: prefs.display_invalid_dives is false (default).
	// With pD2 currently shown, calling updateAll() with display_invalid_dives=false
	// actively filters and hides pD2, verifying that updateAll() performs the hiding.
	prefs.display_invalid_dives = false;
	filter->updateAll();
	QVERIFY(!pD1->hidden_by_filter); // site matches, valid -> shown
	QVERIFY(pD2->hidden_by_filter);  // site matches, invalid & display_invalid_dives=false -> hidden
	QVERIFY(pD3->hidden_by_filter);  // site does not match -> hidden
	QCOMPARE(filter->shownDives(), 1);

	// Scenario 3: prefs.display_invalid_dives toggled back to true.
	// With pD2 currently hidden, calling updateAll() with display_invalid_dives=true
	// actively reveals pD2, verifying that updateAll() performs the reveal path.
	prefs.display_invalid_dives = true;
	filter->updateAll();
	QVERIFY(!pD1->hidden_by_filter);
	QVERIFY(!pD2->hidden_by_filter);
	QVERIFY(pD3->hidden_by_filter);
	QCOMPARE(filter->shownDives(), 2);

	// Scenario 4: Verify incremental update() toggles invalid dive visibility
	// First hide pD2 (currently visible from Scenario 3) to test that update() actively hides it
	prefs.display_invalid_dives = false;
	filter->update({ pD2 });
	QVERIFY(pD2->hidden_by_filter);
	QCOMPARE(filter->shownDives(), 1);

	// Next reveal pD2 back using incremental update() to test that update() actively reveals it
	prefs.display_invalid_dives = true;
	filter->update({ pD2 });
	QVERIFY(!pD2->hidden_by_filter);
	QCOMPARE(filter->shownDives(), 2);

	// Cleanup
	filter->stopFilterDiveSites();
	QVERIFY(!filter->diveSiteMode());
	divelog.clear();
	prefs = default_prefs;
	filter->reset();
	QCOMPARE(filter->shownDives(), 0);
}

QTEST_GUILESS_MAIN(TestDiveFilter)

// AI-generated (Claude)
// The dive mode constraint matches the overall dive mode of a dive, not the mode of
// its first dive computer.
void TestDiveFilter::testDiveModeFilterUsesOverallMode()
{
	prefs = default_prefs;
	divelog.clear();

	// Overall mode CCR, first dive computer OC
	auto a = std::make_unique<dive>();
	a->when = 1000;
	a->dcs[0].divemode = OC;
	a->divemode = CCR;
	dive *ccrOverall = divelog.dives.register_dive(std::move(a));

	// Overall mode OC, first dive computer CCR (and a second one that is OC)
	auto b = std::make_unique<dive>();
	b->when = 2000;
	b->dcs[0].divemode = CCR;
	b->dcs.emplace_back().divemode = OC;
	b->divemode = OC;
	dive *ocOverall = divelog.dives.register_dive(std::move(b));

	// Single dive computer, no explicit overall mode: the mode of the dive computer
	auto c = std::make_unique<dive>();
	c->when = 3000;
	c->dcs[0].divemode = PSCR;
	dive *derived = divelog.dives.register_dive(std::move(c));
	QCOMPARE(derived->divemode, UNDEF_COMP_TYPE);

	filter_constraint ccr(FILTER_CONSTRAINT_DIVE_MODE);
	filter_constraint_set_multiple_choice(ccr, 1ULL << CCR);
	QVERIFY(filter_constraint_match_dive(ccr, ccrOverall));
	QVERIFY(!filter_constraint_match_dive(ccr, ocOverall));
	QVERIFY(!filter_constraint_match_dive(ccr, derived));

	filter_constraint oc(FILTER_CONSTRAINT_DIVE_MODE);
	filter_constraint_set_multiple_choice(oc, 1ULL << OC);
	QVERIFY(!filter_constraint_match_dive(oc, ccrOverall));
	QVERIFY(filter_constraint_match_dive(oc, ocOverall));

	filter_constraint pscr(FILTER_CONSTRAINT_DIVE_MODE);
	filter_constraint_set_multiple_choice(pscr, 1ULL << PSCR);
	QVERIFY(filter_constraint_match_dive(pscr, derived));
}

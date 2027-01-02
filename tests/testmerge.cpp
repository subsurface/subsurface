// SPDX-License-Identifier: GPL-2.0
#include "testmerge.h"
#include "core/device.h"
#include "core/dive.h" // for save_dives()
#include "core/divelog.h"
#include "core/divesite.h"
#include "core/equipment.h"
#include "core/file.h"
#include "core/sample.h"
#include "core/trip.h"
#include "core/pref.h"
#include <QTextStream>
#include <vector>

void TestMerge::initTestCase()
{
	TestBase::initTestCase();
	prefs = default_prefs;
}

void TestMerge::cleanup()
{
	clear_dive_file_data();
}

void TestMerge::testMergeEmpty()
{
	/*
	 * check that we correctly merge mixed cylinder dives
	 */
	struct divelog log;
	QCOMPARE(parse_file(SUBSURFACE_TEST_DATA "/dives/test47.xml", &log), 0);
	divelog.add_imported_dives(log, import_flags::merge_all_trips);
	QCOMPARE(parse_file(SUBSURFACE_TEST_DATA "/dives/test48.xml", &log), 0);
	divelog.add_imported_dives(log, import_flags::merge_all_trips);
	QCOMPARE(save_dives("./testmerge47+48.ssrf"), 0);
	QFile org(SUBSURFACE_TEST_DATA "/dives/test47+48.xml");
	org.open(QFile::ReadOnly);
	QFile out("./testmerge47+48.ssrf");
	out.open(QFile::ReadOnly);
	QTextStream orgS(&org);
	QTextStream outS(&out);
	QStringList readin = orgS.readAll().split("\n");
	QStringList written = outS.readAll().split("\n");
	while (readin.size() && written.size())
		QCOMPARE(written.takeFirst().trimmed(), readin.takeFirst().trimmed());
}

void TestMerge::testMergeBackwards()
{
	/*
	 * check that we correctly merge mixed cylinder dives
	 */
	struct divelog log;
	QCOMPARE(parse_file(SUBSURFACE_TEST_DATA "/dives/test48.xml", &log), 0);
	divelog.add_imported_dives(log, import_flags::merge_all_trips);
	QCOMPARE(parse_file(SUBSURFACE_TEST_DATA "/dives/test47.xml", &log), 0);
	divelog.add_imported_dives(log, import_flags::merge_all_trips);
	QCOMPARE(save_dives("./testmerge47+48.ssrf"), 0);
	QFile org(SUBSURFACE_TEST_DATA "/dives/test48+47.xml");
	org.open(QFile::ReadOnly);
	QFile out("./testmerge47+48.ssrf");
	out.open(QFile::ReadOnly);
	QTextStream orgS(&org);
	QTextStream outS(&out);
	QStringList readin = orgS.readAll().split("\n");
	QStringList written = outS.readAll().split("\n");
	while (readin.size() && written.size())
		QCOMPARE(written.takeFirst().trimmed(), readin.takeFirst().trimmed());
}

void TestMerge::testReimportDoesNotReplaceUnchangedDives()
{
	struct divelog log;
	QCOMPARE(parse_file(SUBSURFACE_TEST_DATA "/dives/test47.xml", &log), 0);
	divelog.add_imported_dives(log, import_flags::merge_all_trips);
	QCOMPARE(static_cast<int>(divelog.dives.size()), 1);

	QCOMPARE(parse_file(SUBSURFACE_TEST_DATA "/dives/test47.xml", &log), 0);
	auto result = divelog.process_imported_dives(log, import_flags::merge_all_trips);
	QCOMPARE(static_cast<int>(result.dives_to_add.size()), 0);
	QCOMPARE(static_cast<int>(result.dives_to_remove.size()), 0);

	QCOMPARE(parse_file(SUBSURFACE_TEST_DATA "/dives/test47.xml", &log), 0);
	log.dives.front()->notes = "Changed during import";
	result = divelog.process_imported_dives(log, import_flags::merge_all_trips);
	QCOMPARE(static_cast<int>(result.dives_to_add.size()), 1);
	QCOMPARE(static_cast<int>(result.dives_to_remove.size()), 1);

	QCOMPARE(parse_file(SUBSURFACE_TEST_DATA "/dives/test47.xml", &log), 0);
	auto new_dive = std::make_unique<dive>(*log.dives.front());
	new_dive->when += 24 * 60 * 60;
	new_dive->dcs[0].when += 24 * 60 * 60;
	log.dives.put(std::move(new_dive));
	result = divelog.process_imported_dives(log, import_flags::merge_all_trips);
	QCOMPARE(static_cast<int>(result.dives_to_add.size()), 1);
	QCOMPARE(static_cast<int>(result.dives_to_remove.size()), 0);
}

void TestMerge::testMergeWeights()
{
	// Helper lambda to make a weightsystem_t
	auto make_ws = [](int grams, const char *description) -> weightsystem_t {
		return weightsystem_t { weight_t{ .grams = grams }, std::string(description), false };
	};

	// Helper lambda to count occurrences of a weightsystem in a table
	auto count_ws = [](const weightsystem_table &table, const weightsystem_t &ws) {
		return static_cast<int>(std::count(table.begin(), table.end(), ws));
	};

	// --- Test 1: Bug #4888 ---
	// Both dives have 3×1kg "Weight" → merged should have exactly 3, not 1.
	{
		dive a, b;
		for (int i = 0; i < 3; i++) {
			a.weightsystems.push_back(make_ws(1000, "belt"));
			b.weightsystems.push_back(make_ws(1000, "belt"));
		}
		auto merged = dive::create_merged_dive(a, b, 0, false);
		QCOMPARE(count_ws(merged->weightsystems, make_ws(1000, "belt")), 3);
		QCOMPARE(static_cast<int>(merged->weightsystems.size()), 3);
	}

	// --- Test 2: A has more than B ---
	// A: 3×1kg, B: 2×1kg → merged: 3×1kg (take max)
	{
		dive a, b;
		for (int i = 0; i < 3; i++)
			a.weightsystems.push_back(make_ws(1000, "belt"));
		for (int i = 0; i < 2; i++)
			b.weightsystems.push_back(make_ws(1000, "belt"));
		auto merged = dive::create_merged_dive(a, b, 0, false);
		QCOMPARE(count_ws(merged->weightsystems, make_ws(1000, "belt")), 3);
		QCOMPARE(static_cast<int>(merged->weightsystems.size()), 3);
	}

	// --- Test 3: B has more than A ---
	// A: 1×1kg, B: 3×1kg → merged: 3×1kg (take max)
	{
		dive a, b;
		a.weightsystems.push_back(make_ws(1000, "belt"));
		for (int i = 0; i < 3; i++)
			b.weightsystems.push_back(make_ws(1000, "belt"));
		auto merged = dive::create_merged_dive(a, b, 0, false);
		QCOMPARE(count_ws(merged->weightsystems, make_ws(1000, "belt")), 3);
		QCOMPARE(static_cast<int>(merged->weightsystems.size()), 3);
	}

	// --- Test 4: Distinct weights from each dive are all kept ---
	// A: 1×2kg ankle, B: 1×3kg belt → merged: both
	{
		dive a, b;
		a.weightsystems.push_back(make_ws(2000, "ankle"));
		b.weightsystems.push_back(make_ws(3000, "belt"));
		auto merged = dive::create_merged_dive(a, b, 0, false);
		QCOMPARE(count_ws(merged->weightsystems, make_ws(2000, "ankle")), 1);
		QCOMPARE(count_ws(merged->weightsystems, make_ws(3000, "belt")), 1);
		QCOMPARE(static_cast<int>(merged->weightsystems.size()), 2);
	}

	// --- Test 5: Mixed – A has 1×1kg + 1×2kg, B has 2×1kg ---
	// Merged: 2×1kg + 1×2kg (the 1kg count is max(1,2)=2; 2kg is unique to A)
	{
		dive a, b;
		a.weightsystems.push_back(make_ws(1000, "belt"));
		a.weightsystems.push_back(make_ws(2000, "belt"));
		b.weightsystems.push_back(make_ws(1000, "belt"));
		b.weightsystems.push_back(make_ws(1000, "belt"));
		auto merged = dive::create_merged_dive(a, b, 0, false);
		QCOMPARE(count_ws(merged->weightsystems, make_ws(1000, "belt")), 2);
		QCOMPARE(count_ws(merged->weightsystems, make_ws(2000, "belt")), 1);
		QCOMPARE(static_cast<int>(merged->weightsystems.size()), 3);
	}

	// --- Test 6: One dive has no weights ---
	// A: 2×1kg, B: empty → merged: 2×1kg
	{
		dive a, b;
		a.weightsystems.push_back(make_ws(1000, "belt"));
		a.weightsystems.push_back(make_ws(1000, "belt"));
		auto merged = dive::create_merged_dive(a, b, 0, false);
		QCOMPARE(count_ws(merged->weightsystems, make_ws(1000, "belt")), 2);
		QCOMPARE(static_cast<int>(merged->weightsystems.size()), 2);
	}

	// --- Test 7: Both dives have no weights ---
	{
		dive a, b;
		auto merged = dive::create_merged_dive(a, b, 0, false);
		QCOMPARE(static_cast<int>(merged->weightsystems.size()), 0);
	}
}

// AI-generated (Claude)
// Helpers for the overall dive mode tests: dives with one dive computer per
// given mode. Every dive computer is distinct (model, device id) so that
// merging joins them instead of treating them as the same device. Dives get an
// OC and a diluent cylinder, so that CCR dive computers do not raise a warning.
static std::unique_ptr<dive> makeModeDive(timestamp_t when, std::initializer_list<divemode_t> modes)
{
	static uint32_t next_id = 1;
	auto d = std::make_unique<dive>();
	d->when = when;
	d->dcs.clear();
	for (divemode_t mode: modes) {
		d->dcs.emplace_back();
		divecomputer &dc = d->dcs.back();
		dc.divemode = mode;
		dc.when = when;
		dc.model = "Model" + std::to_string(next_id);
		dc.deviceid = next_id++;
		dc.duration = 100_sec;
		dc.maxdepth = 10_m;
		for (int i = 0; i < 10; ++i) {
			sample s;
			s.time = duration_t { .seconds = i * 10 };
			s.depth = depth_t { .mm = 10000 + static_cast<int32_t>(next_id) * 100 }; // distinct samples: identical DCs would be merged as duplicates
			dc.samples.push_back(s);
		}
	}
	d->cylinders.push_back(cylinder_t());
	d->cylinders.push_back(cylinder_t());
	d->cylinders.back().cylinder_use = DILUENT;
	return d;
}

// All test dives have the same start time, so merge_dives() merges with offset 0, like an import would.
static std::unique_ptr<dive> mergeTwo(const dive &a, const dive &b)
{
	return divelog.dives.merge_dives({ const_cast<dive *>(&a), const_cast<dive *>(&b) }).dive;
}

static std::vector<divemode_t> dcModes(const dive &d)
{
	std::vector<divemode_t> res;
	for (const divecomputer &dc: d.dcs)
		res.push_back(dc.divemode);
	return res;
}

void TestMerge::testMergeRecomputesOverallDivemode()
{
	using Modes = std::vector<divemode_t>;

	// One OC and one CCR dive computer: tie, the first dive computer wins
	auto oc = makeModeDive(1000, { OC });
	auto ccr = makeModeDive(1000, { CCR });
	// The source values differ from the dive computers and from each other,
	// to show that neither is carried over.
	oc->divemode = FREEDIVE;
	ccr->divemode = PSCR;
	auto merged = mergeTwo(*oc, *ccr);
	QCOMPARE(dcModes(*merged), Modes({ OC, CCR }));
	QCOMPARE(merged->divemode, OC);

	// Same pair the other way round
	merged = mergeTwo(*ccr, *oc);
	QCOMPARE(dcModes(*merged), Modes({ CCR, OC }));
	QCOMPARE(merged->divemode, CCR);

	// Merging a third CCR dive: 2:1 for CCR, even though the first DC is OC
	auto ocFirst = mergeTwo(*oc, *ccr);
	ocFirst->divemode = OC; // user-set value that disagrees with the majority after the next merge
	auto ccr2 = makeModeDive(1000, { CCR });
	merged = mergeTwo(*ocFirst, *ccr2);
	QCOMPARE(dcModes(*merged), Modes({ OC, CCR, CCR }));
	QCOMPARE(merged->divemode, CCR);

	// The same through the multi-dive entry point used by the merge command
	auto a = makeModeDive(1000, { OC });
	auto b = makeModeDive(1000, { CCR });
	auto c = makeModeDive(1000, { CCR });
	a->divemode = OC;
	auto result = divelog.dives.merge_dives({ a.get(), b.get(), c.get() });
	QCOMPARE(dcModes(*result.dive), Modes({ OC, CCR, CCR }));
	QCOMPARE(result.dive->divemode, CCR);

	// Import path: try_to_merge() of an imported dive into an existing one
	// (fixup_dive() fills in depth and duration, which likely_same() needs)
	auto existing = makeModeDive(1000, { CCR, CCR });
	auto imported = makeModeDive(1000, { OC });
	existing->fixup_dive();
	imported->fixup_dive();
	existing->divemode = OC;
	auto tried = divelog.dives.try_to_merge(*existing, *imported, false);
	QVERIFY(tried);
	QCOMPARE(dcModes(*tried), Modes({ CCR, CCR, OC }));
	QCOMPARE(tried->divemode, CCR);
}

void TestMerge::testDeleteDivecomputerRecomputesOverallDivemode()
{
	using Modes = std::vector<divemode_t>;

	auto d = makeModeDive(1000, { OC, CCR, CCR });
	d->divemode = OC; // user-set, disagrees with the majority
	auto res = divelog.dives.clone_delete_divecomputer(*d, 1);
	QCOMPARE(dcModes(*res), Modes({ OC, CCR }));
	QCOMPARE(res->divemode, OC);	// 1:1 tie, first DC wins

	res = divelog.dives.clone_delete_divecomputer(*d, 0);
	QCOMPARE(dcModes(*res), Modes({ CCR, CCR }));
	QCOMPARE(res->divemode, CCR);	// replaces the user-set OC

	// The original is left alone
	QCOMPARE(dcModes(*d), Modes({ OC, CCR, CCR }));
	QCOMPARE(d->divemode, OC);

	// Nothing is deleted from a single-DC dive: the overall mode is preserved
	auto single = makeModeDive(1000, { OC });
	single->divemode = FREEDIVE;
	res = divelog.dives.clone_delete_divecomputer(*single, 0);
	QCOMPARE(dcModes(*res), Modes({ OC }));
	QCOMPARE(res->divemode, FREEDIVE);
}

void TestMerge::testSplitDivecomputerRecomputesOverallDivemode()
{
	using Modes = std::vector<divemode_t>;

	auto d = makeModeDive(1000, { OC, CCR, CCR });
	d->divemode = FREEDIVE; // user-set, matches neither half
	auto [first, second] = divelog.dives.split_divecomputer(*d, 0);
	QVERIFY(first);
	QVERIFY(second);
	QCOMPARE(dcModes(*first), Modes({ CCR, CCR }));
	QCOMPARE(first->divemode, CCR);
	QCOMPARE(dcModes(*second), Modes({ OC }));
	QCOMPARE(second->divemode, OC);

	// Splitting off a CCR leaves a 1:1 tie for the remaining dive computers
	auto halves = divelog.dives.split_divecomputer(*d, 2);
	QVERIFY(halves[0]);
	QVERIFY(halves[1]);
	QCOMPARE(dcModes(*halves[0]), Modes({ OC, CCR }));
	QCOMPARE(halves[0]->divemode, OC);
	QCOMPARE(dcModes(*halves[1]), Modes({ CCR }));
	QCOMPARE(halves[1]->divemode, CCR);

	// Original is left alone
	QCOMPARE(dcModes(*d), Modes({ OC, CCR, CCR }));
	QCOMPARE(d->divemode, FREEDIVE);
}

void TestMerge::testTimeSplitAndMoveToFrontKeepOverallDivemode()
{
	using Modes = std::vector<divemode_t>;

	// Time-based split: the set of dive computers is unchanged in each half
	auto d = makeModeDive(1000, { OC, CCR, CCR });
	d->divemode = FREEDIVE; // user-set, disagrees with the majority
	dive *registered = divelog.dives.register_dive(std::move(d));
	auto halves = divelog.dives.split_dive_at_time(*registered, 50_sec);
	QVERIFY(halves[0]);
	QVERIFY(halves[1]);
	for (auto &half: halves) {
		QCOMPARE(dcModes(*half), Modes({ OC, CCR, CCR }));
		QCOMPARE(half->divemode, FREEDIVE);
	}

	// Moving a dive computer to the front only reorders; the user value stays
	// even though the tie rule would now give another result
	auto e = makeModeDive(1000, { OC, CCR });
	e->divemode = OC;
	auto moved = clone_make_first_dc(*e, 1);
	QCOMPARE(dcModes(*moved), Modes({ CCR, OC }));
	QCOMPARE(moved->divemode, OC);
	QCOMPARE(moved->majority_dc_divemode(), CCR);
}

QTEST_GUILESS_MAIN(TestMerge)

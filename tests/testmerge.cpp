// SPDX-License-Identifier: GPL-2.0
#include "testmerge.h"
#include "core/device.h"
#include "core/dive.h" // for save_dives()
#include "core/divelog.h"
#include "core/divecomputer.h"
#include "core/divesite.h"
#include "core/equipment.h"
#include "core/event.h"
#include "core/tanksensormapping.h"
#include "core/file.h"
#include "core/trip.h"
#include "core/pref.h"
#include "core/cylinderchanges.h"
#include "core/sample.h"
#include <QTextStream>
#include <algorithm>
#include <QDir>
#include <QTemporaryDir>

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
/**
 * @brief testPreferDownloadedCylindersKeepsCcrOxygen checks that a re-download
 * with "prefer downloaded" keeps the oxygen cylinder of a CCR dive computer that
 * survives the merge, although the CCR uses it without a gas change or sensor
 */
void TestMerge::testPreferDownloadedCylindersKeepsCcrOxygen()
{
	auto make_cyl = [](int o2_percent, const char *description, int size_ml, enum cylinderuse use) {
		cylinder_t cyl;
		cyl.gasmix.o2.permille = o2_percent * 10;
		cyl.type.description = description;
		cyl.type.size.mliter = size_ml;
		cyl.cylinder_use = use;
		return cyl;
	};

	// Old dive: a bailout tank logged by an OC computer, and the oxygen
	// cylinder of a CCR, which the OC computer doesn't know about
	dive a;
	a.dcs[0].model = "Perdix AI";
	a.dcs[0].deviceid = 1234;
	divecomputer ccr;
	ccr.model = "CCR controller";
	ccr.deviceid = 5678;
	ccr.divemode = CCR;
	ccr.when = 1700000000; // so that it isn't taken for the same data as the download
	a.dcs.push_back(std::move(ccr));
	a.cylinders.push_back(make_cyl(32, "AL80", 11100, OC_GAS));
	a.cylinders.push_back(make_cyl(100, "O2 3l", 3000, OXYGEN));

	// New download from the OC computer: only the bailout tank
	dive b;
	b.dcs[0].model = "Perdix AI";
	b.dcs[0].deviceid = 1234;
	b.dcs[0].when = 1700000060;
	b.cylinders.push_back(make_cyl(32, "", 0, OC_GAS));

	auto merged = dive::create_merged_dive(a, b, 0, true, true);
	QCOMPARE(static_cast<int>(merged->dcs.size()), 2);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 2);
	QCOMPARE(merged->cylinders[0].type.description, std::string("AL80"));
	QCOMPARE(merged->cylinders[1].cylinder_use, OXYGEN);
	QCOMPARE(merged->cylinders[1].type.description, std::string("O2 3l"));
}

// AI-generated (Claude)
/**
 * @brief testPreferDownloadedCylindersKeepsGasChanges checks that a re-download
 * with "prefer downloaded" that puts a tank on another gas mix doesn't change
 * the gas mix of a gas change to that tank on another dive computer
 */
// AI-generated (Claude)
/**
 * @brief testPreferDownloadedCylindersKeepsCcrStart checks that a CCR that
 * survives the merge keeps its diluent, and still starts on it, when the
 * cylinders are taken from a re-download of another dive computer and the
 * cylinders before the diluent move
 */
void TestMerge::testPreferDownloadedCylindersKeepsCcrStart()
{
	auto make_cyl = [](int o2_percent, const char *description, enum cylinderuse use) {
		cylinder_t cyl;
		cyl.gasmix.o2.permille = o2_percent * 10;
		cyl.type.description = description;
		cyl.cylinder_use = use;
		return cyl;
	};

	// Old dive: an OC computer, and a CCR without gas changes, which starts
	// on its diluent
	dive a;
	a.dcs[0].model = "Perdix AI";
	a.dcs[0].deviceid = 1234;
	divecomputer ccr;
	ccr.model = "CCR controller";
	ccr.deviceid = 5678;
	ccr.divemode = CCR;
	ccr.when = 1700000000; // so that it isn't taken for the same data as the download
	a.dcs.push_back(std::move(ccr));
	a.cylinders.push_back(make_cyl(100, "O2 3l", OXYGEN));
	a.cylinders.push_back(make_cyl(21, "Dil 3l", DILUENT));
	a.cylinders.push_back(make_cyl(21, "AL80", OC_GAS));

	// New download from the OC computer: only the bailout tank
	dive b;
	b.dcs[0].model = "Perdix AI";
	b.dcs[0].deviceid = 1234;
	b.dcs[0].when = 1700000060;
	b.cylinders.push_back(make_cyl(21, "", OC_GAS));

	auto merged = dive::create_merged_dive(a, b, 0, true, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 3);
	QCOMPARE(merged->cylinders[0].type.description, std::string("AL80"));
	int diluent = get_cylinder_idx_by_use(*merged, DILUENT);
	QVERIFY(diluent >= 0);
	QCOMPARE(merged->cylinders[diluent].type.description, std::string("Dil 3l"));
	QVERIFY(get_cylinder_idx_by_use(*merged, OXYGEN) >= 0);

	// The CCR doesn't get a gas change to another cylinder at the start
	auto ccr_it = std::find_if(merged->dcs.begin(), merged->dcs.end(),
				   [](const divecomputer &dc) { return dc.divemode == CCR; });
	QVERIFY(ccr_it != merged->dcs.end());
	for (const struct event &ev: ccr_it->events)
		QVERIFY(!ev.is_gaschange() || ev.gas.index == diluent);
}

// AI-generated (Claude)
/**
 * @brief testMergeKeepsExplicitCcrStart checks that merging doesn't give a dive
 * computer a second gas change at the start if one already says which cylinder it
 * starts on
 * Two gas changes at the same time are saved in their order, but read back in
 * the other order, so after reopening the log the dive computer would start on
 * the added one.
 */
void TestMerge::testMergeKeepsExplicitCcrStart()
{
	auto make_cyl = [](int o2_percent, int he_percent, const char *description, enum cylinderuse use) {
		cylinder_t cyl;
		cyl.gasmix.o2.permille = o2_percent * 10;
		cyl.gasmix.he.permille = he_percent * 10;
		cyl.type.description = description;
		cyl.cylinder_use = use;
		return cyl;
	};

	// Old dive: an OC computer, and a CCR whose gas change at the start says it
	// starts on its 15/46 diluent
	dive a;
	a.dcs[0].model = "Perdix AI";
	a.dcs[0].deviceid = 1234;
	divecomputer ccr;
	ccr.model = "CCR controller";
	ccr.deviceid = 5678;
	ccr.divemode = CCR;
	ccr.when = 1700000000; // so that it isn't taken for the same data as the download
	a.dcs.push_back(std::move(ccr));
	a.cylinders.push_back(make_cyl(100, 0, "O2 3l", OXYGEN));
	a.cylinders.push_back(make_cyl(15, 46, "Dil 3l", DILUENT));
	add_gas_switch_event(&a, &a.dcs[1], 0, 1);

	// New download, with a diluent of its own, which comes first after the merge
	dive b;
	b.dcs[0].model = "Perdix AI";
	b.dcs[0].deviceid = 1234;
	b.dcs[0].when = 1700000060;
	b.cylinders.push_back(make_cyl(21, 0, "", DILUENT));

	auto merged = dive::create_merged_dive(a, b, 0, true, true);
	auto ccr_it = std::find_if(merged->dcs.begin(), merged->dcs.end(),
				   [](const divecomputer &dc) { return dc.divemode == CCR; });
	QVERIFY(ccr_it != merged->dcs.end());
	int at_start = 0;
	for (const struct event &ev: ccr_it->events) {
		if (ev.is_gaschange() && ev.time.seconds == 0)
			at_start++;
	}
	QCOMPARE(at_start, 1);
	QCOMPARE(merged->get_gasmix_at_time(*ccr_it, duration_t{ .seconds = 0 }).he.permille, 460);

	// Read the events back as loading a log does, and check again
	std::vector<struct event> events = std::move(ccr_it->events);
	ccr_it->events.clear();
	for (const struct event &ev: events)
		add_event_to_dc(&*ccr_it, ev);
	QCOMPARE(merged->get_gasmix_at_time(*ccr_it, duration_t{ .seconds = 0 }).he.permille, 460);
}

// AI-generated (Claude)
/**
 * @brief testPreferDownloadedCylindersUnprovenCcrDiluent checks that a CCR still
 * starts on the downloaded diluent, if its tank keeps the existing gas mix
 * A CCR without a gas change at the start starts on its first diluent, here not
 * the first cylinder. The tank with the transmitter has the readings of the
 * existing diluent, but no pressure drop proves the downloaded gas mix for it, so
 * it keeps the existing one, and the downloaded one gets a cylinder of its own.
 */
void TestMerge::testPreferDownloadedCylindersUnprovenCcrDiluent()
{
	auto make_cyl = [](int o2_percent, int he_percent, enum cylinderuse use) {
		cylinder_t cyl;
		cyl.gasmix.o2.permille = o2_percent * 10;
		cyl.gasmix.he.permille = he_percent * 10;
		cyl.cylinder_use = use;
		return cyl;
	};
	// The diluent tank's readings, on sensor 0: 5 bar, too little to prove a gas
	auto add_samples = [](divecomputer &dc) {
		for (int i = 0; i < 2; i++) {
			sample s;
			s.time.seconds = i * 1800;
			s.depth.mm = 30000;
			s.sensor[0] = 1;
			s.pressure[0].mbar = i ? 195000 : 200000;
			dc.samples.push_back(s);
		}
	};

	dive a;
	a.dcs[0].model = "Perdix 2";
	a.dcs[0].deviceid = 1234;
	a.dcs[0].divemode = CCR;
	a.cylinders.push_back(make_cyl(100, 0, OXYGEN));
	a.cylinders.push_back(make_cyl(21, 35, DILUENT));
	add_samples(a.dcs[0]);

	dive b;
	b.dcs[0].model = "Perdix 2";
	b.dcs[0].deviceid = 1234;
	b.dcs[0].divemode = CCR;
	b.cylinders.push_back(make_cyl(100, 0, OXYGEN));
	b.cylinders.push_back(make_cyl(10, 50, DILUENT));
	add_samples(b.dcs[0]);

	auto merged = dive::create_merged_dive(a, b, 0, true, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 3);
	QCOMPARE(merged->cylinders[1].gasmix.he.permille, 350);
	QCOMPARE(merged->cylinders[2].gasmix.he.permille, 500);
	struct gasmix start = merged->get_gasmix_at_time(merged->dcs[0], duration_t{ .seconds = 0 });
	QCOMPARE(start.o2.permille, 100);
	QCOMPARE(start.he.permille, 500);
}

void TestMerge::testPreferDownloadedCylindersKeepsGasChanges()
{
	auto make_cyl = [](int o2_percent, const char *description, int size_ml) {
		cylinder_t cyl;
		cyl.gasmix.o2.permille = o2_percent * 10;
		cyl.type.description = description;
		cyl.type.size.mliter = size_ml;
		return cyl;
	};
	// Two samples with readings of a tank on sensor 0
	auto add_samples = [](dive &d, divecomputer &dc, int start, int end) {
		d.cylinders[0].sample_start.mbar = start;
		d.cylinders[0].sample_end.mbar = end;
		for (int i = 0; i < 2; i++) {
			sample s;
			s.time.seconds = i * 600;
			s.depth.mm = 10000;
			s.sensor[0] = 0;
			s.pressure[0].mbar = i ? end : start;
			dc.samples.push_back(s);
		}
	};

	// Old dive: an earlier import put the tank with the transmitter on EAN50,
	// and a second dive computer switched to EAN50, on that cylinder.
	dive a;
	a.dcs[0].model = "Perdix 2";
	a.dcs[0].deviceid = 1234;
	divecomputer other;
	other.model = "Petrel";
	other.deviceid = 5678;
	other.when = 1700000000; // so that it isn't taken for the same data as the download
	a.dcs.push_back(std::move(other));
	a.cylinders.push_back(make_cyl(50, "AL80", 11100));
	add_samples(a, a.dcs[0], 210000, 150000);
	add_gas_switch_event(&a, &a.dcs[1], 30, 0);

	// New download: the tank was breathed on air.
	dive b;
	b.dcs[0].model = "Perdix 2";
	b.dcs[0].deviceid = 1234;
	b.dcs[0].when = 1700000060;
	b.cylinders.push_back(make_cyl(0, "", 0));
	add_samples(b, b.dcs[0], 210000, 150000);

	// The tank keeps its type and is on air now, and the other dive computer
	// still switches to EAN50, on the existing cylinder.
	clear_cylinder_changes();
	auto merged = dive::create_merged_dive(a, b, 0, true, true);
	QCOMPARE(static_cast<int>(merged->dcs.size()), 2);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 2);
	QCOMPARE(merged->cylinders[0].gasmix.o2.permille, 0);
	QCOMPARE(merged->cylinders[0].type.description, std::string("AL80"));
	const divecomputer &kept = merged->dcs[1];
	QCOMPARE(kept.model, std::string("Petrel"));
	auto gas_change = std::find_if(kept.events.begin(), kept.events.end(),
				       [](const struct event &ev) { return ev.is_gaschange(); });
	QVERIFY(gas_change != kept.events.end());
	QCOMPARE(gas_change->gas.index, 1);
	QCOMPARE(merged->cylinders[1].gasmix.o2.permille, 500);

	// The list of changes shows where the tank went.
	QCOMPARE(static_cast<int>(get_cylinder_changes().size()), 1);
	const std::string &change = get_cylinder_changes()[0];
	QVERIFY(change.find("Before: EAN50 AL80 (now Air)") != std::string::npos);
	QVERIFY(change.find("After: Air AL80, EAN50 AL80") != std::string::npos);
	QVERIFY(cylinder_changes_text().find(change) != std::string::npos);

	// The same goes for a cylinder's use: a CCR keeps its oxygen cylinder,
	// although the download has the tank as an open circuit one.
	dive ccr_dive;
	ccr_dive.dcs[0].model = "Perdix 2";
	ccr_dive.dcs[0].deviceid = 1234;
	divecomputer ccr;
	ccr.model = "CCR controller";
	ccr.deviceid = 5678;
	ccr.divemode = CCR;
	ccr.when = 1700000000;
	ccr_dive.dcs.push_back(std::move(ccr));
	ccr_dive.cylinders.push_back(make_cyl(100, "O2 3l", 3000));
	ccr_dive.cylinders[0].cylinder_use = OXYGEN;
	add_samples(ccr_dive, ccr_dive.dcs[0], 200000, 150000);

	dive oc_download;
	oc_download.dcs[0].model = "Perdix 2";
	oc_download.dcs[0].deviceid = 1234;
	oc_download.dcs[0].when = 1700000060;
	oc_download.cylinders.push_back(make_cyl(99, "", 0));
	add_samples(oc_download, oc_download.dcs[0], 200000, 150000);

	auto ccr_merged = dive::create_merged_dive(ccr_dive, oc_download, 0, true, true);
	QCOMPARE(static_cast<int>(ccr_merged->cylinders.size()), 2);
	QCOMPARE(ccr_merged->cylinders[0].cylinder_use, OC_GAS);
	QCOMPARE(ccr_merged->cylinders[0].type.description, std::string("O2 3l"));
	QCOMPARE(ccr_merged->cylinders[1].cylinder_use, OXYGEN);

	// The list of changes shows the change of use
	const std::string &use_change = get_cylinder_changes().back();
	QVERIFY2(use_change.find("(oxygen) (now ") != std::string::npos, use_change.c_str());
	QVERIFY2(use_change.find("OC-gas)") != std::string::npos, use_change.c_str());
}

// AI-generated (Claude)
// A re-download with "prefer downloaded" should take the cylinder list from
// the download, keep the user's cylinder type on matching gases, and drop
// leftover cylinders that only the replaced dive computer referred to.
void TestMerge::testPreferDownloadedCylinders()
{
	auto make_cyl = [](int o2_percent, const char *description, int size_ml) {
		cylinder_t cyl;
		cyl.gasmix.o2.permille = o2_percent * 10;
		cyl.type.description = description;
		cyl.type.size.mliter = size_ml;
		return cyl;
	};

	// Old dive: a messy earlier import from the same computer.
	dive a;
	a.dcs[0].model = "Perdix AI";
	a.dcs[0].deviceid = 1234;
	a.cylinders.push_back(make_cyl(99, "", 0));	   // switched-off gas
	a.cylinders.push_back(make_cyl(32, "AL80", 11100)); // user-entered type
	a.cylinders.push_back(make_cyl(51, "", 0));	   // switched-off gas

	// New download: one gas, two sidemount tanks.
	dive b;
	b.dcs[0].model = "Perdix AI";
	b.dcs[0].deviceid = 1234;
	b.cylinders.push_back(make_cyl(32, "", 0));
	b.cylinders.push_back(make_cyl(32, "", 0));

	clear_cylinder_changes();
	auto merged = dive::create_merged_dive(a, b, 0, true, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 2);
	QCOMPARE(merged->cylinders[0].gasmix.o2.permille, 320);
	QCOMPARE(merged->cylinders[0].type.description, std::string("AL80"));
	QCOMPARE(merged->cylinders[0].type.size.mliter, 11100);
	QCOMPARE(merged->cylinders[1].gasmix.o2.permille, 320);
	QCOMPARE(merged->cylinders[1].type.description, std::string());
	QCOMPARE(static_cast<int>(merged->dcs.size()), 1);
	// The change is listed, with the gases that were removed
	QCOMPARE(static_cast<int>(get_cylinder_changes().size()), 1);
	const std::string &change = get_cylinder_changes()[0];
	QVERIFY(change.find("Before: Oxygen (no size) (removed), EAN32 AL80, EAN51 (no size) (removed)") != std::string::npos);
	QVERIFY(change.find("After: EAN32 AL80, EAN32 (no size)") != std::string::npos);
	// Merging the same cylinders again changes nothing, and lists nothing
	clear_cylinder_changes();
	dive same = *merged;
	auto unchanged = dive::create_merged_dive(same, b, 0, true, true);
	QCOMPARE(static_cast<int>(unchanged->cylinders.size()), 2);
	QCOMPARE(static_cast<int>(get_cylinder_changes().size()), 0);

	// Without "prefer downloaded", the old cylinders are all kept, and nothing is listed.
	auto kept = dive::create_merged_dive(a, b, 0, false);
	QCOMPARE(static_cast<int>(kept->cylinders.size()), 4);
	QCOMPARE(static_cast<int>(get_cylinder_changes().size()), 0);

	// A download without any cylinder data keeps the existing cylinders.
	dive c;
	c.dcs[0].model = "Perdix AI";
	c.dcs[0].deviceid = 1234;
	auto fallback = dive::create_merged_dive(a, c, 0, true, true);
	QCOMPARE(static_cast<int>(fallback->cylinders.size()), 3);

	// Oxygen entered as 100% and downloaded as 99% keeps its type, and as it
	// is "Oxygen" either way, the dive isn't listed.
	dive o2_old, o2_new;
	o2_old.dcs[0] = a.dcs[0];
	o2_new.dcs[0] = b.dcs[0];
	o2_old.cylinders.push_back(make_cyl(100, "S40", 5700));
	o2_new.cylinders.push_back(make_cyl(99, "", 0));
	clear_cylinder_changes();
	auto o2 = dive::create_merged_dive(o2_old, o2_new, 0, true, true);
	QCOMPARE(static_cast<int>(o2->cylinders.size()), 1);
	QCOMPARE(o2->cylinders[0].gasmix.o2.permille, 990);
	QCOMPARE(o2->cylinders[0].type.description, std::string("S40"));
	QCOMPARE(static_cast<int>(get_cylinder_changes().size()), 0);

	// Without taking the downloaded cylinders, "prefer downloaded" merges them
	// as it always did: all of them are kept, and nothing is listed.
	clear_cylinder_changes();
	auto old_way = dive::create_merged_dive(a, b, 0, true, false);
	QCOMPARE(static_cast<int>(old_way->cylinders.size()), 4);
	QCOMPARE(static_cast<int>(get_cylinder_changes().size()), 0);
}

// AI-generated (Claude)
/**
 * @brief testPreferDownloadedCylindersByTank checks that a re-download with
 * "prefer downloaded" carries a cylinder's type over to the cylinder with the same
 * tank readings, even if the gas mix differs, and to a gas mix within 1%
 */
void TestMerge::testPreferDownloadedCylindersByTank()
{
	auto make_cyl = [](int o2_permille, const char *description, int size_ml) {
		cylinder_t cyl;
		cyl.gasmix.o2.permille = o2_permille;
		cyl.type.description = description;
		cyl.type.size.mliter = size_ml;
		return cyl;
	};
	// Two samples with readings of two tanks, on sensors 0 and 1, and the
	// readings on the cylinders, as fixing up the dive sets them
	auto add_samples = [](dive &d, int start0, int end0, int start1, int end1) {
		d.cylinders[0].sample_start.mbar = start0;
		d.cylinders[0].sample_end.mbar = end0;
		d.cylinders[1].sample_start.mbar = start1;
		d.cylinders[1].sample_end.mbar = end1;
		divecomputer &dc = d.dcs[0];
		for (int i = 0; i < 2; i++) {
			sample s;
			s.time.seconds = i * 60;
			s.depth.mm = 10000;
			s.sensor[0] = 0;
			s.pressure[0].mbar = i ? end0 : start0;
			s.sensor[1] = 1;
			s.pressure[1].mbar = i ? end1 : start1;
			dc.samples.push_back(s);
		}
	};

	// Old dive: an earlier import put the first sidemount tank on EAN50, the
	// user entered the sizes, and oxygen as 100%.
	dive a;
	a.dcs[0].model = "Perdix 2";
	a.dcs[0].deviceid = 1234;
	a.cylinders.push_back(make_cyl(500, "D12 left", 12200));
	a.cylinders.push_back(make_cyl(0, "D12 right", 12200));
	a.cylinders.push_back(make_cyl(1000, "AL40", 5700));
	add_samples(a, 210000, 90000, 213000, 116000);

	// New download: both tanks on air, then EAN50 and 99% oxygen without tanks.
	dive b;
	b.dcs[0].model = "Perdix 2";
	b.dcs[0].deviceid = 1234;
	b.cylinders.push_back(make_cyl(0, "", 0));
	b.cylinders.push_back(make_cyl(0, "", 0));
	b.cylinders.push_back(make_cyl(500, "", 0));
	b.cylinders.push_back(make_cyl(990, "", 0));
	add_samples(b, 210000, 90000, 213000, 116000);

	auto merged = dive::create_merged_dive(a, b, 0, true, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 4);
	QCOMPARE(merged->cylinders[0].gasmix.o2.permille, 0);
	QCOMPARE(merged->cylinders[0].type.description, std::string("D12 left"));
	QCOMPARE(merged->cylinders[1].gasmix.o2.permille, 0);
	QCOMPARE(merged->cylinders[1].type.description, std::string("D12 right"));
	QCOMPARE(merged->cylinders[2].gasmix.o2.permille, 500);
	QCOMPARE(merged->cylinders[2].type.description, std::string());
	QCOMPARE(merged->cylinders[3].gasmix.o2.permille, 990);
	QCOMPARE(merged->cylinders[3].type.description, std::string("AL40"));
	QCOMPARE(merged->cylinders[3].type.size.mliter, 5700);

	// The tank sensor mappings say which cylinder each transmitter is on. In
	// this old dive, the user put the first transmitter on the second
	// cylinder and the second on the first, so each type goes to the
	// downloaded cylinder of its transmitter, not of its position.
	dive swapped;
	swapped.dcs[0].model = "Perdix 2";
	swapped.dcs[0].deviceid = 1234;
	swapped.cylinders.push_back(make_cyl(0, "D12 on T2", 12200));
	swapped.cylinders.push_back(make_cyl(0, "AL80 on T1", 11100));
	add_samples(swapped, 210000, 90000, 213000, 116000);
	swapped.dcs[0].tank_sensor_mappings = { { 0, 1 }, { 1, 0 } };

	dive two_tanks;
	two_tanks.dcs[0].model = "Perdix 2";
	two_tanks.dcs[0].deviceid = 1234;
	two_tanks.cylinders.push_back(make_cyl(0, "", 0));
	two_tanks.cylinders.push_back(make_cyl(0, "", 0));
	add_samples(two_tanks, 210000, 90000, 213000, 116000);

	merged = dive::create_merged_dive(swapped, two_tanks, 0, true, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 2);
	QCOMPARE(merged->cylinders[0].type.description, std::string("AL80 on T1"));
	QCOMPARE(merged->cylinders[0].type.size.mliter, 11100);
	QCOMPARE(merged->cylinders[1].type.description, std::string("D12 on T2"));
	QCOMPARE(merged->cylinders[1].type.size.mliter, 12200);
}

// AI-generated (Claude)
/**
 * @brief testPreferDownloadedCylindersTankWithoutEvidence checks that a re-download
 * with "prefer downloaded" doesn't move a cylinder's type to another gas mix by its
 * tank readings, if the tank's pressure didn't drop on the downloaded gas mix
 * The dive computer gives the tank the first gas mix in its list, EAN50, but the
 * diver breathed air from it, so the gas mix is likely just positional.
 */
// AI-generated (Claude)
/**
 * @brief TestMerge::testWriteCylinderChanges checks that each list of cylinder
 * changes gets a file of its own, even when several are written in the same
 * second, that each file has the whole list, and that nothing is left behind
 * when the directory can't be written to
 */
void TestMerge::testWriteCylinderChanges()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	clear_cylinder_changes();
	QCOMPARE(write_cylinder_changes(dir.path().toStdString()), std::string());

	add_cylinder_change("Dive #1: Before: AL80 After: D12");
	std::vector<std::string> paths;
	for (int i = 0; i < 3; i++)
		paths.push_back(write_cylinder_changes(dir.path().toStdString()));
	QCOMPARE(static_cast<int>(QDir(dir.path()).entryList(QDir::Files).size()), 3);
	for (const std::string &path: paths) {
		QFile f(QString::fromStdString(path));
		QVERIFY(f.open(QIODevice::ReadOnly | QIODevice::Text));
		QCOMPARE(f.readAll().toStdString(), cylinder_changes_text());
	}

	QString missing = dir.path() + "/does-not-exist";
	QCOMPARE(write_cylinder_changes(missing.toStdString()), std::string());
	QCOMPARE(static_cast<int>(QDir(dir.path()).entryList(QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot).size()), 3);
	clear_cylinder_changes();
}

void TestMerge::testPreferDownloadedCylindersTankWithoutEvidence()
{
	auto make_cyl = [](int o2_permille, const char *description, int size_ml) {
		cylinder_t cyl;
		cyl.gasmix.o2.permille = o2_permille;
		cyl.type.description = description;
		cyl.type.size.mliter = size_ml;
		return cyl;
	};
	// Two samples with readings of the first tank, on sensor 0
	auto add_samples = [](dive &d, int start, int end) {
		d.cylinders[0].sample_start.mbar = start;
		d.cylinders[0].sample_end.mbar = end;
		for (int i = 0; i < 2; i++) {
			sample s;
			s.time.seconds = i * 60;
			s.depth.mm = 10000;
			s.sensor[0] = 0;
			s.pressure[0].mbar = i ? end : start;
			d.dcs[0].samples.push_back(s);
		}
	};

	// Old dive: air in the tank with the transmitter, and an EAN50 stage
	dive a;
	a.dcs[0].model = "Perdix 2";
	a.dcs[0].deviceid = 1234;
	a.cylinders.push_back(make_cyl(0, "D12", 12200));
	a.cylinders.push_back(make_cyl(500, "AL80", 11100));
	add_samples(a, 210000, 150000);
	add_gas_switch_event(&a, &a.dcs[0], 30, 1);

	// New download: the transmitter's tank on EAN50, the first gas mix of the
	// dive computer, and air without a tank, breathed from the start
	dive b;
	b.dcs[0].model = "Perdix 2";
	b.dcs[0].deviceid = 1234;
	b.cylinders.push_back(make_cyl(500, "", 0));
	b.cylinders.push_back(make_cyl(0, "", 0));
	add_samples(b, 210000, 150000);
	add_gas_switch_event(&b, &b.dcs[0], 0, 1);

	// The tank keeps air and its type, as EAN50 isn't proven for it. EAN50 gets
	// a cylinder of its own, which takes the stage's type, and air without a
	// tank stays, as the download breathed it from the start.
	auto merged = dive::create_merged_dive(a, b, 0, true, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 3);
	QCOMPARE(merged->cylinders[0].gasmix.o2.permille, 0);
	QCOMPARE(merged->cylinders[0].type.description, std::string("D12"));
	QCOMPARE(merged->cylinders[0].type.size.mliter, 12200);
	QCOMPARE(merged->cylinders[1].gasmix.o2.permille, 0);
	QCOMPARE(merged->cylinders[1].type.description, std::string());
	QCOMPARE(merged->cylinders[2].gasmix.o2.permille, 500);
	QCOMPARE(merged->cylinders[2].type.description, std::string("AL80"));
	QCOMPARE(merged->cylinders[2].type.size.mliter, 11100);
	// The tank's readings stay on the tank
	QCOMPARE(merged->dcs[0].samples[0].sensor[0], 0);
}

// AI-generated (Claude)
/**
 * @brief testPreferDownloadedCylindersUnprovenSidemount checks, with the numbers
 * of a real dive, that a sidemount tank whose downloaded gas mix isn't proven
 * keeps its gas mix and size, and that the download's gas changes go to a
 * cylinder of their own
 * The pair of 12.2 l tanks on air has transmitters T1 and T2, and the EAN50 stage
 * has none. T1 dropped about as much while the dive computer was on EAN50 as on
 * air, so the guess doesn't link it, and the download puts it on EAN50, the first
 * gas mix of the dive computer.
 */
void TestMerge::testPreferDownloadedCylindersUnprovenSidemount()
{
	auto make_cyl = [](int o2_permille, int size_ml) {
		cylinder_t cyl;
		cyl.gasmix.o2.permille = o2_permille;
		cyl.type.size.mliter = size_ml;
		return cyl;
	};
	// T1: 210 bar, 40 bar on air until the switch to EAN50 at 33:30, then 50 bar
	// more. T2: 209 bar, 140 bar on air, then nothing.
	auto add_samples = [](dive &d) {
		for (int t = 0; t <= 4400; t += 60) {
			sample s;
			s.time.seconds = t;
			s.depth.mm = 20000;
			int on_air = std::clamp(t - 440, 0, 2010 - 440);
			int after = std::max(t - 2010, 0);
			s.sensor[0] = 0;
			s.pressure[0].mbar = 210000 - 40000 * on_air / (2010 - 440) - 50000 * after / (4400 - 2010);
			s.sensor[1] = 1;
			s.pressure[1].mbar = 209000 - 140000 * on_air / (2010 - 440);
			d.dcs[0].samples.push_back(s);
		}
	};

	// Old dive: as the diver fixed it
	dive a;
	a.dcs[0].model = "Perdix 2";
	a.dcs[0].deviceid = 1234;
	a.cylinders.push_back(make_cyl(0, 12200));
	a.cylinders.push_back(make_cyl(0, 12200));
	a.cylinders.push_back(make_cyl(500, 11100));
	add_samples(a);
	add_gas_switch_event(&a, &a.dcs[0], 2010, 2);

	// New download: T1 on EAN50 by its position, T2 on air
	dive b;
	b.dcs[0].model = "Perdix 2";
	b.dcs[0].deviceid = 1234;
	b.cylinders.push_back(make_cyl(500, 0));
	b.cylinders.push_back(make_cyl(0, 0));
	b.cylinders[0].depth.mm = 21000; // the switch depth the download worked out for EAN50
	add_samples(b);
	add_gas_switch_event(&b, &b.dcs[0], 10, 0);
	add_gas_switch_event(&b, &b.dcs[0], 440, 1);
	add_gas_switch_event(&b, &b.dcs[0], 2010, 0);

	clear_cylinder_changes();
	auto merged = dive::create_merged_dive(a, b, 0, true, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 3);
	QCOMPARE(merged->cylinders[0].gasmix.o2.permille, 0);
	QCOMPARE(merged->cylinders[0].type.size.mliter, 12200);
	QCOMPARE(merged->cylinders[1].gasmix.o2.permille, 0);
	QCOMPARE(merged->cylinders[1].type.size.mliter, 12200);
	QCOMPARE(merged->cylinders[2].gasmix.o2.permille, 500);
	QCOMPARE(merged->cylinders[2].type.size.mliter, 11100);
	// The switch depth goes with EAN50, and the tank on air has none
	QCOMPARE(merged->cylinders[0].depth.mm, 0);
	QCOMPARE(merged->cylinders[2].depth.mm, 21000);
	// The switches to EAN50 go to the stage, the one to air to T2's tank
	std::vector<std::pair<int, int>> switches;
	for (const struct event &ev: merged->dcs[0].events) {
		if (ev.is_gaschange())
			switches.emplace_back(ev.time.seconds, ev.gas.index);
	}
	QCOMPARE(switches, (std::vector<std::pair<int, int>> { { 10, 2 }, { 440, 1 }, { 2010, 2 } }));
	// Nothing changed for the diver, so the dive isn't listed
	QCOMPARE(static_cast<int>(get_cylinder_changes().size()), 0);
}


// AI-generated (Claude)
/**
 * @brief testPreferDownloadedCylindersImportFlag checks that downloading a dive
 * again only takes its cylinders with import_flags::prefer_imported_cylinders,
 * and otherwise merges them as before
 */
void TestMerge::testPreferDownloadedCylindersImportFlag()
{
	auto make_dive = [](std::vector<int> o2_percents) {
		auto d = std::make_unique<dive>();
		d->when = d->dcs[0].when = 1700000000;
		d->duration = d->dcs[0].duration = duration_t{ .seconds = 3600 };
		d->maxdepth = d->dcs[0].maxdepth = depth_t{ .mm = 30000 };
		d->dcs[0].model = "Perdix AI";
		d->dcs[0].deviceid = 1234;
		for (int o2: o2_percents) {
			cylinder_t cyl;
			cyl.gasmix.o2.permille = o2 * 10;
			d->cylinders.push_back(cyl);
		}
		return d;
	};
	struct divelog log;
	log.dives.put(make_dive({ 21, 50 }));
	divelog.add_imported_dives(log, import_flags::merge_all_trips);
	QCOMPARE(static_cast<int>(divelog.dives.size()), 1);

	// "Always prefer downloaded dives" on its own keeps the existing cylinders too.
	log.dives.put(make_dive({ 32 }));
	auto result = divelog.process_imported_dives(log, import_flags::is_downloaded | import_flags::prefer_imported);
	QCOMPARE(static_cast<int>(result.dives_to_add.size()), 1);
	QCOMPARE(static_cast<int>(result.dives_to_add[0]->cylinders.size()), 3);
	QCOMPARE(static_cast<int>(get_cylinder_changes().size()), 0);

	// With the cylinders of the download, only the downloaded one is left, and the change is listed.
	log.dives.put(make_dive({ 32 }));
	result = divelog.process_imported_dives(log, import_flags::is_downloaded | import_flags::prefer_imported |
						     import_flags::prefer_imported_cylinders);
	QCOMPARE(static_cast<int>(result.dives_to_add.size()), 1);
	QCOMPARE(static_cast<int>(result.dives_to_add[0]->cylinders.size()), 1);
	QCOMPARE(result.dives_to_add[0]->cylinders[0].gasmix.o2.permille, 320);
	QCOMPARE(static_cast<int>(get_cylinder_changes().size()), 1);

	// The flag does nothing without prefer_imported.
	log.dives.put(make_dive({ 32 }));
	result = divelog.process_imported_dives(log, import_flags::is_downloaded | import_flags::prefer_imported_cylinders);
	QCOMPARE(static_cast<int>(result.dives_to_add.size()), 1);
	QCOMPARE(static_cast<int>(result.dives_to_add[0]->cylinders.size()), 3);

	// A download merged into a plan doesn't take the cylinders of the plan
	// for those of the download: the cylinders are merged.
	auto same_time = [](dive &d) {
		d.when = d.dcs[0].when = 1700000000;
		d.duration = d.dcs[0].duration = duration_t{ .seconds = 3600 };
		d.maxdepth = d.dcs[0].maxdepth = depth_t{ .mm = 30000 };
	};
	dive plan;
	same_time(plan);
	make_planner_dc(&plan.dcs[0]);
	cylinder_t planned;
	planned.gasmix.o2.permille = 320;
	planned.type.description = "AL80";
	plan.cylinders.push_back(planned);
	dive download;
	same_time(download);
	download.dcs[0].model = "Perdix AI";
	download.dcs[0].deviceid = 1234;
	cylinder_t back_gas;
	back_gas.type.description = "D12";
	download.cylinders.push_back(back_gas);
	download.cylinders.push_back(planned);
	clear_cylinder_changes();
	auto merged = divelog.dives.try_to_merge(plan, download, true, true);
	QVERIFY(merged);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 2);
	QCOMPARE(static_cast<int>(get_cylinder_changes().size()), 0);
}

// AI-generated (Claude)
/**
 * @brief testPreferDownloadedCylindersPressures checks that start and end
 * pressures entered by hand stay if the download has none for the tank, and that
 * the list of changes shows them if the download's readings replace them
 */
void TestMerge::testPreferDownloadedCylindersPressures()
{
	auto make_cyl = [](int o2_permille, const char *description) {
		cylinder_t cyl;
		cyl.gasmix.o2.permille = o2_permille;
		cyl.type.description = description;
		cyl.type.size.mliter = 11100;
		return cyl;
	};

	// A stage without a transmitter, with pressures entered by hand
	dive a;
	a.dcs[0].model = "Perdix 2";
	a.dcs[0].deviceid = 1234;
	a.cylinders.push_back(make_cyl(500, "AL80"));
	a.cylinders[0].start.mbar = 200000;
	a.cylinders[0].end.mbar = 150000;
	dive b;
	b.dcs[0].model = "Perdix 2";
	b.dcs[0].deviceid = 1234;
	b.cylinders.push_back(make_cyl(500, ""));

	clear_cylinder_changes();
	auto merged = dive::create_merged_dive(a, b, 0, true, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 1);
	QCOMPARE(merged->cylinders[0].start.mbar, 200000);
	QCOMPARE(merged->cylinders[0].end.mbar, 150000);
	QCOMPARE(static_cast<int>(get_cylinder_changes().size()), 0);

	// A tank with a transmitter, whose start pressure the user corrected from
	// 200 to 210 bar: the download's readings replace it, and that is listed
	auto add_samples = [](dive &d) {
		d.cylinders[0].sample_start.mbar = 200000;
		d.cylinders[0].sample_end.mbar = 150000;
		for (int i = 0; i < 2; i++) {
			sample s;
			s.time.seconds = i * 1800;
			s.depth.mm = 15000;
			s.sensor[0] = 0;
			s.pressure[0].mbar = i ? 150000 : 200000;
			d.dcs[0].samples.push_back(s);
		}
	};
	dive c;
	c.dcs[0].model = "Perdix 2";
	c.dcs[0].deviceid = 1234;
	c.cylinders.push_back(make_cyl(0, "D12"));
	add_samples(c);
	c.cylinders[0].start.mbar = 210000;
	dive d;
	d.dcs[0].model = "Perdix 2";
	d.dcs[0].deviceid = 1234;
	d.cylinders.push_back(make_cyl(0, ""));
	add_samples(d);

	clear_cylinder_changes();
	auto corrected = dive::create_merged_dive(c, d, 0, true, true);
	QCOMPARE(static_cast<int>(corrected->cylinders.size()), 1);
	QCOMPARE(static_cast<int>(get_cylinder_changes().size()), 1);
	const std::string &change = get_cylinder_changes()[0];
	QVERIFY2(change.find("Before: Air D12 210→150 bar") != std::string::npos, change.c_str());
	QVERIFY2(change.find("After: Air D12 200→150 bar") != std::string::npos, change.c_str());
}

// AI-generated (Claude)
/**
 * @brief testPreferDownloadedCylindersClosestReadings checks that a cylinder's
 * type goes to the downloaded cylinder with the closest readings, if two
 * transmitters' readings are within 1 bar of each other
 */
void TestMerge::testPreferDownloadedCylindersClosestReadings()
{
	auto make_cyl = [](const char *description) {
		cylinder_t cyl;
		cyl.type.description = description;
		cyl.type.size.mliter = 12200;
		return cyl;
	};
	// Readings on sensor 0 for the first cylinder, and on sensor 1 for the second
	auto add_samples = [](dive &d, int start0, int start1) {
		for (int i = 0; i < 2; i++) {
			sample s;
			s.time.seconds = i * 1800;
			s.depth.mm = 15000;
			s.sensor[0] = 0;
			s.pressure[0].mbar = start0 - i * 50000;
			s.sensor[1] = 1;
			s.pressure[1].mbar = start1 - i * 50000;
			d.dcs[0].samples.push_back(s);
		}
	};

	// T2 (201 -> 151 bar) is the first cylinder of the old dive, T1 (200 -> 150
	// bar) the first of the download
	dive a;
	a.dcs[0].model = "Perdix 2";
	a.dcs[0].deviceid = 1234;
	a.cylinders.push_back(make_cyl("T2 tank"));
	a.cylinders.push_back(make_cyl("T1 tank"));
	add_samples(a, 201000, 200000);

	dive b;
	b.dcs[0].model = "Perdix 2";
	b.dcs[0].deviceid = 1234;
	b.cylinders.push_back(make_cyl(""));
	b.cylinders.push_back(make_cyl(""));
	add_samples(b, 200000, 201000);

	auto merged = dive::create_merged_dive(a, b, 0, true, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 2);
	QCOMPARE(merged->cylinders[0].type.description, std::string("T1 tank"));
	QCOMPARE(merged->cylinders[1].type.description, std::string("T2 tank"));
}

// AI-generated (Claude)
/**
 * @brief testPreferDownloadedCylindersSidemountPair checks that the losses of a
 * sidemount pair count together, as when the dive was downloaded
 * Each tank lost 6 bar on air, too little on its own to prove that it was on air,
 * but enough for the pair. An earlier import put the first tank on EAN50.
 */
void TestMerge::testPreferDownloadedCylindersSidemountPair()
{
	auto make_cyl = [](int o2_permille, const char *description) {
		cylinder_t cyl;
		cyl.gasmix.o2.permille = o2_permille;
		cyl.type.description = description;
		cyl.type.size.mliter = 12200;
		return cyl;
	};
	auto add_samples = [](dive &d) {
		for (int t: { 0, 600, 3600 }) {
			sample s;
			s.time.seconds = t;
			s.depth.mm = 15000;
			for (int j = 0; j < 2; j++) {
				s.sensor[j] = j;
				s.pressure[j].mbar = (t < 3600 ? 200000 : 194000) + j * 3000;
			}
			d.dcs[0].samples.push_back(s);
		}
	};

	dive a;
	a.dcs[0].model = "Perdix 2";
	a.dcs[0].deviceid = 1234;
	a.cylinders.push_back(make_cyl(500, "D12 left"));
	a.cylinders.push_back(make_cyl(0, "D12 right"));
	add_samples(a);

	dive b;
	b.dcs[0].model = "Perdix 2";
	b.dcs[0].deviceid = 1234;
	b.cylinders.push_back(make_cyl(0, ""));
	b.cylinders.push_back(make_cyl(0, ""));
	add_samples(b);

	auto merged = dive::create_merged_dive(a, b, 0, true, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 2);
	QCOMPARE(merged->cylinders[0].gasmix.o2.permille, 0);
	QCOMPARE(merged->cylinders[0].type.description, std::string("D12 left"));
	QCOMPARE(merged->cylinders[1].gasmix.o2.permille, 0);
	QCOMPARE(merged->cylinders[1].type.description, std::string("D12 right"));
}

QTEST_GUILESS_MAIN(TestMerge)

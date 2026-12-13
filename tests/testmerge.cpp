// SPDX-License-Identifier: GPL-2.0
#include "testmerge.h"
#include "core/device.h"
#include "core/dive.h" // for save_dives()
#include "core/divelog.h"
#include "core/divesite.h"
#include "core/equipment.h"
#include "core/tanksensormapping.h"
#include "core/file.h"
#include "core/trip.h"
#include "core/pref.h"
#include "core/sample.h"
#include <QTextStream>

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

	auto merged = dive::create_merged_dive(a, b, 0, true);
	QCOMPARE(static_cast<int>(merged->dcs.size()), 2);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 2);
	QCOMPARE(merged->cylinders[0].type.description, std::string("AL80"));
	QCOMPARE(merged->cylinders[1].cylinder_use, OXYGEN);
	QCOMPARE(merged->cylinders[1].type.description, std::string("O2 3l"));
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

	auto merged = dive::create_merged_dive(a, b, 0, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 2);
	QCOMPARE(merged->cylinders[0].gasmix.o2.permille, 320);
	QCOMPARE(merged->cylinders[0].type.description, std::string("AL80"));
	QCOMPARE(merged->cylinders[0].type.size.mliter, 11100);
	QCOMPARE(merged->cylinders[1].gasmix.o2.permille, 320);
	QCOMPARE(merged->cylinders[1].type.description, std::string());
	QCOMPARE(static_cast<int>(merged->dcs.size()), 1);
	// Without "prefer downloaded", the old cylinders are all kept.
	auto kept = dive::create_merged_dive(a, b, 0, false);
	QCOMPARE(static_cast<int>(kept->cylinders.size()), 4);

	// A download without any cylinder data keeps the existing cylinders.
	dive c;
	c.dcs[0].model = "Perdix AI";
	c.dcs[0].deviceid = 1234;
	auto fallback = dive::create_merged_dive(a, c, 0, true);
	QCOMPARE(static_cast<int>(fallback->cylinders.size()), 3);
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

	auto merged = dive::create_merged_dive(a, b, 0, true);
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

	merged = dive::create_merged_dive(swapped, two_tanks, 0, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 2);
	QCOMPARE(merged->cylinders[0].type.description, std::string("AL80 on T1"));
	QCOMPARE(merged->cylinders[0].type.size.mliter, 11100);
	QCOMPARE(merged->cylinders[1].type.description, std::string("D12 on T2"));
	QCOMPARE(merged->cylinders[1].type.size.mliter, 12200);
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

	auto merged = dive::create_merged_dive(a, b, 0, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 1);
	QCOMPARE(merged->cylinders[0].start.mbar, 200000);
	QCOMPARE(merged->cylinders[0].end.mbar, 150000);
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

	auto merged = dive::create_merged_dive(a, b, 0, true);
	QCOMPARE(static_cast<int>(merged->cylinders.size()), 2);
	QCOMPARE(merged->cylinders[0].type.description, std::string("T1 tank"));
	QCOMPARE(merged->cylinders[1].type.description, std::string("T2 tank"));
}

QTEST_GUILESS_MAIN(TestMerge)

// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "testeditsensors.h"
#include "commands/command.h"
#include "core/dive.h"
#include "core/divecomputer.h"
#include "core/equipment.h"
#include "core/pref.h"
#include "core/sample.h"
#include "core/selection.h"
#include "core/tanksensormapping.h"
#if defined(MAP_SUPPORT)
#include "desktop-widgets/mainwindow.h"
#include "desktop-widgets/mapwidget.h"
#endif

#include <algorithm>
#include <memory>
#include <QAction>

namespace {

struct SamplePressures {
	pressure_t start;
	pressure_t end;
	bool operator==(const SamplePressures &o) const
	{
		return start.mbar == o.start.mbar && end.mbar == o.end.mbar;
	}
};

// Three samples at depth, the pressure of the sensor goes from startBar to endBar.
void addSensorSamples(divecomputer &dc, int sensor, int startBar, int endBar)
{
	int pressures[] = { startBar, (startBar + endBar) / 2, endBar };
	for (int i = 0; i < 3; ++i) {
		sample s;
		s.time.seconds = 100 * i;
		s.depth.mm = 10000;
		add_sample_pressure(&s, sensor, pressures[i] * 1000);
		append_sample(s, &dc);
	}
}

// Three cylinders. DC 0 has sensor 1 on 200 -> 100 bar, which is implicitly mapped to cylinder 1.
// Cylinder 0 is the initial gas and thus always used, so the tests move sensors between cylinders 1 and 2.
// With a second DC, its sensor 5 is also mapped to cylinder 1.
std::unique_ptr<dive> createDive(bool secondDc)
{
	auto d = std::make_unique<dive>();
	for (int i = 0; i < 3; ++i)
		d->get_or_create_cylinder(i)->type.description = "cyl" + std::to_string(i);
	addSensorSamples(d->dcs[0], 1, 200, 100);
	if (secondDc) {
		d->dcs.emplace_back();
		addSensorSamples(d->dcs[1], 5, 180, 90);
		d->dcs[1].tank_sensor_mappings = { tank_sensor_mapping { 5, 1 } };
	}
	d->fixup_dive();
	return d;
}

std::vector<SamplePressures> samplePressures(const dive &d)
{
	std::vector<SamplePressures> res;
	for (const auto &cyl: d.cylinders)
		res.push_back({ cyl.sample_start, cyl.sample_end });
	return res;
}

std::vector<std::pair<int, unsigned int>> mappings(const dive &d, int dcNr)
{
	std::vector<std::pair<int, unsigned int>> res;
	for (const auto &m: d.dcs[dcNr].tank_sensor_mappings)
		res.push_back({ m.sensor_id, m.cylinder_index });
	return res;
}

// The sample pressures of a dive that is loaded freshly: derived by the fixup of all dive computers.
std::vector<SamplePressures> reloadedSamplePressures(const dive &d)
{
	dive copy(d);
	for (auto &cyl: copy.cylinders) {
		cyl.sample_start = 0_bar;
		cyl.sample_end = 0_bar;
	}
	copy.fixup_dive();
	return samplePressures(copy);
}

bool isShown(const dive &d, int cylinder)
{
	std::vector<int> shown = shown_cylinders(&d);
	return std::find(shown.begin(), shown.end(), cylinder) != shown.end();
}

pressure_t bar(int b)
{
	pressure_t p;
	p.mbar = b * 1000;
	return p;
}

} // namespace

void TestEditSensors::initTestCase()
{
	Command::init();
}

void TestEditSensors::init()
{
	prefs = default_prefs;
	prefs.include_unused_tanks = false;
	Command::clear();
}

void TestEditSensors::cleanup()
{
	current_dive = nullptr;
	Command::clear();
}

// Moving the sensor away from cylinder 1 clears the pressures there, and the cylinder is not shown any more.
void TestEditSensors::moveSensorSingleDc()
{
	auto d = createDive(false);
	current_dive = d.get();
	QCOMPARE(d->cylinders[1].sample_start.mbar, 200000);
	QCOMPARE(d->cylinders[1].sample_end.mbar, 100000);
	QVERIFY(isShown(*d, 1));
	QVERIFY(!isShown(*d, 2));

	Command::editSensors(2, 1, 0);

	QCOMPARE(d->cylinders[1].sample_start.mbar, 0);
	QCOMPARE(d->cylinders[1].sample_end.mbar, 0);
	QCOMPARE(d->cylinders[2].sample_start.mbar, 200000);
	QCOMPARE(d->cylinders[2].sample_end.mbar, 100000);
	QCOMPARE(d->cylinders[0].sample_start.mbar, 0);
	QVERIFY(!isShown(*d, 1));
	QVERIFY(isShown(*d, 2));
	QVERIFY(samplePressures(*d) == reloadedSamplePressures(*d));
}

// The pressures of cylinder 1 are also provided by the second dive computer: They are kept.
void TestEditSensors::moveSensorSharedCylinderTwoDcs()
{
	auto d = createDive(true);
	current_dive = d.get();
	// First dive computer wins
	QCOMPARE(d->cylinders[1].sample_start.mbar, 200000);
	QCOMPARE(d->cylinders[1].sample_end.mbar, 100000);

	Command::editSensors(2, 1, 0);

	QCOMPARE(d->cylinders[1].sample_start.mbar, 180000);
	QCOMPARE(d->cylinders[1].sample_end.mbar, 90000);
	QCOMPARE(d->cylinders[2].sample_start.mbar, 200000);
	QCOMPARE(d->cylinders[2].sample_end.mbar, 100000);
	QVERIFY(isShown(*d, 1));
	QVERIFY(isShown(*d, 2));
	QVERIFY(samplePressures(*d) == reloadedSamplePressures(*d));

	// Now the sensor of the second dive computer: Nothing provides pressures for cylinder 1 any more.
	Command::editSensors(0, 5, 1);
	QCOMPARE(d->cylinders[1].sample_start.mbar, 0);
	QCOMPARE(d->cylinders[1].sample_end.mbar, 0);
	QCOMPARE(d->cylinders[2].sample_start.mbar, 200000);
	QCOMPARE(d->cylinders[0].sample_start.mbar, 180000);
	QCOMPARE(d->cylinders[0].sample_end.mbar, 90000);
	QVERIFY(!isShown(*d, 1));
	QVERIFY(samplePressures(*d) == reloadedSamplePressures(*d));
}

// Undo and redo restore the exact state from before and after the edit.
void TestEditSensors::moveSensorUndoRedo()
{
	for (bool secondDc: { false, true }) {
		Command::clear();
		auto d = createDive(secondDc);
		current_dive = d.get();
		auto pressuresBefore = samplePressures(*d);
		auto mappingsBefore = mappings(*d, 0);

		Command::editSensors(2, 1, 0);
		auto pressuresAfter = samplePressures(*d);
		auto mappingsAfter = mappings(*d, 0);
		QVERIFY(pressuresAfter != pressuresBefore);
		QVERIFY(mappingsAfter != mappingsBefore);

		std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
		std::unique_ptr<QAction> redo(Command::redoAction(nullptr));
		for (int cycle = 0; cycle < 2; ++cycle) {
			undo->trigger();
			QVERIFY(samplePressures(*d) == pressuresBefore);
			QVERIFY(mappings(*d, 0) == mappingsBefore);
			QVERIFY(isShown(*d, 1));
			QVERIFY(!isShown(*d, 2));

			redo->trigger();
			QVERIFY(samplePressures(*d) == pressuresAfter);
			QVERIFY(mappings(*d, 0) == mappingsAfter);
		}
	}
}

// Removing the sensor of cylinder 1 clears its pressures.
void TestEditSensors::unmapSensor()
{
	auto d = createDive(false);
	current_dive = d.get();
	auto pressuresBefore = samplePressures(*d);
	auto mappingsBefore = mappings(*d, 0);

	Command::editSensors(1, NO_SENSOR, 0);

	QCOMPARE(d->cylinders[1].sample_start.mbar, 0);
	QCOMPARE(d->cylinders[1].sample_end.mbar, 0);
	QVERIFY(!isShown(*d, 1));
	QVERIFY(samplePressures(*d) == reloadedSamplePressures(*d));

	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	std::unique_ptr<QAction> redo(Command::redoAction(nullptr));
	undo->trigger();
	QVERIFY(samplePressures(*d) == pressuresBefore);
	QVERIFY(mappings(*d, 0) == mappingsBefore);
	QVERIFY(isShown(*d, 1));
	redo->trigger();
	QCOMPARE(d->cylinders[1].sample_start.mbar, 0);
	QVERIFY(!isShown(*d, 1));
}

// Removing the sensor on the first dive computer keeps the pressures of the second one.
void TestEditSensors::unmapSensorTwoDcs()
{
	auto d = createDive(true);
	current_dive = d.get();
	auto pressuresBefore = samplePressures(*d);

	Command::editSensors(1, NO_SENSOR, 0);

	QCOMPARE(d->cylinders[1].sample_start.mbar, 180000);
	QCOMPARE(d->cylinders[1].sample_end.mbar, 90000);
	QVERIFY(isShown(*d, 1));
	QVERIFY(samplePressures(*d) == reloadedSamplePressures(*d));

	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	undo->trigger();
	QVERIFY(samplePressures(*d) == pressuresBefore);
}

// Cylinders that are not affected and the manual pressures are not touched.
void TestEditSensors::unrelatedCylindersAndManualPressuresKept()
{
	auto d = createDive(false);
	d->cylinders[1].start = bar(210);
	d->cylinders[1].end = bar(90);
	d->cylinders[0].sample_start = bar(150);
	d->cylinders[0].sample_end = bar(50);
	current_dive = d.get();

	Command::editSensors(2, 1, 0);

	QCOMPARE(d->cylinders[1].start.mbar, 210000);
	QCOMPARE(d->cylinders[1].end.mbar, 90000);
	QCOMPARE(d->cylinders[0].sample_start.mbar, 150000);
	QCOMPARE(d->cylinders[0].sample_end.mbar, 50000);
	// The cylinder has manual pressures: It stays shown, even without sample pressures
	QVERIFY(isShown(*d, 1));
	QCOMPARE(d->cylinders[1].sample_start.mbar, 0);
}

// Stubs for the map widget, which is referenced by subsurface_models_desktop,
// but never used by this test. See testcylindersmodelsensorrefresh.cpp.
#if defined(MAP_SUPPORT)
MapWidget *MapWidget::m_instance = nullptr;

MapWidget *MapWidget::instance()
{
	return m_instance;
}

bool MapWidget::editMode() const
{
	return false;
}

void MapWidget::reload()
{
}

void MapWidget::setSelected(std::vector<dive_site *>)
{
}

MainWindow *MainWindow::instance()
{
	return nullptr;
}
#endif

QTEST_MAIN(TestEditSensors) // QAction (undo and redo) needs a GUI application object

// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "testtabdiveequipment.h"
#include "core/dive.h"
#include "core/divecomputer.h"
#include "core/equipment.h"
#include "core/pref.h"
#include "core/sample.h"
#include "core/subsurface-qt/divelistnotifier.h"
#include "core/tanksensormapping.h"
#include "commands/command.h"
#include "desktop-widgets/tab-widgets/maintab.h"
#include "desktop-widgets/tab-widgets/TabDiveEquipment.h"
#include "qt-models/cylindermodel.h"

#include <QApplication>
#include <QSettings>
#include <QTemporaryDir>
#include <vector>

// Tests for how the Equipment tab reconciles the displayed cylinders when
// the tank sensors of a dive computer are edited. They use the real
// TabDiveEquipment, so that the order in which the tab and its model react to
// DiveListNotifier::diveComputerEdited is the one that users get.

// The sensor that has pressure samples in the dive built below.
static const int PRESSURE_SENSOR_ID = 7;

// Build a dive with five cylinders and a dive computer with pressure samples of
// one sensor. Cylinders 0 and 4 are used because of their pressures. The other
// ones are unused, apart from cylinder 2 once pressures are mapped to it.
static void setupDive(dive &d, int sensorId = PRESSURE_SENSOR_ID)
{
	for (int i = 0; i < 5; ++i)
		d.get_or_create_cylinder(i)->type.description = "cyl" + std::to_string(i);
	for (int i: { 0, 4 }) {
		d.get_cylinder(i)->start = 200_bar;
		d.get_cylinder(i)->end = 100_bar;
	}

	for (int i = 0; i < 2; ++i) {
		sample s;
		s.time.seconds = 60 * (i + 1);
		s.depth = 10_m;
		add_sample_pressure(&s, sensorId, i == 0 ? 200000 : 100000);
		d.dcs[0].samples.push_back(s);
	}
}

static CylindersModel *cylindersModelOf(TabDiveEquipment &tab)
{
	auto models = tab.findChildren<CylindersModel *>();
	return models.size() == 1 ? models.front() : nullptr;
}

static std::vector<int> modelCylinders(const CylindersModel &model)
{
	std::vector<int> res;
	for (int row = 0; row < model.rowCount(); ++row)
		res.push_back(model.cylinderIndex(row));
	return res;
}

void TestTabDiveEquipment::initTestCase()
{
	// The tabs query the undo stack
	Command::init();
}

void TestTabDiveEquipment::init()
{
	prefs = default_prefs;
}

// The pressure fixup restores the pressures of a cylinder that EditSensors cleared:
// The cylinder has to be shown afterwards, which means that the rows must not be
// reconciled before the fixup.
void TestTabDiveEquipment::testSensorEditShowsCylinderOfRestoredPressures()
{
	dive d;
	setupDive(d);
	d.dcs[0].tank_sensor_mappings = { tank_sensor_mapping { PRESSURE_SENSOR_ID, 2 } };

	MainTab mainTab;
	mainTab.currentDive = &d;
	mainTab.currentDC = 0;
	auto *tab = mainTab.findChild<TabDiveEquipment *>();
	QVERIFY(tab);
	tab->updateData({ &d }, &d, 0);
	CylindersModel *model = cylindersModelOf(*tab);
	QVERIFY(model);
	// There are no pressures for cylinder 2 yet
	QCOMPARE(modelCylinders(*model), (std::vector<int> { 0, 4 }));

	// What EditSensors does: Clear the pressures and notify
	d.get_cylinder(2)->sample_start = 0_bar;
	d.get_cylinder(2)->sample_end = 0_bar;
	emit diveListNotifier.diveComputerEdited(d, d.dcs[0]);

	QCOMPARE(d.get_cylinder(2)->sample_start.mbar, 200000);
	QCOMPARE(modelCylinders(*model), (std::vector<int> { 0, 2, 4 }));
}

// The sensor that provided the pressures of a cylinder is unassigned: Once
// EditSensors has cleared the pressures, the cylinder has to be hidden.
void TestTabDiveEquipment::testSensorEditHidesCylinderWithoutPressures()
{
	dive d;
	setupDive(d);
	d.dcs[0].tank_sensor_mappings = { tank_sensor_mapping { PRESSURE_SENSOR_ID, 2 } };

	MainTab mainTab;
	mainTab.currentDive = &d;
	mainTab.currentDC = 0;
	auto *tab = mainTab.findChild<TabDiveEquipment *>();
	QVERIFY(tab);
	d.fixup_dive_dc(d.dcs[0]);
	tab->updateData({ &d }, &d, 0);
	CylindersModel *model = cylindersModelOf(*tab);
	QVERIFY(model);
	QCOMPARE(modelCylinders(*model), (std::vector<int> { 0, 2, 4 }));

	// What EditSensors does when the sensor is unassigned from cylinder 2
	d.dcs[0].tank_sensor_mappings = { tank_sensor_mapping { NO_SENSOR, 2 } };
	d.get_cylinder(2)->sample_start = 0_bar;
	d.get_cylinder(2)->sample_end = 0_bar;
	emit diveListNotifier.diveComputerEdited(d, d.dcs[0]);

	QCOMPARE(modelCylinders(*model), (std::vector<int> { 0, 4 }));
}

// The cylinder pressures are shared by all dive computers of a dive. Editing the sensors
// of a computer that is not the displayed one (for example by undoing the edit after
// switching to another computer) can change them just the same.
void TestTabDiveEquipment::testSensorEditOfOtherComputerReconcilesRows()
{
	dive d;
	setupDive(d);
	d.dcs.emplace_back();
	// Cylinder 2 is shown because of its pressures
	d.get_cylinder(2)->sample_start = 200_bar;
	d.get_cylinder(2)->sample_end = 100_bar;

	MainTab mainTab;
	mainTab.currentDive = &d;
	mainTab.currentDC = 0;
	auto *tab = mainTab.findChild<TabDiveEquipment *>();
	QVERIFY(tab);
	tab->updateData({ &d }, &d, 0);
	CylindersModel *model = cylindersModelOf(*tab);
	QVERIFY(model);
	QCOMPARE(modelCylinders(*model), (std::vector<int> { 0, 2, 4 }));

	// The edit of the second computer clears the pressures of the cylinder
	d.get_cylinder(2)->sample_start = 0_bar;
	d.get_cylinder(2)->sample_end = 0_bar;
	emit diveListNotifier.diveComputerEdited(d, d.dcs[1]);

	QCOMPARE(modelCylinders(*model), (std::vector<int> { 0, 4 }));
}

// The pressures that are cleared by EditSensors are shared by all dive computers of the
// dive. If the cleared cylinder also has pressures from the displayed computer, those
// have to be restored before the rows are reconciled, or the cylinder would be hidden
// although the displayed computer has pressure samples for it.
void TestTabDiveEquipment::testSensorEditOfOtherComputerKeepsPressuresOfDisplayedOne()
{
	dive d;
	setupDive(d);
	d.dcs[0].tank_sensor_mappings = { tank_sensor_mapping { PRESSURE_SENSOR_ID, 2 } };
	d.dcs.emplace_back();

	MainTab mainTab;
	mainTab.currentDive = &d;
	mainTab.currentDC = 0;
	auto *tab = mainTab.findChild<TabDiveEquipment *>();
	QVERIFY(tab);
	d.fixup_dive_dc(d.dcs[0]);
	tab->updateData({ &d }, &d, 0);
	CylindersModel *model = cylindersModelOf(*tab);
	QVERIFY(model);
	QCOMPARE(modelCylinders(*model), (std::vector<int> { 0, 2, 4 }));

	// The edit of the second computer clears the shared pressures of cylinder 2
	d.get_cylinder(2)->sample_start = 0_bar;
	d.get_cylinder(2)->sample_end = 0_bar;
	emit diveListNotifier.diveComputerEdited(d, d.dcs[1]);

	QCOMPARE(d.get_cylinder(2)->sample_start.mbar, 200000);
	QCOMPARE(modelCylinders(*model), (std::vector<int> { 0, 2, 4 }));
}

// Removing a cylinder renumbers the sensor mappings. If that removes the last one, the
// pressure fixup that follows adds an implied mapping (sensor n to cylinder n), which can
// give pressures to a cylinder that was hidden until then.
void TestTabDiveEquipment::testCylinderRemovalFixupShowsCylinder()
{
	// The pressures are those of sensor 3, which only maps implicitly to cylinder 3
	const int sensorId = 3;
	dive d;
	setupDive(d, sensorId);
	d.get_or_create_cylinder(5)->type.description = "cyl5";
	d.dcs[0].tank_sensor_mappings = { tank_sensor_mapping { sensorId, 5 } };

	MainTab mainTab;
	mainTab.currentDive = &d;
	mainTab.currentDC = 0;
	auto *tab = mainTab.findChild<TabDiveEquipment *>();
	QVERIFY(tab);
	d.fixup_dive_dc(d.dcs[0]);
	tab->updateData({ &d }, &d, 0);
	CylindersModel *model = cylindersModelOf(*tab);
	QVERIFY(model);
	QCOMPARE(modelCylinders(*model), (std::vector<int> { 0, 4, 5 }));

	// What RemoveCylinder does for cylinder 5
	std::vector<int> mapping = get_cylinder_map_for_remove(d.cylinders.size(), 5);
	remove_cylinder(&d, 5);
	cylinder_renumber(d, &mapping[0]);
	emit diveListNotifier.cylinderRemoved(&d, 5);

	// The implied mapping gave the pressures to cylinder 3
	QVERIFY(d.get_cylinder(3)->sample_start.mbar != 0);
	QCOMPARE(modelCylinders(*model), (std::vector<int> { 0, 3, 4 }));
}

int main(int argc, char *argv[])
{
	QApplication app(argc, argv);
	// The tabs read and write their settings. Do not touch the ones of the user.
	QTemporaryDir settingsDir;
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settingsDir.path());
	QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settingsDir.path());

	TestTabDiveEquipment test;
	return QTest::qExec(&test, argc, argv);
}

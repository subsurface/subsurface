// SPDX-License-Identifier: GPL-2.0
//
// Regression tests for the Equipment tab's cylinder table not refreshing
// after a tank-sensor reassignment made from somewhere other than that
// table's own "Tank sensor" column editor (e.g. the profile's "Assign tank
// sensor to cylinder" context-menu entry).
//
// Root cause: CylindersModel was only connected to DiveListNotifier's
// cylindersReset/cylinderAdded/cylinderRemoved/cylinderEdited signals.
// Sensor-mapping edits (Command::editSensors(), via the EditSensors undo
// command) emit diveComputerEdited instead, which CylindersModel never
// listened to. Editing the "Tank sensor" column directly in the Equipment
// tab appeared to work only because QAbstractItemView repaints the cell
// under the editor as a side effect of closing that editor, independent of
// any model signal; any other trigger of the same command left the table
// stale.
//
// These tests exercise the fix directly at the signal level, since the
// Command/undo layer is not linked into the test binary (see testbase.cpp).

#include "testcylindersmodelsensorrefresh.h"

#include "commands/command.h"
#include "core/dive.h"
#include "core/divecomputer.h"
#include "core/divesite.h"
#include "core/equipment.h"
#include "core/subsurface-qt/divelistnotifier.h"
#include "core/tanksensormapping.h"
#include "qt-models/cylindermodel.h"
#if defined(MAP_SUPPORT)
#include "desktop-widgets/mainwindow.h"
#include "desktop-widgets/mapwidget.h"
#endif

#include "core/pref.h"

#include <QSignalSpy>

// A sensor reassignment on the model's own dive/divecomputer must make the
// model emit dataChanged for a range that includes the SENSORS column, no
// matter what triggered the DiveListNotifier::diveComputerEdited signal.
void TestCylindersModelSensorRefresh::testDiveComputerEditedRefreshesOwnDive()
{
	dive d;
	// Mark both cylinders manually added so they are visible rows in CylindersModel
	// (unused, pressure-less cylinders are hidden - see first_hidden_cylinder()).
	// Otherwise the model would have zero rows and the assertions below could pass
	// vacuously, without actually exercising any SENSORS cell.
	d.get_or_create_cylinder(0)->manually_added = true;
	d.get_or_create_cylinder(1)->manually_added = true;
	d.dcs[0].tank_sensor_mappings = { tank_sensor_mapping{ 0, 1 } };

	CylindersModel model(false);
	model.updateDive(&d, 0);

	QCOMPARE(model.rowCount(), 2);
	QCOMPARE(model.data(model.index(0, CylindersModel::SENSORS)).toString(), QString("<none>"));
	QCOMPARE(model.data(model.index(1, CylindersModel::SENSORS)).toString(), QString("1"));

	QSignalSpy spy(&model, &CylindersModel::dataChanged);

	// Simulate what Command::editSensors()'s EditSensors::redo()/undo() does:
	// change the mapping, then notify via diveComputerEdited. This is exactly
	// the signal the profile's context-menu action triggers, and that the
	// Equipment tab's own in-place "Tank sensor" column edit also triggers
	// (that path additionally benefits from the editor-close repaint, but
	// must not rely on it alone).
	d.dcs[0].tank_sensor_mappings[0].cylinder_index = 0;
	emit diveListNotifier.diveComputerEdited(d, d.dcs[0]);

	QCOMPARE(spy.count(), 1);
	QList<QVariant> args = spy.takeFirst();
	QModelIndex topLeft = args.at(0).toModelIndex();
	QModelIndex bottomRight = args.at(1).toModelIndex();
	QVERIFY(topLeft.column() <= CylindersModel::SENSORS);
	QVERIFY(bottomRight.column() >= CylindersModel::SENSORS);
	QVERIFY(bottomRight.row() >= 1);

	// The sensor must now show as moved to cylinder 0, and cylinder 1 as unmapped:
	// this is the actual data the dataChanged signal above is supposed to cover.
	QCOMPARE(model.data(model.index(0, CylindersModel::SENSORS)).toString(), QString("1"));
	QCOMPARE(model.data(model.index(1, CylindersModel::SENSORS)).toString(), QString("<none>"));
}

// A diveComputerEdited signal for an unrelated dive (or an unrelated
// divecomputer on the model's own dive) must not cause a refresh.
void TestCylindersModelSensorRefresh::testDiveComputerEditedIgnoresOtherDive()
{
	dive d;
	d.get_or_create_cylinder(0);

	dive other;
	other.get_or_create_cylinder(0);

	CylindersModel model(false);
	model.updateDive(&d, 0);

	QSignalSpy spy(&model, &CylindersModel::dataChanged);

	emit diveListNotifier.diveComputerEdited(other, other.dcs[0]);

	QCOMPARE(spy.count(), 0);
}

// AI-generated (Claude)
// Tests for hiding unused cylinders in CylindersModel regardless of their
// position in the cylinder list.

// The index passed to the most recent Command::editCylinder() call.
static int lastEditedCylinder = -1;

// Build a dive with five cylinders, where cylinders 1 to 3 are unused and the
// others have pressure data. Cylinders get distinct descriptions for identification.
static void setupDiveWithUnusedMiddleCylinders(dive &d)
{
	for (int i = 0; i < 5; ++i)
		d.get_or_create_cylinder(i)->type.description = "cyl" + std::to_string(i);
	for (int i: { 0, 4 }) {
		d.get_cylinder(i)->start = 200_bar;
		d.get_cylinder(i)->end = 100_bar;
	}
}

static std::vector<int> modelCylinders(const CylindersModel &model)
{
	std::vector<int> res;
	for (int row = 0; row < model.rowCount(); ++row)
		res.push_back(model.cylinderIndex(row));
	return res;
}

void TestCylindersModelSensorRefresh::init()
{
	prefs = default_prefs;
	lastEditedCylinder = -1;
}

// Unused cylinders in the middle of the list are hidden, while the rows
// still refer to the real cylinder indices.
void TestCylindersModelSensorRefresh::testUnusedMiddleCylindersHidden()
{
	dive d;
	setupDiveWithUnusedMiddleCylinders(d);

	CylindersModel model(false);
	model.updateDive(&d, 0);

	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 4 }));
	QCOMPARE(model.cylinderIndex(2), -1);
	// The cylinder number is the real one, as used by gas changes
	QCOMPARE(model.data(model.index(1, CylindersModel::NUMBER)).toInt(), 5);
	QCOMPARE(model.data(model.index(1, CylindersModel::TYPE)).toString(), QString("cyl4"));

	// With the preference set, all cylinders are shown
	prefs.include_unused_tanks = true;
	model.updateDive(&d, 0);
	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 1, 2, 3, 4 }));
}

// A hidden cylinder that is referenced by a gas change is used, and thus shown.
// The gas change keeps referring to the real cylinder index.
void TestCylindersModelSensorRefresh::testGasChangeShowsCylinder()
{
	dive d;
	setupDiveWithUnusedMiddleCylinders(d);
	d.get_cylinder(2)->gasmix.o2.permille = 500;
	add_gas_switch_event(&d, &d.dcs[0], 600, 2);

	CylindersModel model(false);
	model.updateDive(&d, 0);

	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 2, 4 }));
	QCOMPARE(model.data(model.index(1, CylindersModel::TYPE)).toString(), QString("cyl2"));
	QCOMPARE(d.dcs[0].events.front().gas.index, 2);
}

// Editing a row edits the cylinder at the real index, not the one at the row.
void TestCylindersModelSensorRefresh::testEditUsesCylinderIndex()
{
	dive d;
	setupDiveWithUnusedMiddleCylinders(d);

	CylindersModel model(false);
	model.updateDive(&d, 0);

	QVERIFY(model.setData(model.index(1, CylindersModel::TYPE), QString("other")));
	QCOMPARE(lastEditedCylinder, 4);
}

// Adding, removing and editing cylinders updates the rows correctly.
void TestCylindersModelSensorRefresh::testRowsFollowCylinderChanges()
{
	dive d;
	setupDiveWithUnusedMiddleCylinders(d);

	CylindersModel model(false);
	model.updateDive(&d, 0);
	QSignalSpy inserted(&model, &CylindersModel::rowsInserted);
	QSignalSpy removed(&model, &CylindersModel::rowsRemoved);

	// A previously hidden middle cylinder becomes shown
	d.get_cylinder(2)->manually_added = true;
	emit diveListNotifier.cylinderEdited(&d, 2);
	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 2, 4 }));
	QCOMPARE(inserted.count(), 1);
	QCOMPARE(inserted.takeFirst().at(1).toInt(), 1);

	// A shown cylinder is removed: Cylinders behind it are renumbered
	remove_cylinder(&d, 2);
	emit diveListNotifier.cylinderRemoved(&d, 2);
	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 3 }));
	QCOMPARE(removed.count(), 1);
	QCOMPARE(removed.takeFirst().at(1).toInt(), 1);

	// A new cylinder is added in front of a hidden one
	cylinder_t cyl;
	cyl.manually_added = true;
	d.cylinders.add(1, cyl);
	emit diveListNotifier.cylinderAdded(&d, 1);
	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 1, 4 }));
	QCOMPARE(inserted.count(), 1);
	QCOMPARE(inserted.takeFirst().at(1).toInt(), 1);

	// A shown cylinder becomes hidden again
	d.get_cylinder(1)->manually_added = false;
	emit diveListNotifier.cylinderEdited(&d, 1);
	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 4 }));
	QCOMPARE(removed.count(), 1);
	QCOMPARE(removed.takeFirst().at(1).toInt(), 1);
}

// AI-generated (Claude)
// A cylinder that is not shown can be removed or added in front of shown ones. They keep
// their rows, but get another cylinder number: The views have to be told to repaint them.
void TestCylindersModelSensorRefresh::testRenumberedRowsAreRepainted()
{
	dive d;
	setupDiveWithUnusedMiddleCylinders(d);

	CylindersModel model(false);
	model.updateDive(&d, 0);
	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 4 }));
	QCOMPARE(model.data(model.index(1, CylindersModel::NUMBER)).toInt(), 5);

	QSignalSpy inserted(&model, &CylindersModel::rowsInserted);
	QSignalSpy removed(&model, &CylindersModel::rowsRemoved);
	QSignalSpy changed(&model, &CylindersModel::dataChanged);

	// A hidden cylinder in front of the shown one is removed
	remove_cylinder(&d, 2);
	emit diveListNotifier.cylinderRemoved(&d, 2);
	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 3 }));
	QCOMPARE(inserted.count(), 0);
	QCOMPARE(removed.count(), 0);
	QCOMPARE(model.data(model.index(1, CylindersModel::NUMBER)).toInt(), 4);
	QVERIFY(changed.count() > 0);
	QModelIndex topLeft = changed.last().at(0).toModelIndex();
	QModelIndex bottomRight = changed.last().at(1).toModelIndex();
	QVERIFY(topLeft.row() <= 1 && bottomRight.row() >= 1);
	QVERIFY(topLeft.column() <= CylindersModel::NUMBER && bottomRight.column() >= CylindersModel::NUMBER);

	// A hidden cylinder is added in front of the shown one
	changed.clear();
	d.cylinders.add(1, cylinder_t());
	emit diveListNotifier.cylinderAdded(&d, 1);
	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 4 }));
	QCOMPARE(inserted.count(), 0);
	QCOMPARE(removed.count(), 0);
	QCOMPARE(model.data(model.index(1, CylindersModel::NUMBER)).toInt(), 5);
	QVERIFY(changed.count() > 0);

	// Nothing is renumbered if the cylinders behind the changed one are not shown
	changed.clear();
	d.cylinders.add(5, cylinder_t());
	emit diveListNotifier.cylinderAdded(&d, 5);
	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 4 }));
	QCOMPARE(changed.count(), 0);
}

// AI-generated (Claude)
// Changing a tank sensor mapping clears the sample pressures of a cylinder, and the
// fixup afterwards restores them from the samples. Rows are reconciled by
// updateVisibleCylinders() once the fixup has run.
void TestCylindersModelSensorRefresh::testVisibilityFollowsSensorPressures()
{
	dive d;
	setupDiveWithUnusedMiddleCylinders(d);
	// Cylinder 2 is only used because of its sample pressures
	d.get_cylinder(2)->sample_start = 200_bar;
	d.get_cylinder(2)->sample_end = 100_bar;

	CylindersModel model(false);
	model.updateDive(&d, 0);
	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 2, 4 }));

	QSignalSpy inserted(&model, &CylindersModel::rowsInserted);
	QSignalSpy removed(&model, &CylindersModel::rowsRemoved);

	// What EditSensors does to the cylinder. The pressures are in an
	// intermediate state until the fixup has run, so the rows are not touched.
	d.get_cylinder(2)->sample_start = 0_bar;
	d.get_cylinder(2)->sample_end = 0_bar;
	emit diveListNotifier.diveComputerEdited(d, d.dcs[0]);
	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 2, 4 }));

	// The fixup found no pressures for the new sensor: the cylinder is hidden
	model.updateVisibleCylinders();
	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 4 }));
	QCOMPARE(removed.count(), 1);
	QCOMPARE(removed.takeFirst().at(1).toInt(), 1);

	// The fixup filled in pressures from the samples again: the cylinder is shown
	d.get_cylinder(2)->sample_start = 150_bar;
	d.get_cylinder(2)->sample_end = 50_bar;
	model.updateVisibleCylinders();
	QCOMPARE(modelCylinders(model), (std::vector<int> { 0, 2, 4 }));
	QCOMPARE(inserted.count(), 1);
	QCOMPARE(inserted.takeFirst().at(1).toInt(), 1);
}

// Stubs for symbols referenced (but never actually exercised) by other
// desktop qt-models source files that end up linked into this test binary
// alongside CylindersModel, because they all share subsurface_models_desktop.
// See testdiveplannermodel.cpp / testtankinfomodel.cpp for the same pattern.
namespace Command {

void addDive(std::unique_ptr<dive>, bool, bool) {}
bool importDives(struct divelog *, int, const QString &) { return false; }
void replanDive(dive *) {}
int editCylinder(int idx, cylinder_t, EditCylinderType, bool) { lastEditedCylinder = idx; return 0; }
void editSensors(int, int, int) {}
void editDiveSiteName(dive_site *, const QString &) {}
void editDiveSiteDescription(dive_site *, const QString &) {}
void removePictures(const std::vector<PictureListForDeletion> &) {}
int editWeight(int, weightsystem_t, bool) { return 0; }
void renameCylinderType(const std::string &, const std::string &) {}

} // namespace Command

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

QTEST_GUILESS_MAIN(TestCylindersModelSensorRefresh)

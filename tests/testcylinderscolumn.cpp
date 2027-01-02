// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
//
// Tests for the optional "Cylinders" column of the dive list, which lists
// every cylinder logged for a dive.
#include "testcylinderscolumn.h"
#include "core/divefilter.h"
#include "core/divelog.h"
#include "core/equipment.h"
#include "core/gas.h"
#include "core/pref.h"
#include "core/string-format.h"
#include "qt-models/divetripmodel.h"
#include "commands/command.h"
#if defined(MAP_SUPPORT)
#include "desktop-widgets/mainwindow.h"
#include "desktop-widgets/mapwidget.h"
#endif

// Append a cylinder with the given description, size and O2 content to a dive.
static cylinder_t *addCylinder(dive &d, const char *description, volume_t size, fraction_t o2)
{
	cylinder_t *cyl = d.get_or_create_cylinder(static_cast<int>(d.cylinders.size()));
	cyl->type.description = description;
	cyl->type.size = size;
	cyl->gasmix.o2 = o2;
	return cyl;
}

static void verifySummary(const dive &d, const QStringList &expected)
{
	QCOMPARE(formatCylinderSummaryEntries(&d), expected);
	QCOMPARE(formatCylinderSummary(&d), expected.join(", "));
}

// Register a dive with the given number in the global dive log.
static dive *registerDive(int number, std::unique_ptr<dive> d)
{
	d->number = number;
	d->when = 1000000000 + number * 10000;
	return divelog.dives.register_dive(std::move(d));
}

// Find the "Cylinders" cell of a dive in a dive list model.
static QModelIndex cell(const DiveTripModelBase &model, const dive *d)
{
	for (int row = 0; row < model.rowCount(); ++row) {
		QModelIndex idx = model.index(row, DiveTripModelBase::CYLINDERS);
		if (idx.data(DiveTripModelBase::DIVE_ROLE).value<dive *>() == d)
			return idx;
	}
	return {};
}

// Start each test from the default preferences, an empty dive log and no
// filter. The expected texts use a decimal point, so the tests format
// numbers in the C locale, whatever the locale of the host.
void TestCylindersColumn::init()
{
	savedLocale = QLocale();
	QLocale::setDefault(QLocale::c());
	prefs = default_prefs;
	divelog.clear();
	DiveFilter::instance()->reset();
}

// Clear the dive log and the filter, and restore the default locale.
void TestCylindersColumn::cleanup()
{
	divelog.clear();
	DiveFilter::instance()->reset();
	QLocale::setDefault(savedLocale);
}

// No cylinders, or only cylinders without any information, give an empty cell.
void TestCylindersColumn::testEmpty()
{
	dive d;
	verifySummary(d, {});
	QCOMPARE(countSummaryCylinders(&d), 0);

	d.get_or_create_cylinder(1);
	verifySummary(d, {});
	QCOMPARE(countSummaryCylinders(&d), 0);
}

void TestCylindersColumn::testSingleCylinder()
{
	dive d;
	cylinder_t *cyl = addCylinder(d, " AL80\t", 11100_ml, 0_percent);
	verifySummary(d, { "AL80" });
	cyl->gasmix.o2 = 32_percent;
	verifySummary(d, { "AL80 (EAN32)" });
}

// Without a description, the size is shown. Without a size either, the
// cylinder is still listed if it has pressures or a gas other than air.
void TestCylindersColumn::testFallbackLabels()
{
	dive d;
	addCylinder(d, "", 11100_ml, 0_percent);
	cylinder_t *cyl = addCylinder(d, "  ", 0_l, 0_percent);
	cyl->start = 200_bar;
	verifySummary(d, { "11.1L (Air)", "unknown (Air)" });
	QCOMPARE(countSummaryCylinders(&d), 2);

	dive sizeOnly;
	addCylinder(sizeOnly, " ", 7_l, 36_percent);
	verifySummary(sizeOnly, { "7.0L (EAN36)" });

	dive gasOnly;
	addCylinder(gasOnly, "", 0_l, 32_percent);
	addCylinder(gasOnly, "", 0_l, 21_percent);
	verifySummary(gasOnly, { "unknown (EAN32)" });
	QCOMPARE(countSummaryCylinders(&gasOnly), 1);
}

// Identical cylinders on the same mix are collapsed, the same type on
// different mixes is not.
void TestCylindersColumn::testCollapseSameTypeAndMix()
{
	dive twinset;
	addCylinder(twinset, "AL80", 11100_ml, 0_percent);
	addCylinder(twinset, " AL80 ", 11100_ml, 0_percent);
	verifySummary(twinset, { "2×AL80 (Air)" });
	QCOMPARE(countSummaryCylinders(&twinset), 2);

	twinset.cylinders.back().gasmix.o2 = 32_percent;
	verifySummary(twinset, { "AL80 (Air)", "AL80 (EAN32)" });
	twinset.cylinders.front().gasmix.o2 = 32_percent;
	verifySummary(twinset, { "2×AL80 (EAN32)" });

	// Distinct logged mixes can have the same rounded gas label.
	twinset.cylinders.front().gasmix.o2 = make_fraction(319);
	verifySummary(twinset, { "AL80 (EAN32)", "AL80 (EAN32)" });

	dive trimix;
	addCylinder(trimix, "AL80", 11100_ml, 21_percent)->gasmix.he = 50_percent;
	addCylinder(trimix, "AL80", 11100_ml, 21_percent);
	addCylinder(trimix, "AL80", 11100_ml, 21_percent)->gasmix.he = 35_percent;
	addCylinder(trimix, "AL80", 11100_ml, 21_percent)->gasmix.he = 35_percent;
	verifySummary(trimix, { "AL80 (Air)", "2×AL80 (21/35)", "AL80 (21/50)" });

	dive names;
	addCylinder(names, "Al80", 11100_ml, 0_percent);
	addCylinder(names, "AL80", 11100_ml, 0_percent);
	verifySummary(names, { "AL80 (Air)", "Al80 (Air)" });
}

// Cylinders without a description are grouped by their water volume, not
// by the text shown, so the display units don't change the grouping: a 12 L
// cylinder for 200 bar and a 10 L cylinder for 240 bar have the same size in
// cuft. Cylinders of the same volume for different working pressures are
// grouped, and shown in liters, as no single size in cuft fits them.
void TestCylindersColumn::testGroupingIndependentOfUnits()
{
	dive d;
	addCylinder(d, "", 12_l, 0_percent)->type.workingpressure = 200_bar;
	addCylinder(d, "", 10_l, 0_percent)->type.workingpressure = 240_bar;
	prefs.units.volume = units::LITER;
	verifySummary(d, { "12.0L (Air)", "10.0L (Air)" });
	prefs.units.volume = units::CUFT;
	verifySummary(d, { "84cuft (Air)", "84cuft (Air)" });

	dive twinset;
	addCylinder(twinset, "", 12_l, 0_percent)->type.workingpressure = 232_bar;
	addCylinder(twinset, "", 12_l, 0_percent)->type.workingpressure = 232_bar;
	prefs.units.volume = units::LITER;
	verifySummary(twinset, { "2×12.0L (Air)" });
	prefs.units.volume = units::CUFT;
	verifySummary(twinset, { "2×97cuft (Air)" });

	// The text doesn't depend on the order of the cylinders either.
	for (int first: { 190, 232 }) {
		dive mixed;
		addCylinder(mixed, "", 12_l, 0_percent)->type.workingpressure.mbar = first * 1000;
		addCylinder(mixed, "", 12_l, 0_percent)->type.workingpressure = 190_bar;
		addCylinder(mixed, "", 12_l, 0_percent)->type.workingpressure = 232_bar;
		addCylinder(mixed, "", 12_l, 0_percent);
		prefs.units.volume = units::LITER;
		verifySummary(mixed, { "4×12.0L (Air)" });
		prefs.units.volume = units::CUFT;
		verifySummary(mixed, { "4×12.0L (Air)" });
	}
}

// Cylinders are ordered by O2 content, lowest first, and by size, largest
// first, so the same setup gives the same text whatever the entry order.
void TestCylindersColumn::testOrderByOxygenThenSize()
{
	dive d1;
	addCylinder(d1, "AL40", 5700_ml, 50_percent);
	addCylinder(d1, "Pony", 3_l, 32_percent);
	addCylinder(d1, "D12", 24_l, 32_percent);
	addCylinder(d1, "AL40", 5700_ml, 100_percent);
	dive d2;
	addCylinder(d2, "AL40", 5700_ml, 100_percent);
	addCylinder(d2, "D12", 24_l, 32_percent);
	addCylinder(d2, "AL40", 5700_ml, 50_percent);
	addCylinder(d2, "Pony", 3_l, 32_percent);
	const QStringList expected{ "D12 (EAN32)", "Pony (EAN32)", "AL40 (EAN50)", "AL40 (Oxygen)" };
	verifySummary(d1, expected);
	verifySummary(d2, expected);
}

// A cylinder that was carried but not breathed from is still listed.
void TestCylindersColumn::testUnusedCylinderIncluded()
{
	dive d;
	addCylinder(d, "AL80", 11100_ml, 0_percent);
	addCylinder(d, "AL13", 1900_ml, 50_percent)->cylinder_use = NOT_USED;
	addCylinder(d, " \t", 0_l, 0_percent);
	QVERIFY(!d.is_cylinder_used(1));
	verifySummary(d, { "AL80 (Air)", "AL13 (EAN50)" });
	QCOMPARE(countSummaryCylinders(&d), 2);
}

// Column visibility, width and order are saved by logical column index.
// Therefore, the new column must be appended after all existing ones.
void TestCylindersColumn::testColumnPosition()
{
	QCOMPARE(int(DiveTripModelBase::SURFACE_GF), 22);
	QCOMPARE(int(DiveTripModelBase::CYLINDERS), 23);
	QCOMPARE(int(DiveTripModelBase::COLUMNS), 24);

	DiveTripModelList listModel;
	DiveTripModelBase &model = listModel;
	QCOMPARE(model.columnCount(QModelIndex()), int(DiveTripModelBase::COLUMNS));
	QCOMPARE(model.headerData(DiveTripModelBase::CYLINDERS, Qt::Horizontal, Qt::DisplayRole).toString(),
		 QString("Cylinders"));
	QCOMPARE(model.headerData(DiveTripModelBase::CYLINDERS, Qt::Horizontal, Qt::ToolTipRole).toString(),
		 QString("All cylinders logged for this dive"));
	QCOMPARE(model.headerData(DiveTripModelBase::CYLINDERS, Qt::Horizontal, Qt::TextAlignmentRole).toInt(),
		 int(Qt::AlignLeft | Qt::AlignVCenter));
}

// The cells show the summary. Sorting is by the number of cylinders first,
// then by the displayed text.
void TestCylindersColumn::testDisplayAndSort()
{
	auto twinset = std::make_unique<dive>();
	addCylinder(*twinset, "D12", 24_l, 0_percent);
	addCylinder(*twinset, "D12", 24_l, 0_percent);
	auto single = std::make_unique<dive>();
	addCylinder(*single, "HP100", 12900_ml, 32_percent);
	auto stage = std::make_unique<dive>();
	addCylinder(*stage, "AL80", 11100_ml, 50_percent);
	addCylinder(*stage, "Al80", 11100_ml, 0_percent);
	auto none = std::make_unique<dive>();
	dive *dTwinset = registerDive(1, std::move(twinset));
	dive *dSingle = registerDive(2, std::move(single));
	dive *dStage = registerDive(3, std::move(stage));
	dive *dNone = registerDive(4, std::move(none));

	DiveTripModelList list;
	DiveTripModelBase &base = list;
	QModelIndex cTwinset = cell(base, dTwinset);
	QModelIndex cSingle = cell(base, dSingle);
	QModelIndex cStage = cell(base, dStage);
	QModelIndex cNone = cell(base, dNone);
	QCOMPARE(cTwinset.data().toString(), QString("2×D12 (Air)"));
	QCOMPARE(cSingle.data().toString(), QString("HP100 (EAN32)"));
	QCOMPARE(cStage.data().toString(), QString("Al80 (Air), AL80 (EAN50)"));
	QCOMPARE(cNone.data().toString(), QString());

	QVERIFY(base.lessThan(cNone, cSingle));
	QVERIFY(base.lessThan(cSingle, cTwinset));
	QVERIFY(base.lessThan(cSingle, cStage));
	QVERIFY(!base.lessThan(cTwinset, cSingle));
	// Both have two cylinders: the alphabetical order of the text decides
	bool twinsetFirst = QString::localeAwareCompare(cTwinset.data().toString(), cStage.data().toString()) < 0;
	QCOMPARE(base.lessThan(cTwinset, cStage), twinsetFirst);
	QCOMPARE(base.lessThan(cStage, cTwinset), !twinsetFirst);
}

// The desktop models archive also references these unrelated commands and widgets.
// None is exercised by the dive-list model tests.
namespace Command {
void addDive(std::unique_ptr<dive>, bool, bool) {}
bool importDives(struct divelog *, int, const QString &) { return false; }
void replanDive(dive *) {}
int editCylinder(int, cylinder_t, EditCylinderType, bool) { return 0; }
void editSensors(int, int, int) {}
void editDiveSiteName(dive_site *, const QString &) {}
void editDiveSiteDescription(dive_site *, const QString &) {}
void removePictures(const std::vector<PictureListForDeletion> &) {}
int editWeight(int, weightsystem_t, bool) { return 0; }
void renameCylinderType(const std::string &, const std::string &) {}
} // namespace Command

#if defined(MAP_SUPPORT)
MapWidget *MapWidget::m_instance = nullptr;
MapWidget *MapWidget::instance() { return m_instance; }
bool MapWidget::editMode() const { return false; }
void MapWidget::reload() {}
void MapWidget::setSelected(std::vector<dive_site *>) {}
MainWindow *MainWindow::instance() { return nullptr; }
#endif

QTEST_GUILESS_MAIN(TestCylindersColumn)

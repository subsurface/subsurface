// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "testdivemodecommands.h"
#include "commands/command.h"
#include "core/dive.h"
#include "core/divefilter.h"
#include "core/divecomputer.h"
#include "core/divelog.h"
#include "core/event.h"
#include "core/file.h"
#include "core/equipment.h"
#include "core/sample.h"
#include "core/pref.h"
#include "core/selection.h"
#include "core/subsurface-qt/divelistnotifier.h"

#include <algorithm>
#include <memory>
#include <vector>
#include <QAction>
#include <QTemporaryDir>

namespace {

using Modes = std::vector<divemode_t>;

// A dive with one dive computer per given mode. The dive computers are distinct,
// so that merging joins them. The dive has an OC and a diluent cylinder, so that
// CCR dive computers do not raise a warning.
dive *addDive(timestamp_t when, std::initializer_list<divemode_t> modes, divemode_t overall)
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
	d->divemode = overall;
	dive *res = divelog.dives.register_dive(std::move(d));
	DiveFilter::instance()->reset(); // Registered dives start out hidden, make them visible
	return res;
}

Modes dcModes(const dive &d)
{
	Modes res;
	for (const divecomputer &dc: d.dcs)
		res.push_back(dc.divemode);
	return res;
}

// The current state of the log: the overall mode and the DC modes of every dive.
std::vector<std::pair<divemode_t, Modes>> logState()
{
	std::vector<std::pair<divemode_t, Modes>> res;
	for (auto &d: divelog.dives)
		res.push_back({ d->divemode, dcModes(*d) });
	return res;
}

using State = std::vector<std::pair<divemode_t, Modes>>;

// Run undo and redo twice and check that each state is restored exactly.
void checkUndoRedo(const State &before, const State &after)
{
	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	std::unique_ptr<QAction> redo(Command::redoAction(nullptr));
	QVERIFY(logState() == after);
	for (int cycle = 0; cycle < 2; ++cycle) {
		undo->trigger();
		QVERIFY(logState() == before);
		redo->trigger();
		QVERIFY(logState() == after);
	}
}

} // namespace

void TestDivemodeCommands::initTestCase()
{
	Command::init();
}

void TestDivemodeCommands::init()
{
	prefs = default_prefs;
	divelog.clear();
	Command::clear();
}

void TestDivemodeCommands::cleanup()
{
	divelog.clear();
	Command::clear();
}

void TestDivemodeCommands::mergeDivesUndoRedo()
{
	// User-set overall modes, one of them disagreeing with its dive computers
	dive *a = addDive(1000, { OC }, OC);
	dive *b = addDive(2000, { CCR }, FREEDIVE);
	dive *c = addDive(3000, { CCR }, CCR);
	State before = logState();
	QCOMPARE(static_cast<int>(before.size()), 3);

	Command::mergeDives({ a, b, c });
	// OC + CCR + CCR: 2:1 for CCR
	State after = { { CCR, { OC, CCR, CCR } } };
	QVERIFY(logState() == after);
	checkUndoRedo(before, after);
}

void TestDivemodeCommands::deleteDiveComputerUndoRedo()
{
	dive *d = addDive(1000, { OC, CCR, CCR }, OC);
	State before = logState();

	Command::deleteDiveComputer(d, 0);
	State after = { { CCR, { CCR, CCR } } };
	QVERIFY(logState() == after);
	checkUndoRedo(before, after);
}

void TestDivemodeCommands::splitDiveComputerUndoRedo()
{
	dive *d = addDive(1000, { OC, CCR, CCR }, FREEDIVE);
	State before = logState();

	Command::splitDiveComputer(d, 0);
	QCOMPARE(static_cast<int>(divelog.dives.size()), 2);
	State after = logState();
	// Both resulting dives recompute their overall mode (the order in the log is by time, and equal here)
	std::sort(after.begin(), after.end());
	State expected = { { OC, { OC } }, { CCR, { CCR, CCR } } };
	std::sort(expected.begin(), expected.end());
	QVERIFY(after == expected);

	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	std::unique_ptr<QAction> redo(Command::redoAction(nullptr));
	for (int cycle = 0; cycle < 2; ++cycle) {
		undo->trigger();
		QVERIFY(logState() == before);
		redo->trigger();
		State again = logState();
		std::sort(again.begin(), again.end());
		QVERIFY(again == expected);
	}
}

void TestDivemodeCommands::splitDiveKeepsOverallMode()
{
	dive *d = addDive(1000, { OC, CCR, CCR }, FREEDIVE);
	State before = logState();

	Command::splitDives(d, 50_sec);
	QCOMPARE(static_cast<int>(divelog.dives.size()), 2);
	State after = { { FREEDIVE, { OC, CCR, CCR } }, { FREEDIVE, { OC, CCR, CCR } } };
	checkUndoRedo(before, after);
}

void TestDivemodeCommands::moveDiveComputerToFrontKeepsOverallMode()
{
	dive *d = addDive(1000, { OC, CCR }, OC);
	State before = logState();

	Command::moveDiveComputerToFront(d, 1);
	State after = { { OC, { CCR, OC } } };
	checkUndoRedo(before, after);
}

// AI-generated (Claude)
// A dive without an overall mode, as the planner and the importers create them,
// gets the mode of its dive computer when added.
void TestDivemodeCommands::addDiveDerivesOverallMode()
{
	auto d = std::make_unique<dive>();
	d->when = 1000;
	d->dcs[0].divemode = CCR;
	d->dcs[0].duration = 100_sec;
	d->dcs[0].maxdepth = 10_m;
	d->cylinders.push_back(cylinder_t());
	d->cylinders.push_back(cylinder_t());
	d->cylinders.back().cylinder_use = DILUENT;
	QCOMPARE(d->divemode, UNDEF_COMP_TYPE);

	State before;
	Command::addDive(std::move(d), false, true);
	State after = { { CCR, { CCR } } };
	checkUndoRedo(before, after);
}

// AI-generated (Claude)
// The dive created by the "add dive" action on desktop and mobile.
void TestDivemodeCommands::defaultDiveIsOpenCircuit()
{
	auto d = divelog.dives.default_dive();
	QCOMPARE(d->dcs.size(), 1u);
	QCOMPARE(d->dcs[0].divemode, OC);
	QCOMPARE(d->divemode, OC);
}

// AI-generated (Claude)
// A snapshot of everything inside the dive computers that the edit of the overall
// mode must leave alone: the mode and the events of each dive computer.
namespace {
using DcSnapshot = std::vector<std::pair<divemode_t, std::vector<std::tuple<int, int, int, std::string>>>>;

DcSnapshot dcSnapshot(const dive &d)
{
	DcSnapshot res;
	for (const divecomputer &dc: d.dcs) {
		std::vector<std::tuple<int, int, int, std::string>> events;
		for (const event &ev: dc.events)
			events.push_back({ ev.time.seconds, static_cast<int>(ev.type), ev.value, ev.name });
		res.push_back({ dc.divemode, events });
	}
	return res;
}

// Select the given dives; the first one becomes the current dive.
void selectDives(std::vector<dive *> dives)
{
	setSelection(dives, dives[0], 0);
}
} // namespace

// AI-generated (Claude)
// The edit changes dive::divemode and nothing in the dive computers: neither their
// modes nor their events (in particular no setpoint events are added or removed).
void TestDivemodeCommands::editModeOnlyChangesOverallMode()
{
	dive *d = addDive(1000, { OC, CCR }, OC);
	add_event(&d->dcs[1], 0, SAMPLE_EVENT_PO2, 0, 700, "SP change");
	add_event(&d->dcs[1], 60, SAMPLE_EVENT_BOOKMARK, 0, CCR, "modechange");
	selectDives({ d });
	DcSnapshot dcs = dcSnapshot(*d);
	State before = logState();

	QCOMPARE(Command::editMode(PSCR, false), 1);
	State after = { { PSCR, { OC, CCR } } };
	QVERIFY(dcSnapshot(*d) == dcs);
	checkUndoRedo(before, after);
	QVERIFY(dcSnapshot(*d) == dcs);

	// Back to the mode of the majority of the dive computers (a tie: the first one wins)
	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	std::unique_ptr<QAction> redo(Command::redoAction(nullptr));
	undo->trigger();
	QCOMPARE(Command::editMode(CCR, false), 1);
	QVERIFY((logState() == State { { CCR, { OC, CCR } } }));
	QVERIFY(dcSnapshot(*d) == dcs);
	undo->trigger();
	QVERIFY(logState() == before);
}

// AI-generated (Claude)
// Like the other Information-tab fields, the edit applies to all selected dives
// that have the same value as the current dive.
void TestDivemodeCommands::editModeMultipleDives()
{
	dive *a = addDive(1000, { OC, CCR }, OC);
	dive *b = addDive(2000, { CCR }, OC);
	dive *c = addDive(3000, { OC }, OC);
	dive *e = addDive(4000, { OC }, CCR);	// selected, but a different value: not edited
	selectDives({ a, b, c, e });
	State before = logState();

	// The return value is the number of dives the edit was offered to (the selection),
	// as for all other edit commands; the state below shows which ones were changed.
	QCOMPARE(Command::editMode(FREEDIVE, false), 4);
	State after = {
		{ FREEDIVE, { OC, CCR } },
		{ FREEDIVE, { CCR } },
		{ FREEDIVE, { OC } },
		{ CCR, { OC } },
	};
	checkUndoRedo(before, after);

	// Only the current dive (the other two edited dives keep the mode of the first edit)
	selectDives({ a, b });
	QCOMPARE(Command::editMode(PSCR, true), 1);
	QVERIFY((logState() == State { { PSCR, { OC, CCR } }, { FREEDIVE, { CCR } }, { FREEDIVE, { OC } }, { CCR, { OC } } }));
}

// AI-generated (Claude)
// The edited overall mode is written to XML (as divemode on <dive>) and read back
// unchanged, while the dive computer modes are unchanged. The git storage is covered
// by TestGitStorage::testGitStorageOverallDivemode.
void TestDivemodeCommands::editModeSurvivesXmlReload()
{
	dive *d = addDive(1000, { OC, CCR }, OC);
	selectDives({ d });
	QCOMPARE(Command::editMode(FREEDIVE, false), 1);
	State edited = logState();

	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	QByteArray path = dir.filePath("modes.ssrf").toUtf8();
	QCOMPARE(save_dives(path.constData()), 0);

	divelog.clear();
	Command::clear();
	QCOMPARE(parse_file(path.constData(), &divelog), 0);
	QCOMPARE(static_cast<int>(divelog.dives.size()), 1);
	QVERIFY(logState() == edited);
}

// AI-generated (Claude)
namespace {
// The dive that the desktop planner hands to Command::replanDive(): a dive with the
// planned dive computer in its first dive computer. Its dive computer and cylinders
// are consumed by the command.
std::unique_ptr<dive> plannedDive(divemode_t mode)
{
	auto d = std::make_unique<dive>();
	d->when = 1000;
	d->dcs[0].divemode = mode;
	d->dcs[0].duration = 100_sec;
	d->dcs[0].maxdepth = 10_m;
	d->cylinders.push_back(cylinder_t());
	d->cylinders.push_back(cylinder_t());
	d->cylinders.back().cylinder_use = DILUENT;
	return d;
}

// Replan the current dive with a planned dive computer of the given mode
void replan(divemode_t mode)
{
	auto source = plannedDive(mode);
	Command::replanDive(source.get());
}

// The fields of the divesChanged() notifications of the dives, as long as it exists
struct ModeSpy {
	std::vector<bool> mode;
	QMetaObject::Connection connection;
	ModeSpy()
	{
		connection = QObject::connect(&diveListNotifier, &DiveListNotifier::divesChanged,
					      [this](const QVector<dive *> &, DiveField field) { mode.push_back(field.mode); });
	}
	~ModeSpy() { QObject::disconnect(connection); }
};
} // namespace

// AI-generated (Claude)
// A replan that changes the mode of the dive computer changes the overall mode too.
void TestDivemodeCommands::replanChangesDcModeRecomputesOverall()
{
	dive *d = addDive(1000, { OC }, OC);
	selectDives({ d });
	State before = logState();

	replan(CCR);
	State after = { { CCR, { CCR } } };
	checkUndoRedo(before, after);
}

// AI-generated (Claude)
// A replan that keeps the mode of the dive computer keeps an overall mode that the
// user set. If the mode of the dive computer does change, the user value is replaced
// and undo brings it back.
void TestDivemodeCommands::replanKeepingDcModeKeepsOverallOverride()
{
	dive *d = addDive(1000, { OC }, PSCR);
	selectDives({ d });
	State before = logState();

	replan(OC);
	QVERIFY((logState() == State { { PSCR, { OC } } }));
	checkUndoRedo(before, before);

	// The command is still on the undo stack, undo it and replan with another mode
	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	undo->trigger();
	replan(CCR);
	State after = { { CCR, { CCR } } };
	checkUndoRedo(before, after);
	undo->trigger();
	QVERIFY(logState() == before);
}

// AI-generated (Claude)
// Undo restores an unset overall mode as unset, although fixup_dive() fills it in.
void TestDivemodeCommands::replanRestoresUnsetOverallMode()
{
	dive *d = addDive(1000, { OC }, UNDEF_COMP_TYPE);
	selectDives({ d });
	State before = logState();
	QCOMPARE(d->divemode, UNDEF_COMP_TYPE);

	replan(CCR);
	State after = { { CCR, { CCR } } };
	checkUndoRedo(before, after);
}

// AI-generated (Claude)
// Only the first dive computer is replaced, the others stay as they are. The overall
// mode follows the dive computers by the majority rule, the first one wins a tie.
void TestDivemodeCommands::replanMultipleDiveComputers()
{
	// OC + CCR, a tie that the first dive computer wins; the planned CCR makes CCR + CCR
	{
		dive *d = addDive(1000, { OC, CCR }, OC);
		selectDives({ d });
		State before = logState();
		replan(CCR);
		checkUndoRedo(before, State { { CCR, { CCR, CCR } } });
		divelog.clear();
		Command::clear();
	}
	// OC + CCR with a user value, replanned to PSCR: a tie again, PSCR is the first dive computer
	{
		dive *d = addDive(1000, { OC, CCR }, FREEDIVE);
		selectDives({ d });
		State before = logState();
		replan(PSCR);
		checkUndoRedo(before, State { { PSCR, { PSCR, CCR } } });
		divelog.clear();
		Command::clear();
	}
	// OC + CCR + CCR: the majority stays CCR when the first dive computer becomes PSCR
	{
		dive *d = addDive(1000, { OC, CCR, CCR }, CCR);
		selectDives({ d });
		State before = logState();
		replan(PSCR);
		checkUndoRedo(before, State { { CCR, { PSCR, CCR, CCR } } });
		divelog.clear();
		Command::clear();
	}
	// CCR + OC + OC, replanned to OC: all dive computers are OC now
	{
		dive *d = addDive(1000, { CCR, OC, OC }, OC);
		selectDives({ d });
		State before = logState();
		replan(OC);
		checkUndoRedo(before, State { { OC, { OC, OC, OC } } });
	}
}

// AI-generated (Claude)
// DiveField::MODE means the overall mode: it is only announced if that changed.
void TestDivemodeCommands::replanAnnouncesModeOnlyIfOverallChanged()
{
	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	std::unique_ptr<QAction> redo(Command::redoAction(nullptr));

	// Overall mode changes: announced by the replan, by undo and by redo
	{
		dive *d = addDive(1000, { OC }, OC);
		selectDives({ d });
		ModeSpy spy;
		replan(CCR);
		undo->trigger();
		redo->trigger();
		QVERIFY((spy.mode == std::vector<bool> { true, true, true }));
		divelog.clear();
		Command::clear();
	}
	// The dive computer mode changes but the majority is the same as before
	{
		dive *d = addDive(1000, { OC, CCR, CCR }, CCR);
		selectDives({ d });
		ModeSpy spy;
		replan(PSCR);
		undo->trigger();
		redo->trigger();
		QVERIFY((spy.mode == std::vector<bool> { false, false, false }));
		divelog.clear();
		Command::clear();
	}
	// The user value is kept
	{
		dive *d = addDive(1000, { OC }, PSCR);
		selectDives({ d });
		ModeSpy spy;
		replan(OC);
		undo->trigger();
		redo->trigger();
		QVERIFY((spy.mode == std::vector<bool> { false, false, false }));
	}
}

// AI-generated (Claude)
// The rule that Command::replanDive() and the planner use when a replanned dive is
// saved as a new dive (DivePlannerPointsModel::createPlan(true)): the overall mode of
// the old dive is kept if the mode of the planned dive computer is the same as the
// one that it replaces, otherwise it is derived from the dive computers again.
void TestDivemodeCommands::divemodeWithDcMode()
{
	dive d;
	d.dcs.clear();
	for (divemode_t mode: { OC, CCR })
		d.dcs.emplace_back().divemode = mode;

	// The same mode: the overall mode is not touched, whatever it is
	for (divemode_t overall: { OC, CCR, PSCR, FREEDIVE, UNDEF_COMP_TYPE }) {
		d.divemode = overall;
		QCOMPARE(d.divemode_with_dc_mode(0, OC), overall);
		QCOMPARE(d.divemode_with_dc_mode(1, CCR), overall);
	}

	// Another mode: derived again, the first dive computer wins a tie
	d.divemode = FREEDIVE;
	QCOMPARE(d.divemode_with_dc_mode(0, CCR), CCR);	// CCR + CCR
	QCOMPARE(d.divemode_with_dc_mode(0, PSCR), PSCR);	// PSCR + CCR, tie
	QCOMPARE(d.divemode_with_dc_mode(1, OC), OC);	// OC + OC
	QCOMPARE(d.divemode_with_dc_mode(1, PSCR), OC);	// OC + PSCR, tie
	// The dive itself is not modified
	QCOMPARE(d.divemode, FREEDIVE);
	QCOMPARE(d.dcs[0].divemode, OC);
	QCOMPARE(d.dcs[1].divemode, CCR);

	// Not a dive computer of the dive: nothing to do
	QCOMPARE(d.divemode_with_dc_mode(2, CCR), FREEDIVE);
	QCOMPARE(d.divemode_with_dc_mode(-1, CCR), FREEDIVE);
}

QTEST_MAIN(TestDivemodeCommands)

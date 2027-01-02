// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef TESTDIVEMODECOMMANDS_H
#define TESTDIVEMODECOMMANDS_H

#include <QtTest>

// Tests for the overall dive mode of dives changed by undoable commands. This test
// links the real undo commands (as opposed to the stubs used by most other tests) and
// therefore does not use TestBase.
class TestDivemodeCommands : public QObject {
	Q_OBJECT
private slots:
	void initTestCase();
	void init();
	void cleanup();

	void mergeDivesUndoRedo();
	void deleteDiveComputerUndoRedo();
	void splitDiveComputerUndoRedo();
	void splitDiveKeepsOverallMode();
	void moveDiveComputerToFrontKeepsOverallMode();
	void addDiveDerivesOverallMode();
	void defaultDiveIsOpenCircuit();
	void editModeOnlyChangesOverallMode();
	void editModeMultipleDives();
	void editModeSurvivesXmlReload();
	void replanChangesDcModeRecomputesOverall();
	void replanKeepingDcModeKeepsOverallOverride();
	void replanRestoresUnsetOverallMode();
	void replanMultipleDiveComputers();
	void replanAnnouncesModeOnlyIfOverallChanged();
	void divemodeWithDcMode();
};

#endif // TESTDIVEMODECOMMANDS_H

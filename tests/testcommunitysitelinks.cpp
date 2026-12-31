// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "testcommunitysitelinks.h"
#include "commands/command.h"
#include "core/divelog.h"
#include "core/divesite.h"
#include "core/pref.h"

#include <memory>

void TestCommunitySiteLinks::initTestCase()
{
	Command::init();
}

void TestCommunitySiteLinks::init()
{
	prefs = default_prefs;
	divelog.clear();
	Command::clear();
}

void TestCommunitySiteLinks::cleanup()
{
	divelog.clear();
	Command::clear();
}

// Several sites can be linked to one community site, e.g. two dives from the
// same way in. Linking one leaves the others alone, also on undo and redo.
void TestCommunitySiteLinks::testSitesCanShareALink()
{
	const std::string ref("osm:node/3338691785");
	dive_site *first = divelog.sites.create("E1 to the wall");
	dive_site *second = divelog.sites.create("E1 shallow loop");
	first->ref = ref;

	Command::editDiveSiteRef(second, ref);
	QCOMPARE(first->ref, ref);
	QCOMPARE(second->ref, ref);
	QCOMPARE(divelog.sites.get_all_by_ref(ref).size(), (size_t)2);

	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	std::unique_ptr<QAction> redo(Command::redoAction(nullptr));
	undo->trigger();
	QCOMPARE(first->ref, ref);
	QCOMPARE(second->ref, std::string());
	QCOMPARE(divelog.sites.get_all_by_ref(ref), std::vector<dive_site *>{ first });
	redo->trigger();
	QCOMPARE(first->ref, ref);
	QCOMPARE(second->ref, ref);
}

// Unlinking one site leaves the others linked.
void TestCommunitySiteLinks::testUnlinkingLeavesTheOthersLinked()
{
	const std::string ref("osm:node/3338691785");
	dive_site *first = divelog.sites.create("E1 to the wall");
	dive_site *second = divelog.sites.create("E1 shallow loop");
	first->ref = ref;
	second->ref = ref;

	Command::editDiveSiteRef(first, std::string());
	QCOMPARE(first->ref, std::string());
	QCOMPARE(second->ref, ref);

	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	undo->trigger();
	QCOMPARE(first->ref, ref);
	QCOMPARE(second->ref, ref);
}

// Merging sites that share a link keeps it, whether or not the site they are
// merged into has it, and undo gives every site its own back.
void TestCommunitySiteLinks::testMergeKeepsASharedLink()
{
	const std::string ref("osm:node/3338691785");
	dive_site *first = divelog.sites.create("E1 to the wall");
	dive_site *second = divelog.sites.create("E1 shallow loop");
	dive_site *unlinked = divelog.sites.create("E1");
	first->ref = ref;
	second->ref = ref;
	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));

	Command::mergeDiveSites(first, { second });
	QCOMPARE(divelog.sites.get_all_by_ref(ref), std::vector<dive_site *>{ first });
	undo->trigger();
	QCOMPARE(divelog.sites.get_all_by_ref(ref).size(), (size_t)2);

	Command::mergeDiveSites(unlinked, { first, second });
	QCOMPARE(unlinked->ref, ref);
	undo->trigger();
	QCOMPARE(unlinked->ref, std::string());
	QCOMPARE(first->ref, ref);
	QCOMPARE(second->ref, ref);
}

// Merging a linked site into one without a link keeps the link, and undo
// gives it back. Merged sites with two different links give none.
void TestCommunitySiteLinks::testMergeKeepsTheLink()
{
	const std::string ref("osm:node/3338691785");
	dive_site *kept = divelog.sites.create("Gordons Bay");
	dive_site *merged = divelog.sites.create("Gordons");
	merged->ref = ref;

	Command::mergeDiveSites(kept, { kept, merged });
	QCOMPARE(kept->ref, ref);
	QCOMPARE(divelog.sites.get_all_by_ref(ref), std::vector<dive_site *>{ kept });

	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	std::unique_ptr<QAction> redo(Command::redoAction(nullptr));
	undo->trigger();
	QCOMPARE(kept->ref, std::string());
	QCOMPARE(merged->ref, ref);
	QCOMPARE(divelog.sites.get_all_by_ref(ref), std::vector<dive_site *>{ merged });
	redo->trigger();
	QCOMPARE(kept->ref, ref);
	undo->trigger();

	dive_site *other = divelog.sites.create("Gordons Bay north");
	other->ref = "osm:node/123";
	Command::mergeDiveSites(kept, { merged, other });
	QCOMPARE(kept->ref, std::string());
}

// Taking a community site's name and position is one undo step, and a value
// not given stays as it was.
void TestCommunitySiteLinks::testUpdateIsOneUndoStep()
{
	location_t mine = create_location(-33.868200, 151.297300);
	location_t theirs = create_location(-33.868028, 151.297556);
	dive_site *site = divelog.sites.create("Annie Miller wreck", mine);
	site->ref = "osm:node/14441488498";

	Command::editDiveSiteFromCommunity(site, std::string("SS Annie M Miller"), theirs);
	QCOMPARE(site->name, std::string("SS Annie M Miller"));
	QVERIFY(site->location == theirs);

	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	undo->trigger();
	QCOMPARE(site->name, std::string("Annie Miller wreck"));
	QVERIFY(site->location == mine);

	// Only the position.
	Command::editDiveSiteFromCommunity(site, std::nullopt, theirs);
	QCOMPARE(site->name, std::string("Annie Miller wreck"));
	QVERIFY(site->location == theirs);
}

QTEST_MAIN(TestCommunitySiteLinks) // QAction (undo and redo) needs a GUI application object

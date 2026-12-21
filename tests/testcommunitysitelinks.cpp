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

// A community site is linked to one site at most: linking another site moves
// the link, and undo puts it back where it was, in one step.
void TestCommunitySiteLinks::testLinkMovesFromAnotherSite()
{
	dive_site *first = divelog.sites.create("Gordons Bay");
	dive_site *second = divelog.sites.create("Gordons");
	first->ref = "osm:node/3338691785";

	Command::editDiveSiteRef(second, "osm:node/3338691785");
	QCOMPARE(first->ref, std::string());
	QCOMPARE(second->ref, std::string("osm:node/3338691785"));
	QCOMPARE(divelog.sites.get_by_ref("osm:node/3338691785"), second);

	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	std::unique_ptr<QAction> redo(Command::redoAction(nullptr));
	undo->trigger();
	QCOMPARE(first->ref, std::string("osm:node/3338691785"));
	QCOMPARE(second->ref, std::string());
	redo->trigger();
	QCOMPARE(first->ref, std::string());
	QCOMPARE(second->ref, std::string("osm:node/3338691785"));

	// Unlinking touches no other site.
	Command::editDiveSiteRef(second, std::string());
	QCOMPARE(first->ref, std::string());
	QCOMPARE(second->ref, std::string());
}

// A log saved elsewhere, or by hand, can hold one link on two sites. Linking
// a third takes it from both, and undo gives it back to both.
void TestCommunitySiteLinks::testLinkMovesFromEverySiteThatHasIt()
{
	const std::string ref("osm:node/3338691785");
	dive_site *first = divelog.sites.create("Gordons Bay");
	dive_site *second = divelog.sites.create("Gordons Bay north");
	dive_site *third = divelog.sites.create("Gordons");
	first->ref = ref;
	second->ref = ref;

	Command::editDiveSiteRef(third, ref);
	QCOMPARE(first->ref, std::string());
	QCOMPARE(second->ref, std::string());
	QCOMPARE(third->ref, ref);

	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	undo->trigger();
	QCOMPARE(first->ref, ref);
	QCOMPARE(second->ref, ref);
	QCOMPARE(third->ref, std::string());

	// Linking a site that already has the link still takes it from the other.
	Command::editDiveSiteRef(first, ref);
	QCOMPARE(first->ref, ref);
	QCOMPARE(second->ref, std::string());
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
	QCOMPARE(divelog.sites.get_by_ref(ref), kept);

	std::unique_ptr<QAction> undo(Command::undoAction(nullptr));
	std::unique_ptr<QAction> redo(Command::redoAction(nullptr));
	undo->trigger();
	QCOMPARE(kept->ref, std::string());
	QCOMPARE(merged->ref, ref);
	QCOMPARE(divelog.sites.get_by_ref(ref), merged);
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

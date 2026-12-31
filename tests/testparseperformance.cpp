// SPDX-License-Identifier: GPL-2.0
#include "testparseperformance.h"
#include "core/device.h"
#include "core/dive.h"
#include "core/divelog.h"
#include "core/divesite.h"
#include "core/errorhelper.h"
#include "core/trip.h"
#include "core/file.h"
#include "core/git-access.h"
#include "core/pref.h"
#include <QDir>
#include <QFile>
#include "QTextCodec"

#define LARGE_TEST_REPO "https://github.com/Subsurface/large-anonymous-sample-data"

// AI-generated (Claude)
// The git benchmark parses a local git repository that is created in a temporary
// directory from the largest sample dive log in the source tree. The large
// anonymous sample data repository is deliberately not used for it: every parse
// of a remote URL fetches from the network and keeps a cache below the user's
// real ~/.subsurface, which made this test slow, flaky and dependent on shared state.
#define FIXTURE_SOURCE SUBSURFACE_TEST_DATA "/dives/SampleDivesV2.ssrf"
#define FIXTURE_BRANCH "main"

void TestParsePerformance::initTestCase()
{
	TestBase::initTestCase();

	// Set UTF8 text codec as in real applications
	QTextCodec::setCodecForLocale(QTextCodec::codecForMib(106));

	// the default preferences are all that is needed: neither the user's settings
	// nor any proxy information are read, since nothing here talks to a server
	prefs = default_prefs;

	// some more necessary setup
	git_libgit2_init();

	// never try to sync with a remote: the fixture repository has none
	git_local_only = true;

	// AI-generated (Claude)
	// create the local git repository fixture
	QVERIFY(fixtureDir.isValid());
	std::string repoDir = fixtureDir.filePath("repo").toStdString();
	fixtureRepo = repoDir + "[" FIXTURE_BRANCH "]";
	QCOMPARE(git_create_local_repo(fixtureRepo), 0);
	QCOMPARE(parse_file(FIXTURE_SOURCE, &divelog), 0);
	fixtureDiveCount = divelog.dives.size();
	QVERIFY(fixtureDiveCount > 0);
	QCOMPARE(save_dives(fixtureRepo.c_str()), 0);
	clear_dive_file_data();
}

void TestParsePerformance::init()
{
}

void TestParsePerformance::cleanup()
{
	clear_dive_file_data();
}

void TestParsePerformance::cleanupTestCase()
{
	// AI-generated (Claude)
	// remove the fixture explicitly, so a failure to do so is reported
	QVERIFY(fixtureDir.remove());
}

void TestParsePerformance::parseSsrf()
{
	// parsing of a V2 file should work
	QFile largeSsrfFile(SUBSURFACE_TEST_DATA "/dives/large-anon.ssrf");
	if (!largeSsrfFile.exists()) {
		report_info("missing large sample data file - available at " LARGE_TEST_REPO);
		report_info("clone the repo, uncompress the file and copy it to " SUBSURFACE_TEST_DATA "/dives/large-anon.ssrf");
		return;
	}
	QBENCHMARK {
		parse_file(SUBSURFACE_TEST_DATA "/dives/large-anon.ssrf", &divelog);
	}
}

// AI-generated (Claude)
void TestParsePerformance::parseGit()
{
	// first make sure that the fixture can be loaded and has the expected content;
	// this is checked outside of the benchmark so that it doesn't affect the timing
	QCOMPARE(parse_file(fixtureRepo.c_str(), &divelog), 0);
	QCOMPARE(divelog.dives.size(), fixtureDiveCount);

	cleanup();

	int ret = 0;
	QBENCHMARK {
		ret = parse_file(fixtureRepo.c_str(), &divelog);
	}
	QCOMPARE(ret, 0);
	QVERIFY(divelog.dives.size() >= fixtureDiveCount);
}

QTEST_GUILESS_MAIN(TestParsePerformance)

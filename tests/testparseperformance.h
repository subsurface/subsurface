// SPDX-License-Identifier: GPL-2.0
#ifndef TESTPARSEPERFORMANCE_H
#define TESTPARSEPERFORMANCE_H

#include "testbase.h"

#include <QTemporaryDir>

#include <string>

class TestParsePerformance : public TestBase {
	Q_OBJECT
private slots:
	void initTestCase();
	void init();
	void cleanup();
	void cleanupTestCase();

	void parseSsrf();
	void parseGit();

private:
	// AI-generated (Claude)
	// Local git repository fixture, so the benchmark needs neither the network
	// nor the user's real ~/.subsurface cache and settings.
	QTemporaryDir fixtureDir;
	std::string fixtureRepo;
	size_t fixtureDiveCount = 0;
};

#endif

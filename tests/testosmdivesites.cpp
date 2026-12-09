// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "testosmdivesites.h"
#include "core/osmdivedata.h"
#include "core/pref.h"
#include "qt-models/osmdivesitemodel.h"

#include <QGeoCoordinate>
#include <QTemporaryDir>
#include <git2.h>

// Two lines from the daily extract, as published: one site per line.
static const QByteArray twoSites =
	"{\"type\":\"FeatureCollection\",\"attribution\":\"© OpenStreetMap contributors\",\"count\":2,\"features\":[\n"
	"{\"type\":\"Feature\",\"id\":\"node/429831145\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[151.324035,-33.718088]},"
	"\"properties\":{\"tags\":{\"name\":\"SS Duckenfield\",\"sport\":\"scuba_diving\"},\"version\":4}},\n"
	"{\"type\":\"Feature\",\"id\":\"way/1531265022\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[9.1310502,53.6986139]},"
	"\"properties\":{\"tags\":{\"sport\":\"scuba_diving\"},\"version\":1}}\n"
	"]}";

// Value of a role for one row, as QML would read it.
static QVariant role(const OsmDiveSiteModel &model, int row, int role)
{
	return model.data(model.index(row), role);
}

// Commit a sites.geojson holding text to the data branch of the bare
// repository at path, creating it if needed, as the extract's daily job does.
static bool commitSites(const std::string &path, const std::string &text)
{
	git_repository *repo = nullptr;
	if (git_repository_open(&repo, path.c_str()) && git_repository_init(&repo, path.c_str(), true))
		return false;
	git_object *parent = nullptr;
	if (git_revparse_single(&parent, repo, "refs/heads/data"))
		parent = nullptr; // the first commit
	git_oid blobId, treeId, commitId;
	git_treebuilder *builder = nullptr;
	git_tree *tree = nullptr;
	git_signature *sig = nullptr;
	bool ok = !git_blob_create_frombuffer(&blobId, repo, text.data(), text.size()) &&
		  !git_treebuilder_new(&builder, repo, nullptr) &&
		  !git_treebuilder_insert(nullptr, builder, "sites.geojson", &blobId, GIT_FILEMODE_BLOB) &&
		  !git_treebuilder_write(&treeId, builder) &&
		  !git_tree_lookup(&tree, repo, &treeId) &&
		  !git_signature_now(&sig, "Subsurface test", "test@example.com") &&
		  !git_commit_create_v(&commitId, repo, "refs/heads/data", sig, sig, nullptr, "Update dive sites",
				       tree, parent ? 1 : 0, reinterpret_cast<git_commit *>(parent));
	git_signature_free(sig);
	git_tree_free(tree);
	git_treebuilder_free(builder);
	git_object_free(parent);
	git_repository_free(repo);
	return ok;
}

// Metric units for the depths, and libgit2 for the fetches.
void TestOsmDiveSites::initTestCase()
{
	TestBase::initTestCase();
	prefs = default_prefs;
	git_libgit2_init();
}

// Each feature becomes a row with its position, name and OpenStreetMap page.
void TestOsmDiveSites::testReadsSites()
{
	OsmDiveSiteModel model;
	QVERIFY(model.loadFromJson(twoSites));
	QCOMPARE(model.rowCount(), 2);

	QGeoCoordinate first = role(model, 0, OsmDiveSiteModel::RoleCoordinate).value<QGeoCoordinate>();
	QCOMPARE(first.latitude(), -33.718088);
	QCOMPARE(first.longitude(), 151.324035);
	QCOMPARE(role(model, 0, OsmDiveSiteModel::RoleName).toString(), QString("SS Duckenfield"));
	QCOMPARE(role(model, 0, OsmDiveSiteModel::RoleUrl).toString(), QString("https://www.openstreetmap.org/node/429831145"));

	// Sites without a name are still shown.
	QCOMPARE(role(model, 1, OsmDiveSiteModel::RoleName).toString(), QString());
	QCOMPARE(role(model, 1, OsmDiveSiteModel::RoleUrl).toString(), QString("https://www.openstreetmap.org/way/1531265022"));
}

// The details say what kind of site it is and how deep, when the tags say so.
void TestOsmDiveSites::testDescribesSites()
{
	OsmDiveSiteModel model;
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"features\":["
		"{\"id\":\"node/1\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"historic\":\"wreck\",\"scuba_diving:maxdepth\":\"30\"}}},"
		"{\"id\":\"node/2\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"natural\":\"cave_entrance\"}}},"
		"{\"id\":\"node/3\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"natural\":\"reef\",\"scuba_diving:depth\":\"12\"}}},"
		"{\"id\":\"node/4\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"scuba_diving:maxdepth\":\"30-40\"}}},"
		"{\"id\":\"node/5\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"sport\":\"scuba_diving\"}}}"
		"]}"));
	QCOMPARE(model.rowCount(), 5);
	QCOMPARE(role(model, 0, OsmDiveSiteModel::RoleDetails).toString(), QString("Wreck, 30m"));
	QCOMPARE(role(model, 1, OsmDiveSiteModel::RoleDetails).toString(), QString("Cave"));
	QCOMPARE(role(model, 2, OsmDiveSiteModel::RoleDetails).toString(), QString("Reef, 12m"));
	QCOMPARE(role(model, 3, OsmDiveSiteModel::RoleDetails).toString(), QString());
	QCOMPARE(role(model, 4, OsmDiveSiteModel::RoleDetails).toString(), QString());
}

// Features without a usable point are skipped; the rest still load.
void TestOsmDiveSites::testSkipsUnusableFeatures()
{
	OsmDiveSiteModel model;
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"features\":["
		"{\"type\":\"Feature\",\"id\":\"node/1\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[200,95]},\"properties\":{\"tags\":{}}},"
		"{\"type\":\"Feature\",\"id\":\"node/2\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[]},\"properties\":{\"tags\":{}}},"
		"{\"type\":\"Feature\",\"id\":\"node/3\",\"properties\":{\"tags\":{}}},"
		"{\"type\":\"Feature\",\"id\":\"node/5\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[null,null]},\"properties\":{\"tags\":{}}},"
		"{\"type\":\"Feature\",\"id\":\"way/6\",\"geometry\":{\"type\":\"LineString\",\"coordinates\":[[1,2],[3,4]]},\"properties\":{\"tags\":{}}},"
		"{\"type\":\"Feature\",\"id\":\"node/4\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[7.2193,50.8022]},\"properties\":{\"tags\":{\"name\":\"Dive4life\"}}}"
		"]}"));
	QCOMPARE(model.rowCount(), 1);
	QCOMPARE(role(model, 0, OsmDiveSiteModel::RoleName).toString(), QString("Dive4life"));
}

// Broken or unexpected files are refused, and the sites already shown stay.
void TestOsmDiveSites::testRejectsWhatIsNotAFeatureCollection()
{
	OsmDiveSiteModel model;
	QVERIFY(model.loadFromJson(twoSites));
	QVERIFY(!model.loadFromJson("{\"type\":\"FeatureCollection\",\"features\":["));
	QVERIFY(!model.loadFromJson("<html>404: Not Found</html>"));
	QVERIFY(!model.loadFromJson("{\"type\":\"Feature\"}"));
	QVERIFY(!model.loadFromJson("{\"type\":\"FeatureCollection\",\"features\":null}"));
	QVERIFY(!model.loadFromJson("{\"type\":\"FeatureCollection\"}"));
	QVERIFY(!model.loadFromJson(""));
	QCOMPARE(model.rowCount(), 2);
	// An empty list is a valid, if surprising, extract.
	QVERIFY(model.loadFromJson("{\"type\":\"FeatureCollection\",\"features\":[]}"));
	QCOMPARE(model.rowCount(), 0);
}

// Each fetch brings the data branch's latest sites.geojson into the local copy.
void TestOsmDiveSites::testFetchesTheDataBranch()
{
	QTemporaryDir tmp;
	QVERIFY(tmp.isValid());
	std::string base = tmp.path().toStdString();
	std::string extract = base + "/osm-dive-data.git";
	std::string local = base + "/local";

	QVERIFY(commitSites(extract, "first"));
	QCOMPARE(osm_dive_data_fetch(local, extract, ""), 0);
	QCOMPARE(osm_dive_data_read(local), std::string("first"));
	QVERIFY(QFileInfo::exists(QString::fromStdString(local + "/FETCH_HEAD")));

	// The next day's commit arrives with the next fetch.
	QVERIFY(commitSites(extract, "second"));
	QCOMPARE(osm_dive_data_read(local), std::string("first"));
	QCOMPARE(osm_dive_data_fetch(local, extract, ""), 0);
	QCOMPARE(osm_dive_data_read(local), std::string("second"));

	// If the extract moves, the local copy follows it.
	std::string moved = base + "/moved.git";
	QVERIFY(commitSites(moved, "moved"));
	QCOMPARE(osm_dive_data_fetch(local, moved, ""), 0);
	QCOMPARE(osm_dive_data_read(local), std::string("moved"));

	// A failed fetch keeps the sites already fetched.
	QVERIFY(osm_dive_data_fetch(local, base + "/missing.git", "") != 0);
	QCOMPARE(osm_dive_data_read(local), std::string("moved"));
}

// Before anything is fetched there is nothing to read, whether or not the
// local copy has been created.
void TestOsmDiveSites::testReadsNothingBeforeTheFirstFetch()
{
	QTemporaryDir tmp;
	QVERIFY(tmp.isValid());
	std::string local = tmp.path().toStdString() + "/local";
	QCOMPARE(osm_dive_data_read(local), std::string());
	QVERIFY(osm_dive_data_fetch(local, tmp.path().toStdString() + "/missing.git", "") != 0);
	QCOMPARE(osm_dive_data_read(local), std::string());
}

QTEST_GUILESS_MAIN(TestOsmDiveSites)

// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "testcommunitysites.h"
#include "core/communitysites.h"
#include "core/dive.h"
#include "core/divelist.h"
#include "core/divelog.h"
#include "core/divesite.h"
#include "core/file.h"
#include "core/git-access.h"
#include "core/pref.h"
#include "qt-models/communitysitemodel.h"

#include <QGeoCoordinate>
#include <QTemporaryDir>
#include <QUrl>
#include <QUrlQuery>
#include <git2.h>

// Two lines from the daily OpenStreetMap extract, as published: one site per line.
static const QByteArray twoSites =
	"{\"type\":\"FeatureCollection\",\"attribution\":\"© OpenStreetMap contributors\",\"count\":2,\"features\":[\n"
	"{\"type\":\"Feature\",\"id\":\"node/429831145\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[151.324035,-33.718088]},"
	"\"properties\":{\"tags\":{\"name\":\"SS Duckenfield\",\"sport\":\"scuba_diving\",\"scuba_diving:divespot\":\"yes\"},\"version\":4}},\n"
	"{\"type\":\"Feature\",\"id\":\"way/1531265022\",\"geometry\":{\"type\":\"Point\",\"coordinates\":[9.1310502,53.6986139]},"
	"\"properties\":{\"tags\":{\"sport\":\"scuba_diving\"},\"version\":1}}\n"
	"]}";

// Value of a role for one row, as QML would read it.
static QVariant role(const CommunitySiteModel &model, int row, int role)
{
	return model.data(model.index(row), role);
}

// Commit a file at path holding text to branch of the bare repository at
// repoPath, creating the repository if needed, as a source's daily job does.
static bool commitFile(const std::string &repoPath, const std::string &branch, const char *path, const std::string &text)
{
	git_repository *repo = nullptr;
	if (git_repository_open(&repo, repoPath.c_str()) && git_repository_init(&repo, repoPath.c_str(), true))
		return false;
	std::string ref = "refs/heads/" + branch;
	git_object *parent = nullptr;
	if (git_revparse_single(&parent, repo, ref.c_str()))
		parent = nullptr; // the first commit
	git_oid blobId, treeId, commitId;
	git_treebuilder *builder = nullptr;
	git_tree *tree = nullptr;
	git_signature *sig = nullptr;
	bool ok = !git_blob_create_frombuffer(&blobId, repo, text.data(), text.size()) &&
		  !git_treebuilder_new(&builder, repo, nullptr) &&
		  !git_treebuilder_insert(nullptr, builder, path, &blobId, GIT_FILEMODE_BLOB) &&
		  !git_treebuilder_write(&treeId, builder) &&
		  !git_tree_lookup(&tree, repo, &treeId) &&
		  !git_signature_now(&sig, "Subsurface test", "test@example.com") &&
		  !git_commit_create_v(&commitId, repo, ref.c_str(), sig, sig, nullptr, "Update dive sites",
				       tree, parent ? 1 : 0, reinterpret_cast<git_commit *>(parent));
	git_signature_free(sig);
	git_tree_free(tree);
	git_treebuilder_free(builder);
	git_object_free(parent);
	git_repository_free(repo);
	return ok;
}

// Remove branch from the bare repository at repoPath, as a source might.
static bool deleteBranch(const std::string &repoPath, const std::string &branch)
{
	git_repository *repo = nullptr;
	git_reference *ref = nullptr;
	bool ok = !git_repository_open(&repo, repoPath.c_str()) &&
		  !git_reference_lookup(&ref, repo, ("refs/heads/" + branch).c_str()) &&
		  !git_reference_delete(ref);
	git_reference_free(ref);
	git_repository_free(repo);
	return ok;
}

// Metric units for the depths, and libgit2 for the fetches.
void TestCommunitySites::initTestCase()
{
	TestBase::initTestCase();
	prefs = default_prefs;
	git_libgit2_init();
}

// Each feature becomes a row with its position, name, OpenStreetMap page and
// the link a dive log would keep.
void TestCommunitySites::testReadsSites()
{
	CommunitySiteModel model;
	QVERIFY(model.loadFromJson(twoSites));
	QCOMPARE(model.rowCount(), 2);
	QCOMPARE(model.attribution(), QString("© OpenStreetMap contributors"));

	QGeoCoordinate first = role(model, 0, CommunitySiteModel::RoleCoordinate).value<QGeoCoordinate>();
	QCOMPARE(first.latitude(), -33.718088);
	QCOMPARE(first.longitude(), 151.324035);
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleName).toString(), QString("SS Duckenfield"));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleUrl).toString(), QString("https://www.openstreetmap.org/node/429831145"));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleRef).toString(), QString("osm:node/429831145"));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleHint).toBool(), false);

	// Sites without a name are still shown.
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleName).toString(), QString());
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleUrl).toString(), QString("https://www.openstreetmap.org/way/1531265022"));
}

// A site without a name tag is called by the best thing its tags have, and if
// they have nothing, the title says what it is rather than "dive site".
void TestCommunitySites::testCallsSitesByWhatTheyHave()
{
	struct Case {
		const char *tags;
		const char *name;
		const char *title;
	};
	const std::vector<Case> cases {
		{ "\"name\":\"Shiprock\",\"name:en\":\"Ship Rock\",\"scuba_diving:divespot\":\"yes\"", "Shiprock", "Shiprock" },
		{ "\"name\":\" \",\"name:en\":\"Ship Rock\"", "Ship Rock", "Ship Rock" },
		{ "\"scuba_diving:divespot\":\"Fairy Bower\"", "Fairy Bower", "Fairy Bower" },
		{ "\"scuba_diving:divespot\":\"water_tube\"", "", "Dive site without a name" },
		{ "\"scuba_diving:divespot\":\"Yes\"", "", "Dive site without a name" },
		{ "\"scuba_diving:divespot\":\"Water_tube\"", "", "Dive site without a name" },
		{ "\"scuba_diving:divespot\":\"Attraction \",\"ref\":\"7\"", "Attraction 7", "Attraction 7" },
		{ "\"scuba_diving:divespot\":\"attraction\",\"name:en\":\"Stone lion\",\"description\":\"By the steps\"", "Stone lion", "Stone lion" },
		{ "\"scuba_diving:divespot\":\"*\"", "", "Dive site without a name" },
		{ "\"scuba_diving:divespot\":\"attraction\",\"ref\":\"25\",\"description\":\"Numbered drum\"", "Numbered drum (25)", "Numbered drum (25)" },
		{ "\"scuba_diving:divespot\":\"attraction\",\"description:en\":\"Stone lion\"", "Stone lion", "Stone lion" },
		{ "\"scuba_diving:divespot\":\"attraction\",\"ref\":\"25\"", "Attraction 25", "Attraction 25" },
		{ "\"scuba_diving:divespot\":\"attraction\"", "", "Attraction without a name" },
		{ "\"scuba_diving:divespot\":\"entry\"", "", "Entry point without a name" },
		{ "\"scuba_diving:divespot\":\"access_point\"", "", "Entry point without a name" },
		// Only an attraction is called by its description.
		{ "\"scuba_diving:divespot\":\"yes\",\"ref\":\"7\",\"description\":\"Shallow and calm\"", "", "Dive site without a name" }
	};
	// A name beside the tags is a name, so comes before all of these.
	CommunitySiteModel beside;
	QVERIFY(beside.loadFromJson("{\"type\":\"FeatureCollection\",\"features\":[{\"id\":\"node/1\",\"geometry\":{\"coordinates\":[1,1]},"
		"\"properties\":{\"name\":\"Stone lion\",\"tags\":{\"scuba_diving:divespot\":\"attraction\",\"description\":\"By the steps\"}}}]}"));
	QCOMPARE(role(beside, 0, CommunitySiteModel::RoleTitle).toString(), QString("Stone lion"));
	for (const Case &c: cases) {
		CommunitySiteModel model;
		QByteArray json = QByteArray("{\"type\":\"FeatureCollection\",\"features\":[{\"id\":\"node/1\",\"geometry\":{\"coordinates\":[1,1]},"
					     "\"properties\":{\"tags\":{") + c.tags + "}}}]}";
		QVERIFY(model.loadFromJson(json));
		QCOMPARE(role(model, 0, CommunitySiteModel::RoleName).toString(), QString(c.name));
		QCOMPARE(role(model, 0, CommunitySiteModel::RoleTitle).toString(), QString(c.title));
	}
}

// The site a flag's card suggests linking to is the nearest that can be a
// dive's site, if one is near enough. 0.001 degrees north is about 111 m.
void TestCommunitySites::testFindsTheNearestDiveSite()
{
	CommunitySiteModel model;
	const location_t here = create_location(-33.916000, 151.264000);
	QCOMPARE(model.nearestPickable(here, 150), nullptr);
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"attribution\":\"OpenStreetMap\",\"features\":["
		"{\"id\":\"node/1\",\"geometry\":{\"coordinates\":[151.264,-33.915]},\"properties\":{\"tags\":{\"name\":\"Further\",\"scuba_diving:divespot\":\"yes\"}}},"
		"{\"id\":\"node/2\",\"geometry\":{\"coordinates\":[151.264,-33.9155]},\"properties\":{\"tags\":{\"name\":\"Nearer\",\"scuba_diving:divespot\":\"yes\"}}},"
		"{\"id\":\"node/3\",\"geometry\":{\"coordinates\":[151.264,-33.916]},\"properties\":{\"tags\":{\"name\":\"Drum\",\"scuba_diving:divespot\":\"attraction\"}}},"
		"{\"id\":\"node/4\",\"geometry\":{\"coordinates\":[0,0]},\"properties\":{\"tags\":{\"name\":\"Null Island\",\"scuba_diving:divespot\":\"yes\"}}}"
		"]}"));
	const CommunitySiteModel::Site *found = model.nearestPickable(here, 150);
	QVERIFY(found);
	QCOMPARE(found->ref, QString("osm:node/2"));
	QCOMPARE(model.nearestPickable(here, 50), nullptr);
	// A site without a position is near nothing.
	QCOMPARE(model.nearestPickable(location_t(), 150), nullptr);
}

// The details say what kind of site it is and how deep, when the tags say so.
void TestCommunitySites::testDescribesSites()
{
	CommunitySiteModel model;
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"features\":["
		"{\"id\":\"node/1\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"historic\":\"wreck\",\"scuba_diving:maxdepth\":\"30\"}}},"
		"{\"id\":\"node/2\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"natural\":\"cave_entrance\"}}},"
		"{\"id\":\"node/3\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"natural\":\"reef\",\"scuba_diving:depth\":\"12\"}}},"
		"{\"id\":\"node/4\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"scuba_diving:maxdepth\":\"30-40\"}}},"
		"{\"id\":\"node/5\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"sport\":\"scuba_diving\"}}},"
		"{\"id\":\"node/6\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"scuba_diving:divespot\":\"access_point\"}}},"
		"{\"id\":\"node/7\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"scuba_diving:maxdepth\":\"1e100\"}}},"
		"{\"id\":\"node/8\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"scuba_diving:maxdepth\":\"inf\"}}}"
		"]}"));
	QCOMPARE(model.rowCount(), 8);
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleDetails).toString(), QString("Wreck, 30m"));
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleDetails).toString(), QString("Cave"));
	QCOMPARE(role(model, 2, CommunitySiteModel::RoleDetails).toString(), QString("Reef, 12m"));
	QCOMPARE(role(model, 3, CommunitySiteModel::RoleDetails).toString(), QString());
	QCOMPARE(role(model, 4, CommunitySiteModel::RoleDetails).toString(), QString());
	QCOMPARE(role(model, 5, CommunitySiteModel::RoleDetails).toString(), QString("Entry point"));
	// Deeper than any sea: left out rather than overflowing.
	QCOMPARE(role(model, 6, CommunitySiteModel::RoleDetails).toString(), QString());
	QCOMPARE(role(model, 7, CommunitySiteModel::RoleDetails).toString(), QString());
}

// Features without a usable point are skipped; the rest still load.
void TestCommunitySites::testSkipsUnusableFeatures()
{
	CommunitySiteModel model;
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
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleName).toString(), QString("Dive4life"));

	// Ids that couldn't come back the same from a saved log make no link, and
	// nor does an OpenStreetMap id that names no OpenStreetMap object. Names
	// lose the spaces around them, and long names and credits are cut.
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"attribution\":\"" + QByteArray(1000, 'c') + " OpenStreetMap\",\"features\":["
		"{\"id\":\"node/1 \",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"name\":\" Blue Hole \"}},"
		"{\"id\":\"site-17\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"name\":\"" + QByteArray(1000, 'n') + "\"}},"
		"{\"id\":\"node/2\",\"geometry\":{\"coordinates\":[1,1]}}"
		"]}"));
	QCOMPARE(model.rowCount(), 3);
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleRef).toString(), QString());
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleName).toString(), QString("Blue Hole"));
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleRef).toString(), QString());
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleUrl).toString(), QString());
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleName).toString().size(), 200);
	QCOMPARE(role(model, 2, CommunitySiteModel::RoleRef).toString(), QString("osm:node/2"));
	QCOMPARE(model.attribution().size(), 300);
	// A color that isn't one gives the default.
	CommunitySiteSource odd { "Odd", "https://example.com/x.git", "main", "sites.geojson", "#fff", false, true };
	QVERIFY(model.loadFromJson("{\"type\":\"FeatureCollection\",\"features\":[{\"id\":\"node/1\",\"geometry\":{\"coordinates\":[1,1]}}]}", odd));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleColour).toString(), QString("#ffffff"));
	odd.colour = "not a color";
	QVERIFY(model.loadFromJson("{\"type\":\"FeatureCollection\",\"features\":[{\"id\":\"node/1\",\"geometry\":{\"coordinates\":[1,1]}}]}", odd));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleColour).toString(), QString("#1769aa"));
}

// Broken or unexpected files are refused, and the sites already shown stay.
void TestCommunitySites::testRejectsWhatIsNotAFeatureCollection()
{
	CommunitySiteModel model;
	QVERIFY(model.loadFromJson(twoSites));
	QVERIFY(!model.loadFromJson("{\"type\":\"FeatureCollection\",\"features\":["));
	QVERIFY(!model.loadFromJson("<html>404: Not Found</html>"));
	QVERIFY(!model.loadFromJson("{\"type\":\"Feature\"}"));
	QVERIFY(!model.loadFromJson("{\"type\":\"FeatureCollection\",\"features\":null}"));
	QVERIFY(!model.loadFromJson("{\"type\":\"FeatureCollection\"}"));
	QVERIFY(!model.loadFromJson(""));
	QCOMPARE(model.rowCount(), 2);
	// An empty list is a valid, if surprising, file.
	QVERIFY(model.loadFromJson("{\"type\":\"FeatureCollection\",\"features\":[]}"));
	QCOMPARE(model.rowCount(), 0);
}

// A file that names its source links its sites under that name, takes the
// colour of the source in the preferences, and links to its own pages.
void TestCommunitySites::testSourcesNameTheirLinks()
{
	CommunitySiteSource secret { "Secret", "https://example.com/secret.git", "main", "sites.geojson", "#c62828", false, true };
	CommunitySiteModel model;
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"source\":\"top-secret\",\"attribution\":\"Nobody\",\"features\":["
		"{\"id\":\"site/1\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"url\":\"https://example.com/1\",\"tags\":{\"name\":\"Atlantis\"}}},"
		"{\"id\":\"site/2\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"name\":\"Lemuria\"}}"
		"]}", secret));
	QCOMPARE(model.rowCount(), 2);
	QCOMPARE(model.attribution(), QString("Nobody"));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleRef).toString(), QString("top-secret:site/1"));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleColour).toString(), QString("#c62828"));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleUrl).toString(), QString("https://example.com/1"));
	// A name can also sit directly in the properties.
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleName).toString(), QString("Lemuria"));
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleUrl).toString(), QString());

	// A source goes by the name the user gave it, or else by the file's.
	const char *named = "{\"type\":\"FeatureCollection\",\"source\":\"secret\",\"name\":\"Top secret dive sites\","
			    "\"features\":[{\"id\":1,\"geometry\":{\"coordinates\":[1,1]}}]}";
	QVERIFY(model.loadFromJson(named, secret));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleSourceName).toString(), QString("Secret"));
	CommunitySiteSource unnamed = secret;
	unnamed.name.clear();
	QVERIFY(model.loadFromJson(named, unnamed));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleSourceName).toString(), QString("Top secret dive sites"));

	// A file that gives itself no short name, and isn't from OpenStreetMap,
	// is shown, but its sites have no links, so can't be a dive's site.
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"features\":[{\"id\":7,\"geometry\":{\"coordinates\":[1,1]},"
		"\"properties\":{\"tags\":{\"scuba_diving:divespot\":\"yes\"}}}]}", secret));
	QCOMPARE(model.rowCount(), 1);
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleRef).toString(), QString());
	QCOMPARE(role(model, 0, CommunitySiteModel::RolePickable).toBool(), false);

	// An id can be a number.
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"source\":\"secret\",\"features\":[{\"id\":7,\"geometry\":{\"coordinates\":[1,1]}}]}", secret));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleRef).toString(), QString("secret:7"));

	// A number is read as a double, exact only below 2^53: 2^53 - 1 is
	// kept, but a larger number, which may have changed already, or a
	// fraction, gives no link.
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"source\":\"secret\",\"features\":["
		"{\"id\":9007199254740991,\"geometry\":{\"coordinates\":[1,1]}},"
		"{\"id\":9007199254740993,\"geometry\":{\"coordinates\":[2,2]}},"
		"{\"id\":1.5,\"geometry\":{\"coordinates\":[3,3]}}"
		"]}", secret));
	QCOMPARE(model.rowCount(), 3);
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleRef).toString(), QString("secret:9007199254740991"));
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleRef).toString(), QString());
	QCOMPARE(role(model, 2, CommunitySiteModel::RoleRef).toString(), QString());

	// A source's page must be a web page: a local file or another
	// program's link is dropped, and the card names the site it opens.
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"source\":\"secret\",\"features\":["
		"{\"id\":\"a\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"url\":\"file:///etc/passwd\"}},"
		"{\"id\":\"b\",\"geometry\":{\"coordinates\":[2,2]},\"properties\":{\"url\":\"mailto:someone@example.com\"}},"
		"{\"id\":\"c\",\"geometry\":{\"coordinates\":[3,3]},\"properties\":{\"url\":\"https://dives.example.org/c\"}}"
		"]}", secret));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleUrl).toString(), QString());
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleUrl).toString(), QString());
	QCOMPARE(role(model, 2, CommunitySiteModel::RoleUrl).toString(), QString("https://dives.example.org/c"));
	QCOMPARE(role(model, 2, CommunitySiteModel::RoleLinkText).toString(), QString("Open on dives.example.org"));

	// A long host keeps its end, which names whose site it is.
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"source\":\"secret\",\"features\":["
		"{\"id\":\"a\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"url\":"
		"\"https://dives.example.org.with-a-very-long-name-indeed.attacker.net/a\"}}"
		"]}", secret));
	QString linkText = role(model, 0, CommunitySiteModel::RoleLinkText).toString();
	QCOMPARE(linkText, QString("Open on …th-a-very-long-name-indeed.attacker.net"));
	QCOMPARE(linkText.size(), QString("Open on ").size() + 40);

	// A ref names one site: a second feature with the same id is left out.
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"source\":\"secret\",\"features\":["
		"{\"id\":\"a\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"name\":\"First\"}},"
		"{\"id\":\"a\",\"geometry\":{\"coordinates\":[2,2]},\"properties\":{\"name\":\"Second\"}}"
		"]}", secret));
	QCOMPARE(model.rowCount(), 1);
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleName).toString(), QString("First"));

	// A very long short name or id makes no link, as every link repeats it.
	QByteArray longName(100000, 'a');
	QVERIFY(model.loadFromJson("{\"type\":\"FeatureCollection\",\"source\":\"" + longName + "\",\"features\":["
				   "{\"id\":\"a\",\"geometry\":{\"coordinates\":[1,1]}}]}", secret));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleRef).toString(), QString());
	// Nor is a refused name taken as OpenStreetMap from the attribution.
	QVERIFY(model.loadFromJson("{\"type\":\"FeatureCollection\",\"source\":\"" + longName + "\",\"attribution\":\"OpenStreetMap\",\"features\":["
				   "{\"id\":\"node/12\",\"geometry\":{\"coordinates\":[1,1]}}]}", secret));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleRef).toString(), QString());
	QVERIFY(model.loadFromJson("{\"type\":\"FeatureCollection\",\"source\":\"Top secret\",\"attribution\":\"OpenStreetMap\",\"features\":["
				   "{\"id\":\"node/12\",\"geometry\":{\"coordinates\":[1,1]}}]}", secret));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleRef).toString(), QString());
	QVERIFY(model.loadFromJson("{\"type\":\"FeatureCollection\",\"source\":\"osm\",\"features\":["
				   "{\"id\":\"node/" + QByteArray(100000, '1') + "\",\"geometry\":{\"coordinates\":[1,1]}}]}", secret));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleRef).toString(), QString());
}

// Two sources with one short name would give one link to two sites: the
// first keeps it, and the second learns which source has it.
void TestCommunitySites::testShortNamesAreNotShared()
{
	std::map<QString, QString> owners;
	QCOMPARE(CommunitySiteModel::claimShortName(owners, "osm", "OpenStreetMap"), std::optional<QString>());
	QCOMPARE(CommunitySiteModel::claimShortName(owners, "top-secret", "Top secret dive sites"), std::optional<QString>());
	QCOMPARE(CommunitySiteModel::claimShortName(owners, "osm", "Copy of OpenStreetMap"), std::optional<QString>("OpenStreetMap"));
	// A source without a name still has its short name.
	QCOMPARE(CommunitySiteModel::claimShortName(owners, "unnamed", QString()), std::optional<QString>());
	QCOMPARE(CommunitySiteModel::claimShortName(owners, "unnamed", "Second"), std::optional<QString>(QString()));
	QCOMPARE(owners.size(), (size_t)3);

	// What a short name may be, checked without recursion however long.
	QVERIFY(community_short_name_valid("dive-sites.net"));
	QVERIFY(community_short_name_valid("top_secret-2"));
	QVERIFY(!community_short_name_valid("Top secret"));
	QVERIFY(!community_short_name_valid(".hidden"));
	QVERIFY(!community_short_name_valid(""));
	QVERIFY(community_short_name_valid(std::string(100000, 'a')));
	QVERIFY(!community_short_name_valid(std::string(100000, 'a') + ":"));
}

// Only a dive site itself can be a dive's site: not its way in, nor
// something to see there, nor a place still to map.
void TestCommunitySites::testOnlyDiveSitesCanBePicked()
{
	CommunitySiteModel model;
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"attribution\":\"© OpenStreetMap contributors\",\"features\":["
		"{\"id\":\"node/1\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"scuba_diving:divespot\":\"yes\"}}},"
		"{\"id\":\"node/2\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"scuba_diving:divespot\":\"access_point\"}}},"
		"{\"id\":\"node/3\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"scuba_diving:divespot\":\"attraction\"}}},"
		"{\"id\":\"node/4\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"sport\":\"scuba_diving\"}}},"
		// Without an id there is nothing for a dive's site to link to.
		"{\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"scuba_diving:divespot\":\"yes\"}}}"
		"]}"));
	QCOMPARE(role(model, 0, CommunitySiteModel::RolePickable).toBool(), true);
	QCOMPARE(role(model, 1, CommunitySiteModel::RolePickable).toBool(), false);
	QCOMPARE(role(model, 2, CommunitySiteModel::RolePickable).toBool(), false);
	QCOMPARE(role(model, 3, CommunitySiteModel::RolePickable).toBool(), false);
	QCOMPARE(role(model, 4, CommunitySiteModel::RolePickable).toBool(), false);
}

// A hint is drawn in its source's colour, can't be picked, and links to the
// page that maps it, with the pin and name filled in.
void TestCommunitySites::testHintsLinkToTheMappingPage()
{
	CommunitySiteSource todo { "To map", "https://example.com/x.git", "todo", "todo.geojson", "#e8710a", true, true };
	CommunitySiteModel model;
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"source\":\"dive-sites.net\",\"features\":["
		"{\"id\":\"dive-sites.net/2175915\",\"geometry\":{\"coordinates\":[9.281,47.688]},"
		"\"properties\":{\"name\":\"Krebsgarten & Co\",\"confidence\":62,\"tags\":{\"scuba_diving:divespot\":\"yes\"}}}"
		"]}", todo));
	QCOMPARE(model.rowCount(), 1);
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleHint).toBool(), true);
	QCOMPARE(role(model, 0, CommunitySiteModel::RolePickable).toBool(), false);
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleColour).toString(), QString("#e8710a"));
	QUrl url(role(model, 0, CommunitySiteModel::RoleUrl).toString());
	QCOMPARE(url.host(), QString("notionparallax.github.io"));
	QUrlQuery query(url);
	QCOMPARE(query.queryItemValue("lat"), QString("47.688000"));
	QCOMPARE(query.queryItemValue("lon"), QString("9.281000"));
	QCOMPARE(query.queryItemValue("name", QUrl::FullyDecoded), QString("Krebsgarten & Co"));
	// A hint is never what a log's link finds, only the map's card.
	QVERIFY(!model.find("dive-sites.net:dive-sites.net/2175915"));
	QVERIFY(model.find("dive-sites.net:dive-sites.net/2175915", true));
}

// Each fetch brings a branch's latest file into the local copy. Two branches
// of one repository are fetched and read separately.
void TestCommunitySites::testFetchesABranch()
{
	QTemporaryDir tmp;
	QVERIFY(tmp.isValid());
	std::string base = tmp.path().toStdString();
	std::string source = base + "/osm-dive-data.git";
	std::string local = base + "/local";
	std::string localTodo = base + "/local-todo";

	QVERIFY(commitFile(source, "data", "sites.geojson", "first"));
	QVERIFY(commitFile(source, "todo", "todo.geojson", "to map"));
	QCOMPARE(community_sites_fetch(local, source, "data", "sites.geojson", ""), 0);
	QCOMPARE(community_sites_read(local, "data", "sites.geojson"), std::string("first"));
	QVERIFY(community_sites_has(local, "data", "sites.geojson"));
	QVERIFY(!community_sites_has(local, "data", "other.geojson"));
	QVERIFY(QFileInfo::exists(QString::fromStdString(local + "/FETCH_HEAD")));
	// Only the branch asked for is fetched.
	QCOMPARE(community_sites_read(local, "todo", "todo.geojson"), std::string());
	QCOMPARE(community_sites_fetch(localTodo, source, "todo", "todo.geojson", ""), 0);
	QCOMPARE(community_sites_read(localTodo, "todo", "todo.geojson"), std::string("to map"));

	// The next day's commit arrives with the next fetch.
	QVERIFY(commitFile(source, "data", "sites.geojson", "second"));
	QCOMPARE(community_sites_read(local, "data", "sites.geojson"), std::string("first"));
	QCOMPARE(community_sites_fetch(local, source, "data", "sites.geojson", ""), 0);
	QCOMPARE(community_sites_read(local, "data", "sites.geojson"), std::string("second"));

	// If the source moves, the local copy follows it.
	std::string moved = base + "/moved.git";
	QVERIFY(commitFile(moved, "data", "sites.geojson", "moved"));
	QCOMPARE(community_sites_fetch(local, moved, "data", "sites.geojson", ""), 0);
	QCOMPARE(community_sites_read(local, "data", "sites.geojson"), std::string("moved"));

	// A failed fetch keeps the sites already fetched, and says why it failed.
	std::string message;
	QVERIFY(community_sites_fetch(local, base + "/missing.git", "data", "sites.geojson", "", &message) != 0);
	QVERIFY(!message.empty());
	QCOMPARE(community_sites_read(local, "data", "sites.geojson"), std::string("moved"));
	// So does asking for a branch the source doesn't have, or a file the branch doesn't have.
	QVERIFY(community_sites_fetch(local, moved, "nonexistent", "sites.geojson", "", &message) != 0);
	QCOMPARE(message, std::string("there is no branch named nonexistent"));
	QVERIFY(community_sites_fetch(local, moved, "data", "missing.geojson", "", &message) != 0);
	QCOMPARE(message, std::string("branch data has no file named missing.geojson"));
	QCOMPARE(community_sites_read(local, "data", "sites.geojson"), std::string("moved"));
	// Nor does a new commit that drops the file: the last good one stays.
	QVERIFY(commitFile(moved, "data", "other.geojson", "elsewhere"));
	QVERIFY(community_sites_fetch(local, moved, "data", "sites.geojson", "", &message) != 0);
	QCOMPARE(community_sites_read(local, "data", "sites.geojson"), std::string("moved"));
	// Nor if that fetch also fails late, once the branch may have moved: here
	// a crash has left the lock of the file libgit2 writes last.
	QFile lock(QString::fromStdString(local + "/FETCH_HEAD.lock"));
	QVERIFY(lock.open(QIODevice::WriteOnly));
	lock.close();
	QVERIFY(community_sites_fetch(local, moved, "data", "sites.geojson", "", &message) != 0);
	QCOMPARE(community_sites_read(local, "data", "sites.geojson"), std::string("moved"));
	QVERIFY(lock.remove());
	// A branch that never had the file is left as if never fetched.
	QVERIFY(community_sites_fetch(localTodo, moved, "data", "sites.geojson", "", &message) != 0);
	QVERIFY(!community_sites_has(localTodo, "data", "sites.geojson"));
	// A branch the source has since removed is missing too, though the copy
	// keeps its last good file.
	QVERIFY(deleteBranch(source, "todo"));
	QVERIFY(community_sites_fetch(localTodo, source, "todo", "todo.geojson", "", &message) != 0);
	QCOMPARE(message, std::string("there is no branch named todo"));
	QCOMPARE(community_sites_read(localTodo, "todo", "todo.geojson"), std::string("to map"));
}

// The wait after a failed fetch doubles with each failure, from an hour up to
// the fetch period.
void TestCommunitySites::testWaitsLongerAfterEachFailure()
{
	const int hour = 60 * 60;
	const int day = 24 * hour;
	QCOMPARE(CommunitySiteModel::retryWaitSecs(0, day), hour);
	QCOMPARE(CommunitySiteModel::retryWaitSecs(1, day), hour);
	QCOMPARE(CommunitySiteModel::retryWaitSecs(2, day), 2 * hour);
	QCOMPARE(CommunitySiteModel::retryWaitSecs(4, day), 8 * hour);
	QCOMPARE(CommunitySiteModel::retryWaitSecs(6, day), day); // 32 hours, capped at the period
	QCOMPARE(CommunitySiteModel::retryWaitSecs(1000, day), day);
	QCOMPARE(CommunitySiteModel::retryWaitSecs(3, 3 * hour), 3 * hour);
	QCOMPARE(CommunitySiteModel::retryWaitSecs(1000, 0), day); // no fetch period
	QCOMPARE(CommunitySiteModel::retryWaitSecs(5, 1), hour); // never less than an hour
}

// Before anything is fetched there is nothing to read, whether or not the
// local copy has been created.
void TestCommunitySites::testReadsNothingBeforeTheFirstFetch()
{
	QTemporaryDir tmp;
	QVERIFY(tmp.isValid());
	std::string local = tmp.path().toStdString() + "/local";
	QCOMPARE(community_sites_read(local, "data", "sites.geojson"), std::string());
	QVERIFY(community_sites_fetch(local, tmp.path().toStdString() + "/missing.git", "data", "sites.geojson", "") != 0);
	QCOMPARE(community_sites_read(local, "data", "sites.geojson"), std::string());
}

// The sources survive the trip to the settings and back. An empty list stays
// empty, no text gives the defaults, and broken text gives none.
void TestCommunitySites::testKeepsSourcesInTheSettings()
{
	std::vector<CommunitySiteSource> sources = qPrefCommunitySites::default_sources();
	QCOMPARE(sources.size(), (size_t)2);
	QCOMPARE(sources[0].enabled, true);
	QCOMPARE(sources[1].hints, true);
	QCOMPARE(sources[1].enabled, false);
	sources.push_back({ "Secret", "https://example.com/secret.git", "main", "sites.geojson", "#c62828", false, true });
	QVERIFY(qPrefCommunitySites::fromJson(qPrefCommunitySites::toJson(sources)) == sources);
	QVERIFY(qPrefCommunitySites::fromJson("[]").empty());
	QVERIFY(qPrefCommunitySites::fromJson("") == qPrefCommunitySites::default_sources());
	// Broken settings give no sources, rather than turning the defaults back on.
	QVERIFY(qPrefCommunitySites::fromJson("not json").empty());
	std::vector<CommunitySiteSource> typed = qPrefCommunitySites::fromJson("[1, {\"url\": \"a\", \"enabled\": \"false\"}, {\"url\": \"b\"}]");
	QCOMPARE(typed.size(), (size_t)2);
	QVERIFY(!typed[0].enabled);
	QVERIFY(typed[1].enabled);
	// The default names are saved in English and shown translated.
	QCOMPARE(qPrefCommunitySites::default_sources()[0].name, QString("OpenStreetMap"));
	QCOMPARE(qPrefCommunitySites::saved_name(qPrefCommunitySites::shown_name("OpenStreetMap")), QString("OpenStreetMap"));
	QCOMPARE(qPrefCommunitySites::shown_name("My club"), QString("My club"));
	// A period typed into the settings by hand is kept in range.
	qPrefCommunitySites::set_fetch_period_hours(600000);
	QCOMPARE(qPrefCommunitySites::fetch_period_hours(), 168);
	qPrefCommunitySites::set_fetch_period_hours(24);
}

// What a diver pastes into the site's Community site field: OpenStreetMap's
// forms become "osm:" links; another source's link is kept; anything else
// is refused.
void TestCommunitySites::testReadsPastedLinks()
{
	QCOMPARE(community_ref_from_text("node/3338691785"), std::string("osm:node/3338691785"));
	QCOMPARE(community_ref_from_text("  3338691785 "), std::string("osm:node/3338691785"));
	QCOMPARE(community_ref_from_text("osm:way/42"), std::string("osm:way/42"));
	QCOMPARE(community_ref_from_text("https://www.openstreetmap.org/node/3338691785#map=19/-33.91/151.26"),
		 std::string("osm:node/3338691785"));
	QCOMPARE(community_ref_from_text("openstreetmap.org/Node/12/history"), std::string("osm:node/12"));
	QCOMPARE(community_ref_from_text("top-secret:site/3"), std::string("top-secret:site/3"));
	QCOMPARE(community_ref_from_text("dive-sites.net:site/3"), std::string("dive-sites.net:site/3"));
	QCOMPARE(community_ref_from_text(std::string(100000, 'a') + ":1"), std::string());
	QCOMPARE(community_ref_from_text("Gordons Bay"), std::string());
	QCOMPARE(community_ref_from_text("osm:node/abc"), std::string());
	QCOMPARE(community_ref_from_text("https://example.com/node/12"), std::string());
	QCOMPARE(community_ref_from_text(""), std::string());
	QCOMPARE(community_ref_from_text("OSM:Way/42"), std::string("osm:way/42"));
	// Zeros in front go, as the extract has none; OpenStreetMap's numbers
	// have 19 digits at most, and none is 0.
	QCOMPARE(community_ref_from_text("0123"), std::string("osm:node/123"));
	QCOMPARE(community_ref_from_text("node/007"), std::string("osm:node/7"));
	QCOMPARE(community_ref_from_text("node/0"), std::string());
	QCOMPARE(community_ref_from_text(std::string(20, '9')), std::string());
	QCOMPARE(community_ref_from_text("http://openstreetmap.org/relation/7?x=1"), std::string("osm:relation/7"));
	QCOMPARE(community_ref_from_text("node/12abc"), std::string());
	QCOMPARE(community_ref_from_text("node/"), std::string());
	QCOMPARE(community_ref_from_text("osm:foo"), std::string());
	QCOMPARE(community_ref_from_text("top-secret:"), std::string());
	QCOMPARE(community_ref_from_text("top secret:site/3"), std::string());
	QCOMPARE(community_ref_from_text("top-secret:" + std::string(100000, '1')), std::string());
	// Long pastes are read in a loop, so no length of them can overflow the stack.
	QCOMPARE(community_ref_from_text(std::string(1000000, '1')), std::string());
	QCOMPARE(community_ref_from_text("osm:node/" + std::string(1000000, '1')), std::string());
	QCOMPARE(community_ref_from_text("https://www.openstreetmap.org/node/1/" + std::string(1000000, 'x')), std::string("osm:node/1"));

	QCOMPARE(community_ref_osm_url("osm:node/12"), std::string("https://www.openstreetmap.org/node/12"));
	QCOMPARE(community_ref_osm_url("top-secret:site/3"), std::string());
	QCOMPARE(community_ref_osm_url("osm:Node/12"), std::string());
	QCOMPARE(community_ref_osm_url("osm:node/12/x"), std::string());
	QCOMPARE(community_ref_osm_url("osm:node/012"), std::string());
	QCOMPARE(community_ref_osm_url("osm:node/" + std::string(100000, '1')), std::string());
}

// A dive log with one site linked to OpenStreetMap, and one dive there.
static const char linkedLog[] =
	"<divelog program='subsurface' version='3'>\n"
	"<divesites>\n"
	"<site uuid='4a5b6c7d' name='Gordons Bay' gps='-33.915000 151.262000' ref='osm:node/3338691785'>\n"
	"</site>\n"
	"</divesites>\n"
	"<dives>\n"
	"<dive number='1' divesiteid='4a5b6c7d' date='2024-03-09' time='10:00:00' duration='45:00 min'>\n"
	"<divecomputer model='Test'>\n"
	"<depth max='12.5 m' mean='8.0 m' />\n"
	"</divecomputer>\n"
	"</dive>\n"
	"</dives>\n"
	"</divelog>\n";

// The link survives saving and loading, as XML and in git; two sites that
// differ only in their link aren't the same site; a merge keeps one link.
void TestCommunitySites::testKeepsTheLinkInTheLog()
{
	QTemporaryDir dir;
	QVERIFY(dir.isValid());
	std::string xml = dir.filePath("linked.ssrf").toStdString();
	{
		QFile file(QString::fromStdString(xml));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write(linkedLog);
	}
	clear_dive_file_data();
	QCOMPARE(parse_file(xml.c_str(), &divelog), 0);
	QCOMPARE(divelog.sites.size(), (size_t)1);
	QCOMPARE(divelog.sites[0]->ref, std::string("osm:node/3338691785"));
	QCOMPARE(divelog.sites.get_all_by_ref("osm:node/3338691785"), std::vector<dive_site *>{ divelog.sites[0].get() });
	QVERIFY(divelog.sites.get_all_by_ref("").empty());

	std::string resaved = dir.filePath("resaved.ssrf").toStdString();
	QCOMPARE(save_dives(resaved.c_str()), 0);
	clear_dive_file_data();
	QCOMPARE(parse_file(resaved.c_str(), &divelog), 0);
	QCOMPARE(divelog.sites[0]->ref, std::string("osm:node/3338691785"));

	std::string repo = dir.filePath("repo").toStdString();
	git_repository *gitRepo = nullptr;
	QCOMPARE(git_repository_init(&gitRepo, repo.c_str(), false), 0);
	git_repository_free(gitRepo);
	// A local repository with no remote to sync with.
	git_local_only = true;
	QCOMPARE(save_dives((repo + "[test]").c_str()), 0);
	clear_dive_file_data();
	QCOMPARE(parse_file((repo + "[test]").c_str(), &divelog), 0);
	git_local_only = false;
	QCOMPARE(divelog.sites.size(), (size_t)1);
	QCOMPARE(divelog.sites[0]->ref, std::string("osm:node/3338691785"));

	dive_site twin(divelog.sites[0]->name, divelog.sites[0]->location);
	twin.ref = divelog.sites[0]->ref;
	QCOMPARE(divelog.sites.get_same(twin), divelog.sites[0].get());
	twin.ref = "osm:node/1";
	QVERIFY(divelog.sites.get_same(twin) == nullptr);
	// A copy saved before the site was linked is still the same site.
	twin.ref.clear();
	QCOMPARE(divelog.sites.get_same(twin), divelog.sites[0].get());

	dive_site a("Gordons Bay"), b("Gordons Bay"), c("Gordons Bay");
	b.ref = "osm:node/1";
	c.ref = "osm:node/2";
	a.merge(b);
	QCOMPARE(a.ref, std::string("osm:node/1"));
	a.merge(c);
	QCOMPARE(a.ref, std::string("osm:node/1"));
	dive_site onlyLinked;
	onlyLinked.ref = "osm:node/3";
	QVERIFY(!onlyLinked.is_empty());
	clear_dive_file_data();
}

// What OSM-divespot is offered about a site: its name, position, deepest
// dive in metres and last dive date, and nothing the site doesn't have.
void TestCommunitySites::testOffersOnlyWhatTheSiteHas()
{
	QTemporaryDir dir;
	std::string xml = dir.filePath("linked.ssrf").toStdString();
	{
		QFile file(QString::fromStdString(xml));
		QVERIFY(file.open(QIODevice::WriteOnly));
		file.write(linkedLog);
	}
	clear_dive_file_data();
	QCOMPARE(parse_file(xml.c_str(), &divelog), 0);
	std::vector<CommunitySiteModel::DivespotField> fields = CommunitySiteModel::divespotFields(*divelog.sites[0]);
	QStringList pairs;
	for (const CommunitySiteModel::DivespotField &field: fields)
		pairs << field.key + "=" + field.value;
	QCOMPARE(pairs.join("&"), QString("name=Gordons Bay&lat=-33.915000&lon=151.262000&maxdepth=12.5&date=2024-03-09"));

	QUrl link = CommunitySiteModel::divespotLink(fields);
	QCOMPARE(link.toString(QUrl::RemoveQuery), CommunitySiteModel::divespotAddress());
	QCOMPARE(QUrlQuery(link).queryItemValue("name", QUrl::FullyDecoded), QString("Gordons Bay"));

	dive_site empty;
	QVERIFY(CommunitySiteModel::divespotFields(empty).empty());
	QCOMPARE(CommunitySiteModel::divespotLink({}).toString(), CommunitySiteModel::divespotAddress());
	// Any name arrives as it was written, even one that looks encoded.
	QUrl odd = CommunitySiteModel::divespotLink({ { "name", "A%20B & C=D+E" } });
	QCOMPARE(QUrlQuery(odd).queryItemValue("name", QUrl::FullyDecoded), QString("A%20B & C=D+E"));
	clear_dive_file_data();
}

// Where dots would overlap, a dive site is shown rather than its way in or the
// things to see on it, even if they come first in the file.
void TestCommunitySites::testAttractionsNeverHideSites()
{
	CommunitySiteModel model;
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"features\":["
		"{\"id\":\"node/1\",\"geometry\":{\"coordinates\":[151.2,-33.8]},\"properties\":{\"tags\":{\"ref\":\"1\",\"scuba_diving:divespot\":\"attraction\"}}},"
		"{\"id\":\"node/2\",\"geometry\":{\"coordinates\":[151.2,-33.8]},\"properties\":{\"tags\":{\"name\":\"The ramp\",\"scuba_diving:divespot\":\"entry\"}}},"
		"{\"id\":\"node/3\",\"geometry\":{\"coordinates\":[151.2,-33.8]},\"properties\":{\"tags\":{\"name\":\"The site\",\"scuba_diving:divespot\":\"yes\"}}}"
		"]}"));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleKind).toInt(), (int)CommunitySiteModel::KindAttraction);
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleKind).toInt(), (int)CommunitySiteModel::KindEntryPoint);
	QCOMPARE(role(model, 2, CommunitySiteModel::RoleKind).toInt(), (int)CommunitySiteModel::KindSite);
	// The map's QML compares with these numbers.
	QCOMPARE((int)CommunitySiteModel::KindEntryPoint, 1);
	QCOMPARE((int)CommunitySiteModel::KindAttraction, 2);
	model.setView(QGeoCoordinate(-33.0, 150.5), QGeoCoordinate(-34.5, 152.0), 800, 600);
	QCOMPARE(model.rowCount(), 1);
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleName).toString(), QString("The site"));

	// Without the site, the way in is next.
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"features\":["
		"{\"id\":\"node/1\",\"geometry\":{\"coordinates\":[151.2,-33.8]},\"properties\":{\"tags\":{\"ref\":\"1\",\"scuba_diving:divespot\":\"attraction\"}}},"
		"{\"id\":\"node/2\",\"geometry\":{\"coordinates\":[151.2,-33.8]},\"properties\":{\"tags\":{\"name\":\"The ramp\",\"scuba_diving:divespot\":\"entry\"}}}"
		"]}"));
	QCOMPARE(model.rowCount(), 1);
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleName).toString(), QString("The ramp"));
}

// A hint's name goes to OpenStreetMap with its link, so it is only ever a name
// the file gives, not one made up from other tags. It has no description.
void TestCommunitySites::testHintsAreNotGivenNames()
{
	CommunitySiteSource todo { "To map", "https://example.com/x.git", "todo", "todo.geojson", "#e8710a", true, true };
	CommunitySiteModel model;
	QVERIFY(model.loadFromJson("{\"type\":\"FeatureCollection\",\"features\":[{\"id\":\"a\",\"geometry\":{\"coordinates\":[1,1]},"
		"\"properties\":{\"tags\":{\"scuba_diving:divespot\":\"attraction\",\"ref\":\"25\",\"description\":\"Numbered drum\"}}}]}", todo));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleHint).toBool(), true);
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleName).toString(), QString());
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleDescription).toString(), QString());
	QVERIFY(!role(model, 0, CommunitySiteModel::RoleUrl).toString().contains("name="));
}

// A place's description is given, but not twice if it is called by it.
void TestCommunitySites::testDescribesInMappersWords()
{
	CommunitySiteModel model;
	QVERIFY(model.loadFromJson(
		"{\"type\":\"FeatureCollection\",\"features\":["
		"{\"id\":\"node/1\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"name\":\"Nettlebed Cave\",\"description\":\"Must be CDAA certified\",\"scuba_diving:divespot\":\"entry\"}}},"
		"{\"id\":\"node/2\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"description\":\"Steps by the wall\",\"scuba_diving:divespot\":\"entry\"}}},"
		"{\"id\":\"node/3\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"ref\":\"25\",\"description\":\"Numbered drum\",\"scuba_diving:divespot\":\"attraction\"}}},"
		"{\"id\":\"node/4\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"name\":\"Shiprock\"}}}"
		"]}"));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleDescription).toString(), QString("Must be CDAA certified"));
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleTitle).toString(), QString("Entry point without a name"));
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleDescription).toString(), QString("Steps by the wall"));
	QCOMPARE(role(model, 2, CommunitySiteModel::RoleTitle).toString(), QString("Numbered drum (25)"));
	QCOMPARE(role(model, 2, CommunitySiteModel::RoleDescription).toString(), QString());
	QCOMPARE(role(model, 3, CommunitySiteModel::RoleDescription).toString(), QString());

	// A long one is cut, and an emoji across the cut goes whole. One too
	// long to be a name is still given in full below it.
	const QString emoji = QString::fromUtf8("\xF0\x9F\x90\x99"); // an octopus
	const QString longText = QString(298, 'a') + emoji + QString(50, 'b');
	QVERIFY(model.loadFromJson(QString("{\"type\":\"FeatureCollection\",\"features\":["
		"{\"id\":\"node/1\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"name\":\"A\",\"description\":\"%1\"}}},"
		"{\"id\":\"node/2\",\"geometry\":{\"coordinates\":[1,1]},\"properties\":{\"tags\":{\"description\":\"%2\",\"scuba_diving:divespot\":\"attraction\"}}}"
		"]}").arg(longText, QString(280, 'c')).toUtf8()));
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleDescription).toString(), QString(298, 'a') + QString::fromUtf8("…"));
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleName).toString().size(), 200);
	QCOMPARE(role(model, 1, CommunitySiteModel::RoleDescription).toString(), QString(280, 'c'));
}

// The map gets only the sites in its view, and only one per few pixels.
void TestCommunitySites::testShowsOnlyWhatIsInView()
{
	CommunitySiteModel model;
	QVERIFY(model.loadFromJson(twoSites));
	QCOMPARE(model.rowCount(), 2); // no view yet: everything

	// Sydney: only the Duckenfield.
	model.setView(QGeoCoordinate(-33.5, 151.0), QGeoCoordinate(-34.0, 151.6), 800, 600);
	QCOMPARE(model.rowCount(), 1);
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleName).toString(), QString("SS Duckenfield"));
	QVERIFY(model.find("osm:node/429831145")); // still found by its link
	QVERIFY(model.find("osm:way/1531265022")); // even out of view

	// The whole world, and a view across the date line with neither.
	model.setView(QGeoCoordinate(80, -180), QGeoCoordinate(-80, 180), 800, 600);
	QCOMPARE(model.rowCount(), 2);
	model.setView(QGeoCoordinate(10, 170), QGeoCoordinate(-10, -170), 800, 600);
	QCOMPARE(model.rowCount(), 0);
	// Across the date line, from the other side.
	model.setView(QGeoCoordinate(-30, 140), QGeoCoordinate(-40, -170), 800, 600);
	QCOMPARE(model.rowCount(), 1);

	// Two sites a few metres apart: zoomed out, one dot; zoomed in, both.
	CommunitySiteSource sites { "Sites", "https://example.com/x.git", "main", "sites.geojson", "#1769aa", false, true };
	QByteArray close =
		"{\"type\":\"FeatureCollection\",\"source\":\"x\",\"features\":["
		"{\"id\":\"a\",\"geometry\":{\"coordinates\":[151.30000,-33.80000]},\"properties\":{\"name\":\"A\"}},"
		"{\"id\":\"b\",\"geometry\":{\"coordinates\":[151.30005,-33.80005]},\"properties\":{\"name\":\"B\"}}]}";
	model.setView(QGeoCoordinate(-33.0, 150.5), QGeoCoordinate(-34.5, 152.0), 800, 600);
	QVERIFY(model.loadFromJson(close, sites));
	QCOMPARE(model.rowCount(), 1);
	QCOMPARE(role(model, 0, CommunitySiteModel::RoleName).toString(), QString("A"));
	model.setView(QGeoCoordinate(-33.7999, 151.2999), QGeoCoordinate(-33.8001, 151.3001), 800, 600);
	QCOMPARE(model.rowCount(), 2);
}

// AI-generated (Claude)
// A linked site is offered the community site's name and position only where
// they differ; once it has taken them, there is nothing left to offer.
void TestCommunitySites::testComparesALinkedSite()
{
	CommunitySiteModel model;
	QVERIFY(model.loadFromJson(twoSites));
	const CommunitySiteModel::Site *site = model.find("osm:node/429831145");
	QVERIFY(site);

	dive_site ds;
	ds.name = "Duckenfield";
	ds.location = create_location(-33.718, 151.324);
	CommunitySiteModel::Difference diff = CommunitySiteModel::difference(ds, *site);
	QVERIFY(diff.name);
	QVERIFY(diff.position);
	QVERIFY(diff.any());
	QCOMPARE(diff.location, create_location(-33.718088, 151.324035));
	QVERIFY(diff.metres > 5 && diff.metres < 15); // about 10 m

	// After copying both, they match.
	ds.name = "SS Duckenfield";
	ds.location = diff.location;
	QVERIFY(!CommunitySiteModel::difference(ds, *site).any());

	// A site without a position is offered one, with no distance.
	dive_site nowhere;
	nowhere.name = "SS Duckenfield";
	diff = CommunitySiteModel::difference(nowhere, *site);
	QVERIFY(!diff.name);
	QVERIFY(diff.position);
	QCOMPARE(diff.metres, 0u);
}

QTEST_GUILESS_MAIN(TestCommunitySites)

// SPDX-License-Identifier: GPL-2.0
#include "testgitstorage.h"
#include "git2.h"

#include "core/device.h"
#include "core/dive.h"
#include "core/divelist.h"
#include "core/divelog.h"
#include "core/divesite.h"
#include "core/errorhelper.h"
#include "core/file.h"
#include "core/subsurface-string.h"
#include "core/format.h"
#include "core/qthelper.h"
#include "core/subsurfacestartup.h"
#include "core/git-access.h"
#include "core/pref.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QNetworkProxy>
#include <QProcess>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTextStream>
#include <QTextCodec>
#include <QTemporaryDir>

// make sure that the git daemon doesn't outlive the test if it crashes
#if defined(Q_OS_LINUX) && QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <signal.h>
#include <sys/prctl.h>
#endif

// failure injection for testGitStorageCacheInitFailure() needs the glibc dynamic linker, and libgit2 as
// a shared library (CMake defines SUBSURFACE_TEST_LIBGIT2_STATIC if it is linked statically)
#if defined(__linux__) && defined(__GLIBC__) && !defined(SUBSURFACE_TEST_LIBGIT2_STATIC)
#include <dlfcn.h>
#include <string.h>
#if __GLIBC_PREREQ(2, 34)
#define CAN_INJECT_GIT_FAILURES
#endif
#endif

Q_DECLARE_METATYPE(std::string);

// AI-generated (Claude)
//
// This test needs neither the Subsurface cloud, nor the internet, nor the user's real
// data. Everything it touches lives in one temporary directory, which becomes the
// current directory (the relative paths of the local repositories and of the reference
// files below are therefore relative to it) and also provides HOME and the XDG
// directories, so that the cloud cache normally kept in ~/.subsurface/cloudstorage and
// any settings end up there too.
//
// The "cloud" slots run against a bare repository that is served by "git daemon" on
// the loopback interface, with a free port picked for every run. Unlike a file:// URL,
// which Subsurface treats as a plain local repository, a git:// URL goes through the
// same clone, sync, offline and merge code that the cloud storage uses. This needs the
// git executable with its daemon; if that is missing the whole test is skipped with a
// message. A fixture that does not start properly fails the test.
//
// The slots are meant to run in the order in which they are declared: the cloud slots
// build on the repository and on the files that the previous ones left behind.

static std::string gitUrl;
static std::string cloudTestRepo;
static std::string localCacheDir;
static std::string localCacheRepo;
static const std::string testBranch = "testbranch";

static QTemporaryDir *runDir;
static QProcess *gitDaemon;
static QString originalCwd;
// The location of the test data can be relative to the directory that the test was started in,
// which is left in initTestCase(): resolve it before that, and use it for all of the files.
static std::string testDataDir;

// AI-generated (Claude)
static std::string testDataFile(const char *name)
{
	return testDataDir + "/dives/" + name;
}

static void moveDir(const std::string &oldName, const std::string &newName)
{
	QDir oldDir(oldName.c_str());
	QDir newDir(newName.c_str());
	QCOMPARE(newDir.removeRecursively(), true);
	QCOMPARE(oldDir.rename(oldName.c_str(), newName.c_str()), true);
}

// AI-generated (Claude)
// Find the git executable, and make sure that it comes with its daemon.
static QString findGitWithDaemon()
{
	QString git = QStandardPaths::findExecutable("git");
	if (git.isEmpty())
		return QString();
	QProcess process;
	process.start(git, { "--exec-path" });
	if (!process.waitForFinished(10000) || process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
		return QString();
	QString execPath = QString::fromLocal8Bit(process.readAllStandardOutput()).trimmed();
	if (!QFileInfo::exists(execPath + "/git-daemon") && !QFileInfo::exists(execPath + "/git-daemon.exe"))
		return QString();
	return git;
}

// AI-generated (Claude)
static void stopGitDaemon()
{
	if (!gitDaemon)
		return;
	if (gitDaemon->state() != QProcess::NotRunning) {
		gitDaemon->terminate();
		if (!gitDaemon->waitForFinished(5000)) {
			gitDaemon->kill();
			gitDaemon->waitForFinished(5000);
		}
	}
	delete gitDaemon;
	gitDaemon = nullptr;
}

// AI-generated (Claude)
// Serve the repositories below basePath with "git daemon" on a free loopback port. Picking
// the port and starting the daemon is not atomic, so a daemon that can't bind its port is
// retried with a new one. Returns an empty string on success, otherwise a description of
// what went wrong. If the loopback interface can't be used at all, "noloopback" is returned.
static QString startGitDaemon(const QString &git, const QString &basePath, const QString &logFile, int &port)
{
	QString problem;
	for (int attempt = 0; attempt < 5; attempt++) {
		{
			QTcpServer probe;
			if (!probe.listen(QHostAddress::LocalHost, 0))
				return "noloopback";
			port = probe.serverPort();
		}
		gitDaemon = new QProcess;
		gitDaemon->setStandardOutputFile(QProcess::nullDevice());
		gitDaemon->setStandardErrorFile(logFile);
#if defined(Q_OS_LINUX) && QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
		gitDaemon->setChildProcessModifier([] { prctl(PR_SET_PDEATHSIG, SIGTERM); });
#endif
		gitDaemon->start(git, { "daemon", "--reuseaddr", "--export-all", "--enable=receive-pack",
					"--base-path=" + basePath, "--listen=127.0.0.1",
					"--port=" + QString::number(port), basePath });
		if (!gitDaemon->waitForStarted(10000)) {
			problem = "git daemon did not start: " + gitDaemon->errorString();
			stopGitDaemon();
			continue;
		}
		// wait until the daemon accepts connections, and make sure that it is our daemon
		// that does, and not another process that grabbed the port in the meantime
		QElapsedTimer timer;
		timer.start();
		bool listening = false;
		while (!listening && timer.elapsed() < 10000 && gitDaemon->state() == QProcess::Running) {
			QTcpSocket socket;
			socket.connectToHost(QHostAddress::LocalHost, port);
			listening = socket.waitForConnected(250);
			// this also notices that the daemon has exited, which QProcess only does while waiting
			if (!listening && gitDaemon->waitForFinished(50))
				break;
		}
		if (listening && !gitDaemon->waitForFinished(100))
			return QString();
		problem = QString("git daemon did not listen on port %1").arg(port);
		stopGitDaemon();
	}
	return problem;
}

// AI-generated (Claude)
static git_save_kind classifyGitSave(const std::string &filename)
{
	git_info info;
	if (!is_git_repository(filename.c_str(), &info))
		return git_save_kind::error;
	return classify_git_save(&info);
}

// Create an "other" branch with the same commits as "main", and an "empty"
// branch whose single commit has an empty tree, for use in classify_git_save
// tests.
static void createTestBranches(git_repository *repo)
{
	git_reference *mainRef = nullptr;
	git_commit *mainCommit = nullptr;
	git_reference *otherRef = nullptr;
	QCOMPARE(git_branch_lookup(&mainRef, repo, "main", GIT_BRANCH_LOCAL), 0);
	QCOMPARE(git_reference_peel(reinterpret_cast<git_object **>(&mainCommit), mainRef, GIT_OBJ_COMMIT), 0);
	QCOMPARE(git_branch_create(&otherRef, repo, "other", mainCommit, 0), 0);
	git_reference_free(otherRef);
	git_commit_free(mainCommit);
	git_reference_free(mainRef);

	git_treebuilder *builder = nullptr;
	git_oid treeId;
	git_tree *tree = nullptr;
	git_signature *signature = nullptr;
	git_oid commitId;
	QCOMPARE(git_treebuilder_new(&builder, repo, nullptr), 0);
	QCOMPARE(git_treebuilder_write(&treeId, builder), 0);
	QCOMPARE(git_tree_lookup(&tree, repo, &treeId), 0);
	QCOMPARE(git_signature_now(&signature, "Subsurface test", "test@example.com"), 0);
	QCOMPARE(git_commit_create_v(&commitId, repo, "refs/heads/empty", signature, signature, nullptr,
				     "empty tree", tree, 0), 0);
	git_signature_free(signature);
	git_tree_free(tree);
	git_treebuilder_free(builder);
}

// Advance the local branch tip by one commit using the same tree as its parent.
// Returns the new commit id as hex string.
static std::string appendLocalCommit(git_repository *repo)
{
	git_reference *head = nullptr;
	git_commit *parent = nullptr;
	git_tree *tree = nullptr;
	git_signature *sig = nullptr;
	git_oid commitId;
	std::string result;
	if (!git_branch_lookup(&head, repo, "main", GIT_BRANCH_LOCAL) &&
	    !git_reference_peel(reinterpret_cast<git_object **>(&parent), head, GIT_OBJ_COMMIT) &&
	    !git_commit_tree(&tree, parent) &&
	    !git_signature_now(&sig, "Subsurface test", "test@example.com") &&
	    !git_commit_create_v(&commitId, repo, "refs/heads/main", sig, sig, nullptr,
	                         "advance tip", tree, 1, parent)) {
		char id[GIT_OID_HEXSZ + 1];
		git_oid_tostr(id, sizeof(id), &commitId);
		result = id;
	}
	git_signature_free(sig);
	git_tree_free(tree);
	git_commit_free(parent);
	git_reference_free(head);
	return result;
}

// AI-generated (Claude)
void TestGitStorage::initTestCase()
{
	// Set UTF8 text codec as in real applications
	QTextCodec::setCodecForLocale(QTextCodec::codecForMib(106));

	// only the default preferences are used: neither the user's settings nor any proxy
	// information are read, since nothing in here talks to the internet
	prefs = default_prefs;
	QCoreApplication::setOrganizationName("Subsurface");
	QCoreApplication::setOrganizationDomain("subsurface.hohndel.org");
	QCoreApplication::setApplicationName("Subsurface");

	// the git daemon is needed for the fixture; check this first, as a missing tool is a skip
	QString git = findGitWithDaemon();
	if (git.isEmpty())
		QSKIP("the git executable with its daemon was not found, can't create the remote repository fixture");

	// isolate the test from the real data of the user. This has to happen before anything
	// asks for the Subsurface data directory, as that is determined once and cached.
	runDir = new QTemporaryDir;
	QVERIFY(runDir->isValid());
	QString root = QDir(runDir->path()).canonicalPath();
	QString home = root + "/home";
	QString work = root + "/work";
	QString remote = root + "/remote";
	QVERIFY(QDir().mkpath(home));
	QVERIFY(QDir().mkpath(work));
	QVERIFY(QDir().mkpath(remote));
	qputenv("HOME", home.toLocal8Bit());
	qputenv("XDG_CONFIG_HOME", (home + "/.config").toLocal8Bit());
	qputenv("XDG_DATA_HOME", (home + "/.local/share").toLocal8Bit());
	qputenv("XDG_CACHE_HOME", (home + "/.cache").toLocal8Bit());
	if (!QString::fromStdString(system_default_directory()).startsWith(home))
		QSKIP("the data directory of Subsurface can't be redirected on this platform, not touching the real one");
	originalCwd = QDir::currentPath();
	testDataDir = QDir(originalCwd).absoluteFilePath(SUBSURFACE_TEST_DATA).toStdString();
	QVERIFY(QDir::setCurrent(work));

	// initialize libgit2 only now, so that it doesn't pick up the user's git configuration
	git_libgit2_init();

	// the remote: an empty bare repository, served by git daemon on the loopback interface.
	// Its HEAD points at the branch of the tests, and not at the default branch, which
	// would never exist: libgit2 1.5 (Debian bookworm) can't clone a branch from a remote
	// whose HEAD doesn't exist, and fails without an error message.
	git_repository *bare = nullptr;
	std::string remoteHead = "refs/heads/" + testBranch;
	git_repository_init_options bareOptions = GIT_REPOSITORY_INIT_OPTIONS_INIT;
	bareOptions.flags = GIT_REPOSITORY_INIT_BARE | GIT_REPOSITORY_INIT_MKPATH;
	bareOptions.initial_head = remoteHead.c_str();
	QVERIFY(git_repository_init_ext(&bare, qPrintable(remote + "/repo.git"), &bareOptions) == 0);
	git_repository_free(bare);
	int port = 0;
	QString problem = startGitDaemon(git, remote, root + "/git-daemon.log", port);
	if (problem == "noloopback")
		QSKIP("can't listen on the loopback interface, can't create the remote repository fixture");
	QVERIFY2(problem.isEmpty(), qPrintable(problem));

	gitUrl = format_string_std("git://127.0.0.1:%d/repo.git", port);
	cloudTestRepo = gitUrl + "[" + testBranch + ']';
	localCacheDir = get_local_dir(gitUrl, testBranch);
	localCacheRepo = localCacheDir + "[" + testBranch + "]";
	QVERIFY(QString::fromStdString(localCacheDir).startsWith(home));
	report_info("repo used: %s", cloudTestRepo.c_str());
	report_info("local cache: %s", localCacheRepo.c_str());

	// we will keep switching between online and offline mode below; let's always start online
	git_local_only = false;

	// the reference the cloud slots compare their results to, in case they run on their own
	QCOMPARE(parse_file(testDataFile("SampleDivesV2.ssrf").c_str(), &divelog), 0);
	QCOMPARE(save_dives("./SampleDivesV3.ssrf"), 0);
	clear_dive_file_data();

	// this creates the branch on the remote, as the remote repository is empty
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
}

// AI-generated (Claude)
void TestGitStorage::cleanupTestCase()
{
	stopGitDaemon();
	clear_dive_file_data();
	// leave the temporary directory, so that it can be removed
	if (!originalCwd.isEmpty())
		QVERIFY(QDir::setCurrent(originalCwd));
	if (runDir) {
		QVERIFY(runDir->remove());
		delete runDir;
		runDir = nullptr;
	}
}

void TestGitStorage::cleanup()
{
	clear_dive_file_data();
}

void TestGitStorage::testGitStorageLocal_data()
{
	// Test different paths we may encounter (since storage depends on user name)
	// as well as with and without "file://" URL prefix.
	using namespace std::string_literals; // For std::string literals: "some string"s.
	QTest::addColumn<std::string>("testDirName");
	QTest::addColumn<std::string>("prefixRead");
	QTest::addColumn<std::string>("prefixWrite");
	QTest::newRow("ASCII path") << "./gittest"s << ""s << ""s;
	QTest::newRow("Non ASCII path") << "./gittest_éèêôàüäößíñóúäåöø"s << ""s << ""s;
	QTest::newRow("ASCII path with file:// prefix on read") << "./gittest2"s << "file://"s << ""s;
	QTest::newRow("Non ASCII path with file:// prefix on read") << "./gittest2_éèêôàüäößíñóúäåöø"s << ""s << "file://"s;
	QTest::newRow("ASCII path with file:// prefix on write") << "./gittest3"s << "file://"s << ""s;
	QTest::newRow("Non ASCII path with file:// prefix on write") << "./gittest3_éèêôàüäößíñóúäåöø"s << ""s << "file://"s;
}

void TestGitStorage::testGitStorageLocal()
{
	// test writing and reading back from local git storage
	git_repository *repo;
	QCOMPARE(parse_file(testDataFile("SampleDivesV2.ssrf").c_str(), &divelog), 0);
	QFETCH(std::string, testDirName);
	QFETCH(std::string, prefixRead);
	QFETCH(std::string, prefixWrite);
	QDir testDir(testDirName.c_str());
	QCOMPARE(testDir.removeRecursively(), true);
	QCOMPARE(QDir().mkdir(testDirName.c_str()), true);
	std::string repoNameRead = prefixRead + testDirName;
	std::string repoNameWrite = prefixWrite + testDirName;
	QCOMPARE(git_repository_init(&repo, testDirName.c_str(), false), 0);
	QCOMPARE(save_dives((repoNameWrite + "[test]").c_str()), 0);
	QCOMPARE(save_dives("./SampleDivesV3.ssrf"), 0);
	clear_dive_file_data();
	QCOMPARE(parse_file((repoNameRead + "[test]").c_str(), &divelog), 0);
	QCOMPARE(save_dives("./SampleDivesV3viagit.ssrf"), 0);
	QFile org("./SampleDivesV3.ssrf");
	QVERIFY(org.open(QFile::ReadOnly));
	QFile out("./SampleDivesV3viagit.ssrf");
	QVERIFY(out.open(QFile::ReadOnly));
	QTextStream orgS(&org);
	QTextStream outS(&out);
	QString readin = orgS.readAll();
	QString written = outS.readAll();
	QCOMPARE(readin, written);
}

// AI-generated (Claude)
void TestGitStorage::testGitSaveClassify()
{
	QTemporaryDir destinationDir;
	QTemporaryDir sourceDir;
	QVERIFY(destinationDir.isValid());
	QVERIFY(sourceDir.isValid());
	std::string destination = destinationDir.path().toStdString();
	std::string source = sourceDir.path().toStdString();
	std::string mainTarget = destination + "[main]";
	std::string otherTarget = destination + "[other]";
	std::string newTarget = destination + "[new]";
	std::string emptyTarget = destination + "[empty]";
	std::string sourceTarget = source + "[source]";
	std::string xmlCopy = destinationDir.filePath("loaded.ssrf").toStdString();

	// Set up destination repo: save dives to main, create other (same tip) and empty branches.
	git_repository *repo = nullptr;
	QCOMPARE(git_repository_init(&repo, destination.c_str(), false), 0);
	QCOMPARE(parse_file(testDataFile("SampleDivesV2.ssrf").c_str(), &divelog), 0);
	QCOMPARE(save_dives(mainTarget.c_str()), 0);
	createTestBranches(repo);

	// Case: same-source save - loaded commit is the tip of main.
	clear_dive_file_data();
	QCOMPARE(parse_file(mainTarget.c_str(), &divelog), 0);
	QVERIFY(!loaded_git_commit.empty());
	std::string loadedCommit = loaded_git_commit;
	QVERIFY(classifyGitSave(mainTarget) == git_save_kind::normal);

	// Case: loaded commit is the tip of "other" (same commit as main tip) -> normal.
	// (The loaded commit equals the branch tip.)
	QVERIFY(classifyGitSave(otherTarget) == git_save_kind::normal);

	// Case: new branch (absent) -> normal.
	QVERIFY(classifyGitSave(newTarget) == git_save_kind::normal);

	// Case: empty branch -> normal.
	QVERIFY(classifyGitSave(emptyTarget) == git_save_kind::normal);

	// Saving to XML does not touch loaded_git_commit.
	QCOMPARE(save_dives(xmlCopy.c_str()), 0);
	QCOMPARE(loaded_git_commit, loadedCommit);
	QVERIFY(classifyGitSave(mainTarget) == git_save_kind::normal);

	// Case: loaded commit is an ancestor of the advanced tip -> normal.
	// Advance the main branch tip one commit beyond what we loaded.
	std::string advancedTip = appendLocalCommit(repo);
	QVERIFY(!advancedTip.empty());
	QCOMPARE(loaded_git_commit, loadedCommit); // still the old commit
	QVERIFY(classifyGitSave(mainTarget) == git_save_kind::normal);

	git_repository_free(repo);

	// Case: unrelated log (loaded from XML, no git commit) vs populated branch -> replacement.
	clear_dive_file_data();
	QVERIFY(loaded_git_commit.empty());
	QCOMPARE(parse_file(xmlCopy.c_str(), &divelog), 0);
	QVERIFY(loaded_git_commit.empty());
	QVERIFY(classifyGitSave(mainTarget) == git_save_kind::replacement);

	// git_save_dives must also refuse the unrelated save.
	std::string oldHead;
	{
		git_info info;
		QVERIFY(is_git_repository(mainTarget.c_str(), &info));
		QVERIFY(open_git_repository(&info));
		oldHead = get_sha(info.repo, info.branch);
	}
	QVERIFY(save_dives(mainTarget.c_str()) != 0);
	{
		git_info info;
		QVERIFY(is_git_repository(mainTarget.c_str(), &info));
		QVERIFY(open_git_repository(&info));
		QCOMPARE(get_sha(info.repo, info.branch), oldHead); // branch unchanged
	}

	// Case: loaded from a different local repo (different data) -> replacement.
	clear_dive_file_data();
	QCOMPARE(parse_file(testDataFile("test10.xml").c_str(), &divelog), 0);
	QCOMPARE(git_repository_init(&repo, source.c_str(), false), 0);
	git_repository_free(repo);
	QCOMPARE(save_dives(sourceTarget.c_str()), 0);
	clear_dive_file_data();
	QCOMPARE(parse_file(sourceTarget.c_str(), &divelog), 0);
	QVERIFY(classifyGitSave(mainTarget) == git_save_kind::replacement);
	// An explicit replacement confirmation must reach the git save path, which
	// otherwise rejects the unrelated source commit as a parent mismatch.
	{
		git_info info;
		QVERIFY(is_git_repository(mainTarget.c_str(), &info));
		QVERIFY(open_git_repository(&info));
		oldHead = get_sha(info.repo, info.branch);
	}
	QCOMPARE(save_dives(mainTarget.c_str(), true), 0);
	{
		git_info info;
		QVERIFY(is_git_repository(mainTarget.c_str(), &info));
		QVERIFY(open_git_repository(&info));
		QVERIFY(get_sha(info.repo, info.branch) != oldHead);
	}
	QVERIFY(classifyGitSave(mainTarget) == git_save_kind::normal);

	// Case: absent local repo -> normal (first save).
	std::string invalidTarget = destinationDir.filePath("missing").toStdString() + "[main]";
	QVERIFY(classifyGitSave(invalidTarget) == git_save_kind::normal);

	// Case: branch name that git rejects as invalid (GIT_EINVALIDSPEC) -> error.
	QVERIFY(classifyGitSave(destination + "[invalid branch name]") == git_save_kind::error);

	// Case: absent local repo but with info->repo already open -> normal path via open.
	// (Covered by the invalidTarget case above which triggers git_repository_open failure
	// returning GIT_ENOTFOUND -> normal. No need to duplicate.)

	// Case: local repo deleted after load -> normal (repo can't be opened, treated as first save).
	QTemporaryDir deletedCacheDir;
	QVERIFY(deletedCacheDir.isValid());
	std::string deletedCache = deletedCacheDir.path().toStdString();
	std::string deletedCacheTarget = deletedCache + "[main]";
	QCOMPARE(git_repository_init(&repo, deletedCache.c_str(), false), 0);
	git_repository_free(repo);
	QCOMPARE(save_dives(deletedCacheTarget.c_str()), 0);
	clear_dive_file_data();
	QCOMPARE(parse_file(deletedCacheTarget.c_str(), &divelog), 0);
	QVERIFY(QDir(QString::fromStdString(deletedCache)).removeRecursively());
	QVERIFY(classifyGitSave(deletedCacheTarget) == git_save_kind::normal);
}

// AI-generated (Claude): Empty sites referenced by dives must survive git
// serialization, while genuinely unused empty sites remain omitted.
void TestGitStorage::testGitStorageReferencedEmptyDiveSite()
{
	QTemporaryDir destinationDir;
	QVERIFY(destinationDir.isValid());
	std::string destination = destinationDir.path().toStdString();
	std::string target = destination + "[main]";
	git_repository *repo = nullptr;
	QCOMPARE(git_repository_init(&repo, destination.c_str(), false), 0);
	git_repository_free(repo);
	QCOMPARE(parse_file(testDataFile("test10.xml").c_str(), &divelog), 0);
	QVERIFY(!divelog.dives.empty());

	dive_site *referenced = divelog.dives.front()->dive_site;
	QVERIFY(referenced);
	referenced->name.clear();
	referenced->description.clear();
	referenced->notes.clear();
	referenced->location = {};
	referenced->taxonomy.clear();
	uint32_t referencedUuid = referenced->uuid;
	dive_site *unreferenced = divelog.sites.create(std::string());
	uint32_t unreferencedUuid = unreferenced->uuid;
	QCOMPARE(save_dives(target.c_str()), 0);

	clear_dive_file_data();
	QCOMPARE(parse_file(target.c_str(), &divelog), 0);
	QVERIFY(!divelog.dives.empty());
	QVERIFY(divelog.dives.front()->dive_site);
	QCOMPARE(divelog.dives.front()->dive_site->uuid, referencedUuid);
	bool foundUnreferenced = false;
	for (const auto &site: divelog.sites)
		foundUnreferenced |= site->uuid == unreferencedUuid;
	QVERIFY(!foundUnreferenced);
}

#ifdef CAN_INJECT_GIT_FAILURES
// AI-generated (Claude)
// These definitions in the test executable take precedence over the ones in libgit2 (the same
// way LD_PRELOAD would), and pass everything on to libgit2 unless a failure was requested.
// Only the initialization of the local cache repository of create_and_push_remote() is
// affected by the first one: it is the only caller that passes an origin URL. The second
// one only affects the tracking configuration written by the same function, which is the
// only one that sets a variable of a branch.
static bool failCacheRepositoryInit;
static bool failCacheConfigWrite;
static bool failProxyWrite;

extern "C" int git_repository_init_ext(git_repository **out, const char *repoPath, git_repository_init_options *opts)
{
	if (failCacheRepositoryInit && opts && opts->origin_url) {
		giterr_set_str(GITERR_REPOSITORY, "injected failure for the test");
		return -1;
	}
	using InitExt = int (*)(git_repository **, const char *, git_repository_init_options *);
	static InitExt realInitExt = reinterpret_cast<InitExt>(dlsym(RTLD_NEXT, "git_repository_init_ext"));
	return realInitExt(out, repoPath, opts);
}

extern "C" int git_config_set_string(git_config *cfg, const char *name, const char *value)
{
	if (failCacheConfigWrite && name && strncmp(name, "branch.", 7) == 0) {
		giterr_set_str(GITERR_CONFIG, "injected config failure for the test");
		return -1;
	}
	if (failProxyWrite && name && strcmp(name, "http.proxy") == 0) {
		giterr_set_str(GITERR_CONFIG, "injected proxy failure for the test");
		return -1;
	}
	using SetString = int (*)(git_config *, const char *, const char *);
	static SetString realSetString = reinterpret_cast<SetString>(dlsym(RTLD_NEXT, "git_config_set_string"));
	return realSetString(cfg, name, value);
}
#endif

// AI-generated (Claude)
// The device id and serial number of every dive computer of every dive, in log order
using DeviceIdList = std::vector<std::pair<uint32_t, std::string>>;

static DeviceIdList collectDeviceIds()
{
	DeviceIdList result;
	for (const auto &d: divelog.dives) {
		for (const auto &dc: d->dcs)
			result.emplace_back(dc.deviceid, dc.serial);
	}
	return result;
}

// AI-generated (Claude): The device id of a dive computer has to survive a git round trip.
// The git saver writes it for every dive computer that has one and the XML loader keeps
// it, so the git loader must too. A serial number always takes precedence, because the
// device id is the hash of the serial number then.
void TestGitStorage::testGitStorageDeviceId()
{
	QTemporaryDir destinationDir;
	QVERIFY(destinationDir.isValid());
	std::string destination = destinationDir.path().toStdString();
	std::string target = destination + "[main]";
	git_repository *repo = nullptr;
	QCOMPARE(git_repository_init(&repo, destination.c_str(), false), 0);
	git_repository_free(repo);

	QCOMPARE(parse_file(testDataFile("SampleDivesV2.ssrf").c_str(), &divelog), 0);
	QVERIFY(divelog.dives.size() >= 4);

	// The sample file has dive computers with a device id but without a serial number
	// (this is the legacy case that was lost by the git loader).
	bool haveIdWithoutSerial = false;
	for (const auto &id: collectDeviceIds())
		haveIdWithoutSerial |= id.first != 0 && id.second.empty();
	QVERIFY(haveIdWithoutSerial);

	// Cover the remaining combinations explicitly:
	// - a serial number (the device id is its hash),
	// - a device id without a serial number,
	// - a device id that does not match the serial number (the serial number wins),
	// - no device id and no serial number.
	for (int i = 0; i < 4; i++) {
		QVERIFY(divelog.dives[i]->dcs[0].serial.empty());
		divelog.dives[i]->dcs[0].deviceid = 0;
	}
	add_extra_data(&divelog.dives[0]->dcs[0], STRING_KEY_SERIAL_NUMBER, "SN-A");
	divelog.dives[1]->dcs[0].deviceid = 0x1234abcd;
	add_extra_data(&divelog.dives[2]->dcs[0], STRING_KEY_SERIAL_NUMBER, "SN-C");
	uint32_t hashC = divelog.dives[2]->dcs[0].deviceid;
	divelog.dives[2]->dcs[0].deviceid = 0xdeadbeef;

	DeviceIdList expected = collectDeviceIds();
	QCOMPARE(expected[0].first, calculate_string_hash("SN-A"));
	QCOMPARE(expected[1].first, 0x1234abcdu);
	QCOMPARE(expected[3].first, 0u);

	QCOMPARE(save_dives(target.c_str()), 0);
	clear_dive_file_data();
	QCOMPARE(parse_file(target.c_str(), &divelog), 0);

	DeviceIdList loaded = collectDeviceIds();
	// the stored device id does not override the serial number
	expected[2].first = hashC;
	QCOMPARE(loaded.size(), expected.size());
	for (size_t i = 0; i < expected.size(); i++) {
		QVERIFY2(loaded[i] == expected[i], qPrintable(QString("dive computer %1: deviceid %2 serial '%3', expected deviceid %4 serial '%5'")
			.arg(i).arg(loaded[i].first, 8, 16, QChar('0')).arg(loaded[i].second.c_str())
			.arg(expected[i].first, 8, 16, QChar('0')).arg(expected[i].second.c_str())));
	}
}

static std::vector<std::string> reportedErrors;

static void collectErrors(std::string error)
{
	reportedErrors.push_back(std::move(error));
}

#ifdef CAN_INJECT_GIT_FAILURES
// AI-generated (Claude)
// Open a branch that doesn't exist on the remote yet while one of the steps of setting up the
// local cache repository fails. This has to be reported as an error and fail the open, leave no
// incomplete cache behind, and not prevent the next attempt from working.
static void openNewBranchWithFailure(const std::string &branch, bool &failure, const char *expectedError)
{
	std::string failingRepo = gitUrl + "[" + branch + "]";
	std::string failingCache = get_local_dir(gitUrl, branch);

	reportedErrors.clear();
	set_error_cb(collectErrors);
	failure = true;
	int ret = parse_file(failingRepo.c_str(), &divelog);
	failure = false;
	set_error_cb(nullptr);

	QVERIFY(ret != 0);
	QVERIFY(divelog.dives.empty());
	bool reported = false;
	for (const auto &error: reportedErrors)
		reported |= error.find(expectedError) != std::string::npos;
	QVERIFY2(reported, "the failure to set up the cache repository was not reported");

	// nothing is left of the cache, so that the next attempt starts from scratch
	QVERIFY(!QDir(QString::fromStdString(failingCache)).exists());

	// and it works, and creates the branch on the remote
	QCOMPARE(parse_file(failingRepo.c_str(), &divelog), 0);
	QVERIFY(classifyGitSave(failingRepo) == git_save_kind::normal);
}
#endif

// AI-generated (Claude)
// Opening a branch that doesn't exist on the remote yet makes the clone fail, after which the
// branch is created and pushed from a freshly initialized local cache repository. If that
// initialization fails (here: the cache directory can't be set up), this has to be reported
// as an error and fail the open, and not dereference the repository that was never created.
void TestGitStorage::testGitStorageCacheInitFailure()
{
#ifdef CAN_INJECT_GIT_FAILURES
	openNewBranchWithFailure("initfailure", failCacheRepositoryInit, "injected failure for the test");
#else
	QSKIP("injecting libgit2 failures is only implemented for Linux with glibc and a shared libgit2");
#endif
}

// AI-generated (Claude)
// The same, but the repository has been initialized and only the configuration that makes the
// branch track the remote can't be written. The repository has no commit at that point, and
// must not be left behind, as opening it again would not set it up again.
void TestGitStorage::testGitStorageCacheConfigFailure()
{
#ifdef CAN_INJECT_GIT_FAILURES
	openNewBranchWithFailure("configfailure", failCacheConfigWrite, "injected config failure for the test");
#else
	QSKIP("injecting libgit2 failures is only implemented for Linux with glibc and a shared libgit2");
#endif
}

// AI-generated (Claude)
// The same for the clone of a repository that has no local cache yet: the new repository is
// created by Subsurface, and the clone fails when its proxy can't be configured. What the clone
// created so far must not be left behind, as opening the branch again would use it as a cache.
void TestGitStorage::testGitStorageCloneProxyFailure()
{
#ifdef CAN_INJECT_GIT_FAILURES
	auto savedPrefs = prefs;
	prefs.proxy_type = QNetworkProxy::HttpProxy;
	prefs.proxy_host = "127.0.0.1";
	prefs.proxy_port = 3128;
	prefs.proxy_auth = false;
	openNewBranchWithFailure("proxyfailure", failProxyWrite, "injected proxy failure for the test");
	prefs = savedPrefs;
#else
	QSKIP("injecting libgit2 failures is only implemented for Linux with glibc and a shared libgit2");
#endif
}

// AI-generated (Claude)
// Only a clone that fails because the branch is missing on the remote may create the branch. Any
// other failure, here a repository that the remote doesn't serve, has to be reported as a failed
// clone, and must neither create a local cache nor a branch.
void TestGitStorage::testGitStorageCloneFailure()
{
	std::string missingUrl = gitUrl.substr(0, gitUrl.rfind('/')) + "/missing.git";
	std::string missingRepo = missingUrl + "[" + testBranch + "]";
	std::string missingCache = get_local_dir(missingUrl, testBranch);

	reportedErrors.clear();
	set_error_cb(collectErrors);
	int ret = parse_file(missingRepo.c_str(), &divelog);
	set_error_cb(nullptr);

	QVERIFY(ret != 0);
	QVERIFY(divelog.dives.empty());
	bool reported = false;
	for (const auto &error: reportedErrors)
		reported |= error.find("git clone of " + missingUrl + " failed") != std::string::npos;
	QVERIFY2(reported, "the failed clone was not reported as such");
	QVERIFY(!QDir(QString::fromStdString(missingCache)).exists());
}

void TestGitStorage::testGitStorageCloud()
{
	// test writing and reading back from cloud storage
	// connect to the ssrftest repository on the cloud server
	// and repeat the same test as before with the local git storage
	QCOMPARE(parse_file(testDataFile("SampleDivesV2.ssrf").c_str(), &divelog), 0);
	QCOMPARE(save_dives(cloudTestRepo.c_str()), 0);
	clear_dive_file_data();
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	QCOMPARE(save_dives("./SampleDivesV3viacloud.ssrf"), 0);
	QVERIFY(classifyGitSave(cloudTestRepo) == git_save_kind::normal);
	QFile org("./SampleDivesV3.ssrf");
	QVERIFY(org.open(QFile::ReadOnly));
	QFile out("./SampleDivesV3viacloud.ssrf");
	QVERIFY(out.open(QFile::ReadOnly));
	QTextStream orgS(&org);
	QTextStream outS(&out);
	QString readin = orgS.readAll();
	QString written = outS.readAll();
	QCOMPARE(readin, written);
}

void TestGitStorage::testGitStorageCloudOfflineSync()
{
	// make a change to local cache repo (pretending that we did some offline changes)
	// and then open the remote one again and check that things were propagated correctly
	// read the local repo from the previous test and add dive 10
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	QVERIFY(classifyGitSave(localCacheRepo) == git_save_kind::normal);
	std::string loadedCommit = loaded_git_commit;
	QCOMPARE(parse_file(testDataFile("test10.xml").c_str(), &divelog), 0);
	// calling process_loaded_dives() sorts the table, but calling add_imported_dives()
	// causes it to try to update the window title... let's not do that
	divelog.process_loaded_dives();
	// now save only to the local cache but not to the remote server
	git_local_only = true;
	QCOMPARE(save_dives(cloudTestRepo.c_str()), 0);
	QVERIFY(loaded_git_commit != loadedCommit);
	QVERIFY(classifyGitSave(cloudTestRepo) == git_save_kind::normal);
	// AI-generated (Claude): Compare serialized offline and online git states.
	clear_dive_file_data();
	QCOMPARE(parse_file(localCacheRepo.c_str(), &divelog), 0);
	QCOMPARE(save_dives("./SampleDivesV3plus10local.ssrf"), 0);
	clear_dive_file_data();
	// now pretend that we are online again and open the cloud storage and compare
	git_local_only = false;
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	QCOMPARE(save_dives("./SampleDivesV3plus10viacloud.ssrf"), 0);
	QFile org("./SampleDivesV3plus10local.ssrf");
	QVERIFY(org.open(QFile::ReadOnly));
	QFile out("./SampleDivesV3plus10viacloud.ssrf");
	QVERIFY(out.open(QFile::ReadOnly));
	QTextStream orgS(&org);
	QTextStream outS(&out);
	QString readin = orgS.readAll();
	QString written = outS.readAll();
	QCOMPARE(readin, written);
	// write back out to cloud storage, move away the local cache, open again and compare
	QCOMPARE(save_dives(cloudTestRepo.c_str()), 0);
	clear_dive_file_data();
	moveDir(localCacheDir, localCacheDir + "save");
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	QCOMPARE(save_dives("./SampleDivesV3plus10fromcloud.ssrf"), 0);
	org.close();
	QVERIFY(org.open(QFile::ReadOnly));
	QFile out2("./SampleDivesV3plus10fromcloud.ssrf");
	QVERIFY(out2.open(QFile::ReadOnly));
	QTextStream orgS2(&org);
	QTextStream outS2(&out2);
	readin = orgS2.readAll();
	written = outS2.readAll();
	QCOMPARE(readin, written);
}

void TestGitStorage::testGitStorageCloudMerge()
{
	// we want to test a merge - in order to do so we need to make changes to the cloud
	// repo from two clients - but since we have only one client here, we have to cheat
	// a little:
	// the local cache with the 'save' extension will serve as our second client;
	//
	// (1) first we make a change and save it to the cloud
	// (2) then we switch to the second client (i.e., we move that cache back in place)
	// (3) on that second client we make a different change while offline
	// (4) now we take that second client back online and get the merge
	// (5) let's make sure that we have the expected data on the second client
	// (6) go back to the first client and ensure we have the same data there after sync

	// (1) open the repo, add dive test11 and save to the cloud
	git_local_only = false;
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	QCOMPARE(parse_file(testDataFile("test11.xml").c_str(), &divelog), 0);
	divelog.process_loaded_dives();
	QCOMPARE(save_dives(cloudTestRepo.c_str()), 0);
	clear_dive_file_data();

	// (2) switch to the second client by moving the old cache back in place
	moveDir(localCacheDir, localCacheDir + "client1");
	moveDir(localCacheDir + "save", localCacheDir);

	// (3) open the repo from the old cache and add dive test12 while offline
	git_local_only = true;
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	QCOMPARE(parse_file(testDataFile("test12.xml").c_str(), &divelog), 0);
	divelog.process_loaded_dives();
	QCOMPARE(save_dives(cloudTestRepo.c_str()), 0);
	clear_dive_file_data();

	// (4) now take things back online
	git_local_only = false;
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	clear_dive_file_data();

	// (5) now we should have all the dives in our repo on the second client
	// first create the reference data from the xml files:
	QCOMPARE(parse_file("./SampleDivesV3plus10local.ssrf", &divelog), 0);
	QCOMPARE(parse_file(testDataFile("test11.xml").c_str(), &divelog), 0);
	QCOMPARE(parse_file(testDataFile("test12.xml").c_str(), &divelog), 0);
	divelog.process_loaded_dives();
	// AI-generated (Claude): Normalize calculated fields through git before comparing git states.
	QTemporaryDir referenceDir;
	QVERIFY(referenceDir.isValid());
	std::string referenceRepository = referenceDir.path().toStdString();
	std::string referenceTarget = referenceRepository + "[reference]";
	git_repository *referenceRepo = nullptr;
	QCOMPARE(git_repository_init(&referenceRepo, referenceRepository.c_str(), false), 0);
	git_repository_free(referenceRepo);
	QCOMPARE(save_dives(referenceTarget.c_str()), 0);
	clear_dive_file_data();
	QCOMPARE(parse_file(referenceTarget.c_str(), &divelog), 0);
	divelog.process_loaded_dives();
	QCOMPARE(save_dives("./SampleDivesV3plus10-11-12.ssrf"), 0);
	// then load from the cloud
	clear_dive_file_data();
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	divelog.process_loaded_dives();
	QCOMPARE(save_dives("./SampleDivesV3plus10-11-12-merged.ssrf"), 0);
	// finally compare what we have
	QFile org("./SampleDivesV3plus10-11-12-merged.ssrf");
	QVERIFY(org.open(QFile::ReadOnly));
	QFile out("./SampleDivesV3plus10-11-12.ssrf");
	QVERIFY(out.open(QFile::ReadOnly));
	QTextStream orgS(&org);
	QTextStream outS(&out);
	QString readin = orgS.readAll();
	QString written = outS.readAll();
	QCOMPARE(readin, written);
	clear_dive_file_data();

	// (6) move ourselves back to the first client and compare data there
	moveDir(localCacheDir + "client1", localCacheDir);
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	divelog.process_loaded_dives();
	QCOMPARE(save_dives("./SampleDivesV3plus10-11-12-merged-client1.ssrf"), 0);
	QFile client1("./SampleDivesV3plus10-11-12-merged-client1.ssrf");
	QVERIFY(client1.open(QFile::ReadOnly));
	QTextStream client1S(&client1);
	readin = client1S.readAll();
	QCOMPARE(readin, written);
}

void TestGitStorage::testGitStorageCloudMerge2()
{
	// delete a dive offline
	// edit the same dive in the cloud repo
	// merge
	// (1) open repo, delete second dive, save offline
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	divelog.process_loaded_dives();
	QVERIFY(divelog.dives.size() >= 2);
	divelog.delete_multiple_dives(std::vector<struct dive *>{ divelog.dives[1].get() });
	QCOMPARE(save_dives("./SampleDivesMinus1.ssrf"), 0);
	git_local_only = true;
	QCOMPARE(save_dives(localCacheRepo.c_str()), 0);
	git_local_only = false;
	clear_dive_file_data();

	// (2) move cache out of the way
	moveDir(localCacheDir, localCacheDir + "save");

	// (3) now we open the cloud storage repo and modify that second dive
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	QVERIFY(divelog.dives.size() >= 2);
	divelog.process_loaded_dives();
	divelog.dives[1]->notes = "These notes have been modified by TestGitStorage";
	QCOMPARE(save_dives(cloudTestRepo.c_str()), 0);
	clear_dive_file_data();

	// (4) move the saved local cache  backinto place and try to open the cloud repo
	//     -> this forces a merge
	moveDir(localCacheDir + "save", localCacheDir);
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	QCOMPARE(save_dives("./SampleDivesMinus1-merged.ssrf"), 0);
	QCOMPARE(save_dives(cloudTestRepo.c_str()), 0);
	QFile org("./SampleDivesMinus1-merged.ssrf");
	QVERIFY(org.open(QFile::ReadOnly));
	QFile out("./SampleDivesMinus1.ssrf");
	QVERIFY(out.open(QFile::ReadOnly));
	QTextStream orgS(&org);
	QTextStream outS(&out);
	QString readin = orgS.readAll();
	QString written = outS.readAll();
	QCOMPARE(readin, written);
}

void TestGitStorage::testGitStorageCloudMerge3()
{
	// create multi line notes and store them to the cloud repo and local cache
	// edit dive notes offline
	// edit the same dive notes in the cloud repo
	// merge


	// (1) open repo, edit notes of first three dives
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	divelog.process_loaded_dives();
	QVERIFY(divelog.dives.size() >= 3);
	divelog.dives[0]->notes = "Create multi line dive notes\nLine 2\nLine 3\nLine 4\nLine 5\nThat should be enough";
	divelog.dives[1]->notes = "Create multi line dive notes\nLine 2\nLine 3\nLine 4\nLine 5\nThat should be enough";
	divelog.dives[2]->notes = "Create multi line dive notes\nLine 2\nLine 3\nLine 4\nLine 5\nThat should be enough";
	QCOMPARE(save_dives(cloudTestRepo.c_str()), 0);
	clear_dive_file_data();

	// (2) make different edits offline
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	divelog.process_loaded_dives();
	QVERIFY(divelog.dives.size() >= 3);
	divelog.dives[0]->notes = "Create multi line dive notes\nDifferent line 2 and removed 3-5\n\nThat should be enough";
	divelog.dives[1]->notes = "Line 2\nLine 3\nLine 4\nLine 5"; // keep the middle, remove first and last");
	divelog.dives[2]->notes = "single line dive notes";
	git_local_only = true;
	QCOMPARE(save_dives(cloudTestRepo.c_str()), 0);
	git_local_only = false;
	clear_dive_file_data();

	// (3) simulate a second system by moving the cache away and open the cloud storage repo and modify
	//     those first dive notes differently while online
	moveDir(localCacheDir, localCacheDir + "save");
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	divelog.process_loaded_dives();
	QVERIFY(divelog.dives.size() >= 3);
	divelog.dives[0]->notes = "Completely different dive notes\nBut also multi line";
	divelog.dives[1]->notes = "single line dive notes";
	divelog.dives[2]->notes = "Line 2\nLine 3\nLine 4\nLine 5"; // keep the middle, remove first and last");
	QCOMPARE(save_dives(cloudTestRepo.c_str()), 0);
	clear_dive_file_data();

	// (4) move the saved local cache back into place and open the cloud repo -> this forces a merge
	moveDir(localCacheDir + "save", localCacheDir);
	QCOMPARE(parse_file(cloudTestRepo.c_str(), &divelog), 0);
	QCOMPARE(save_dives("./SampleDivesMerge3.ssrf"), 0);
	// we are not trying to compare this to a pre-determined result... what this test
	// checks is that there are no parsing errors with the merge
}

QTEST_GUILESS_MAIN(TestGitStorage)

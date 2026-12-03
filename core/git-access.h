// SPDX-License-Identifier: GPL-2.0
#ifndef GITACCESS_H
#define GITACCESS_H

#include "git2.h"
#include "filterpreset.h"
#include <string>

struct dive_log;
struct git_oid;
struct git_repository;
struct divelog;

#define CLOUD_HOST_US "ssrf-cloud-us.subsurface-divelog.org"  // preferred (faster/bigger) server in the US
#define CLOUD_HOST_U2 "ssrf-cloud-u2.subsurface-divelog.org"  // secondary (older) server in the US
#define CLOUD_HOST_EU "ssrf-cloud-eu.subsurface-divelog.org"  // preferred (faster/bigger) server in Germany
#define CLOUD_HOST_E2 "ssrf-cloud-e2.subsurface-divelog.org"  // secondary (older) server in Germany
#define CLOUD_HOST_PATTERN "ssrf-cloud-..\\.subsurface-divelog\\.org"
#define CLOUD_HOST_GENERIC "cloud.subsurface-divelog.org"

enum remote_transport { RT_LOCAL, RT_HTTPS, RT_SSH, RT_OTHER };

extern bool git_local_only;
extern bool git_remote_sync_successful;
extern void clear_git_id();
extern void set_git_id(const struct git_oid *);
void set_git_update_cb(int(*)(const char *));
int git_storage_update_progress(const char *text);
int get_authorship(git_repository *repo, git_signature **authorp);
// The proxy from the preferences, as a URL for libgit2, or empty for none.
std::string getProxyString();

struct git_info {
	std::string url;
	std::string branch;
	std::string username;
	std::string localdir;
	struct git_repository *repo;
	unsigned is_subsurface_cloud:1;
	enum remote_transport transport;
	git_info();
	~git_info();
};

// AI-generated (Claude)
// Decide, without touching the repository, whether an ordinary save to this
// git destination would REPLACE data the in-memory log is not based on.
// Compare the commit we loaded (loaded_git_commit) with the destination branch
// tip: if the loaded commit is the tip or an ancestor of it the save is a
// normal same-source save; a new or empty branch is safe initial population;
// otherwise the save would overwrite unrelated cloud data and needs confirmation.
enum class git_save_kind {
	normal,      // same-source save, or new/empty branch: write proceeds directly
	replacement, // non-empty destination the log is not based on: caller must confirm
	error,       // could not inspect the destination repository: save must not proceed
};
extern git_save_kind classify_git_save(const struct git_info *info);

extern std::string loaded_git_commit;
extern std::string get_sha(git_repository *repo, const std::string &branch);
extern std::string get_local_dir(const std::string &, const std::string &);
extern bool is_git_repository(const char *filename, struct git_info *info);
extern bool open_git_repository(struct git_info *info);
extern bool remote_repo_uptodate(const char *filename, struct git_info *info);
extern int sync_with_remote(struct git_info *);
extern int git_save_dives(struct git_info *, bool select_only, bool allow_replacement = false);
extern int git_load_dives(struct git_info *, struct divelog *log);
extern int do_git_save(struct git_info *, bool select_only, bool create_empty, bool allow_replacement = false);
extern int git_create_local_repo(const std::string &filename);

#endif // GITACCESS_H

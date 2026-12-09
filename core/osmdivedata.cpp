// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "osmdivedata.h"
#include "errorhelper.h"

#include <git2.h>

// Only the data branch is fetched, into the usual remote-tracking name.
static const char *const fetchSpec = "+refs/heads/data:refs/remotes/origin/data";
static const char *const sitesFile = "refs/remotes/origin/data:sites.geojson";

// The message of the last libgit2 error, for the log.
static const char *last_error()
{
	return giterr_last() ? giterr_last()->message : "(unspecified)";
}

// Open the local copy, or create an empty one on first use.
static int open_or_create(git_repository **repo, const std::string &localdir)
{
	if (git_repository_open_bare(repo, localdir.c_str()) == 0)
		return 0;
	return git_repository_init(repo, localdir.c_str(), true);
}

// Point the "origin" remote at url, creating it if needed. Setting the URL
// each time means the copy follows the extract if its repository moves.
static int set_origin(git_remote **origin, git_repository *repo, const std::string &url)
{
	if (git_remote_lookup(origin, repo, "origin") != 0)
		return git_remote_create_with_fetchspec(origin, repo, "origin", url.c_str(), fetchSpec);
	if (url == git_remote_url(*origin))
		return 0;
	git_remote_free(*origin);
	*origin = nullptr;
	int error = git_remote_set_url(repo, "origin", url.c_str());
	return error ? error : git_remote_lookup(origin, repo, "origin");
}

// Fetch the data branch into the local copy at localdir, creating it if needed.
int osm_dive_data_fetch(const std::string &localdir, const std::string &url, const std::string &proxy)
{
	git_repository *repo = nullptr;
	git_remote *origin = nullptr;
	int error = open_or_create(&repo, localdir);
	if (!error)
		error = set_origin(&origin, repo, url);
	if (!error) {
		git_fetch_options opts = GIT_FETCH_OPTIONS_INIT;
		if (!proxy.empty()) {
			opts.proxy_opts.type = GIT_PROXY_SPECIFIED;
			opts.proxy_opts.url = proxy.c_str();
		}
		error = git_remote_fetch(origin, nullptr, &opts, nullptr);
	}
	if (error)
		report_info("OSM dive sites: fetch from %s failed: %s", url.c_str(), last_error());
	git_remote_free(origin);
	git_repository_free(repo);
	return error;
}

// The sites.geojson from the last fetch, or empty if there is none.
std::string osm_dive_data_read(const std::string &localdir)
{
	std::string json;
	git_repository *repo = nullptr;
	if (git_repository_open_bare(&repo, localdir.c_str()) != 0)
		return json;
	git_object *blob = nullptr;
	if (git_revparse_single(&blob, repo, sitesFile) == 0 && git_object_type(blob) == GIT_OBJ_BLOB) {
		const git_blob *file = reinterpret_cast<const git_blob *>(blob);
		json.assign(static_cast<const char *>(git_blob_rawcontent(file)), git_blob_rawsize(file));
	}
	git_object_free(blob);
	git_repository_free(repo);
	return json;
}

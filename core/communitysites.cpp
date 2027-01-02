// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "communitysites.h"
#include "errorhelper.h"

#include <git2.h>
#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>

// Where a fetched branch is kept: the usual remote-tracking name.
static std::string tracking_ref(const std::string &branch)
{
	return "refs/remotes/origin/" + branch;
}

// What one source may bring, so that a broken or hostile source can't fill
// the disk or keep a fetch going for ever. Memory is only partly covered:
// while fetching, libgit2 rebuilds each delta-compressed object at the size
// the pack declares, and it has no way to cap that, so a hostile pack can
// still make the fetch ask for a lot of memory. The OpenStreetMap
// extract is about 1.5 MB.
static const size_t max_fetch_bytes = 256 * 1024 * 1024;
static const size_t max_fetch_seconds = 300;

// Where the file at path on the fetched branch stands.
enum class FileState { NoBranch, NoFile, TooLarge, Found };

// Find the file at path on the fetched branch, and check its size from the
// object's header without reading it, so that an oversized file is never
// loaded to be parsed.
static FileState find_file(git_repository *repo, const std::string &branch, const std::string &path, git_oid *id)
{
	git_oid tip;
	if (git_reference_name_to_id(&tip, repo, tracking_ref(branch).c_str()) != 0)
		return FileState::NoBranch;
	FileState state = FileState::NoFile;
	git_commit *commit = nullptr;
	git_tree *tree = nullptr;
	git_tree_entry *entry = nullptr;
	git_odb *odb = nullptr;
	// A folder of that name is no better than nothing.
	if (git_commit_lookup(&commit, repo, &tip) == 0 && git_commit_tree(&tree, commit) == 0 &&
	    git_tree_entry_bypath(&entry, tree, path.c_str()) == 0 && git_tree_entry_type(entry) == GIT_OBJ_BLOB &&
	    git_repository_odb(&odb, repo) == 0) {
		*id = *git_tree_entry_id(entry);
		size_t size = 0;
		git_object_t type;
		if (git_odb_read_header(&size, &type, odb, id) == 0)
			state = size <= community_sites_max_file_bytes ? FileState::Found : FileState::TooLarge;
	}
	git_odb_free(odb);
	git_tree_entry_free(entry);
	git_tree_free(tree);
	git_commit_free(commit);
	return state;
}

// Stop a fetch that brings too much or takes too long. libgit2 calls this only
// while data arrives, so a server that stalls before sending anything isn't
// stopped here. libgit2's connection timeouts are global options, which would
// also apply to Subsurface's cloud storage, so they are left alone.
struct FetchLimits {
	std::chrono::steady_clock::time_point start = std::chrono::steady_clock::now();
	std::string exceeded; // why the fetch was stopped, if it was
};

// Called by libgit2 as data arrives: stop the fetch once it is past either limit.
static int limit_transfer(const git_transfer_progress *stats, void *payload)
{
	FetchLimits *limits = static_cast<FetchLimits *>(payload);
	if (stats->received_bytes > max_fetch_bytes)
		limits->exceeded = "the source sent more than " + std::to_string(max_fetch_bytes / (1024 * 1024)) + " MB";
	else if (std::chrono::steady_clock::now() - limits->start > std::chrono::seconds(max_fetch_seconds))
		limits->exceeded = "the fetch took longer than " + std::to_string(max_fetch_seconds / 60) + " minutes";
	return limits->exceeded.empty() ? 0 : -1;
}

// The address without any user name or password in it, for the log. A
// password can hold a "/" that should have been encoded, so everything up to
// the last "@" goes: at worst, a path with an "@" in it is cut short.
static std::string without_credentials(const std::string &url)
{
	size_t start = url.find("://");
	start = start == std::string::npos ? 0 : start + 3;
	size_t at = url.rfind('@');
	if (at == std::string::npos || at < start)
		return url;
	return url.substr(0, start) + url.substr(at + 1);
}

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
// each time means the copy follows the source if its repository moves.
static int set_origin(git_remote **origin, git_repository *repo, const std::string &url)
{
	if (git_remote_lookup(origin, repo, "origin") != 0)
		return git_remote_create(origin, repo, "origin", url.c_str());
	if (url == git_remote_url(*origin))
		return 0;
	git_remote_free(*origin);
	*origin = nullptr;
	int error = git_remote_set_url(repo, "origin", url.c_str());
	return error ? error : git_remote_lookup(origin, repo, "origin");
}

// Whether the remote, as last connected, has the branch.
static bool remote_has_branch(git_remote *origin, const std::string &branch)
{
	const git_remote_head **heads = nullptr;
	size_t count = 0;
	if (git_remote_ls(&heads, &count, origin) != 0)
		return false;
	std::string name = "refs/heads/" + branch;
	for (size_t i = 0; i < count; i++) {
		if (name == heads[i]->name)
			return true;
	}
	return false;
}

// Fetch one branch into the local copy at localdir, creating it if needed.
int community_sites_fetch(const std::string &localdir, const std::string &url, const std::string &branch,
			  const std::string &path, const std::string &proxy, std::string *error_message)
{
	git_repository *repo = nullptr;
	git_remote *origin = nullptr;
	std::string reason;
	FetchLimits limits;
	// A branch name such as "*" would make the fetch spec below a pattern.
	if (branch.empty() || !git_reference_is_valid_name(("refs/heads/" + branch).c_str())) {
		if (error_message)
			*error_message = "\"" + branch + "\" is not a branch name";
		return GIT_EINVALIDSPEC;
	}
	int error = open_or_create(&repo, localdir);
	// Where the branch was, to go back to if the fetch brings no usable file.
	git_oid before;
	bool had_before = !error && git_reference_name_to_id(&before, repo, tracking_ref(branch).c_str()) == 0;
	if (!error)
		error = set_origin(&origin, repo, url);
	if (!error) {
		// Name the one branch to fetch, whatever the remote's own fetch spec says.
		std::string spec = "+refs/heads/" + branch + ":" + tracking_ref(branch);
		char *specs[] = { spec.data() };
		git_strarray refspecs = { specs, 1 };
		git_fetch_options opts = GIT_FETCH_OPTIONS_INIT;
		opts.callbacks.transfer_progress = &limit_transfer;
		opts.callbacks.payload = &limits;
		if (!proxy.empty()) {
			opts.proxy_opts.type = GIT_PROXY_SPECIFIED;
			opts.proxy_opts.url = proxy.c_str();
		}
#if LIBGIT2_VER_MAJOR > 1 || (LIBGIT2_VER_MAJOR == 1 && LIBGIT2_VER_MINOR >= 7)
		// Every fetch brings only the branch's latest commit, not its
		// history: a daily extract gains a commit a day, which nobody here
		// needs. Not only the first: libgit2 1.7's full fetch into a shallow
		// copy drops the copy's record of being shallow without bringing the
		// history, which leaves it broken. Only a web address: libgit2 can't
		// fetch a local repository shallow.
		if (url.rfind("https://", 0) == 0 || url.rfind("http://", 0) == 0)
			opts.depth = 1;
#endif
		error = git_remote_fetch(origin, &refspecs, &opts, nullptr);
	}
	if (error)
		reason = limits.exceeded.empty() ? last_error() : limits.exceeded;
	// A branch the source has removed brings nothing, without an error, and
	// leaves the copy from an earlier fetch in place: the remote's list of
	// branches, which stays readable after the fetch, says whether it's there.
	if (!error && !remote_has_branch(origin, branch)) {
		error = GIT_ENOTFOUND;
		reason = "there is no branch named " + branch;
	}
	// A fetch of a branch the source doesn't have brings nothing, without an error.
	if (!error) {
		git_oid id;
		switch (find_file(repo, branch, path, &id)) {
		case FileState::NoBranch:
			error = GIT_ENOTFOUND;
			reason = "there is no branch named " + branch;
			break;
		case FileState::NoFile:
			error = GIT_ENOTFOUND;
			reason = "branch " + branch + " has no file named " + path;
			break;
		case FileState::TooLarge:
			error = GIT_EINVALID;
			reason = path + " is larger than " + std::to_string(community_sites_max_file_bytes / (1024 * 1024)) + " MB";
			break;
		case FileState::Found:
			break;
		}
	}
	// Keep the file from the last good fetch, rather than a branch without it.
	// A fetch that fails can have moved the branch before it did.
	if (error && repo) {
		git_reference *ref = nullptr;
		if (had_before)
			git_reference_create(&ref, repo, tracking_ref(branch).c_str(), &before, 1, "keep the last good fetch");
		else if (git_reference_lookup(&ref, repo, tracking_ref(branch).c_str()) == 0)
			git_reference_delete(ref);
		git_reference_free(ref);
	}
	if (error) {
		report_info("Community dive sites: fetch of %s from %s failed: %s", branch.c_str(), without_credentials(url).c_str(), reason.c_str());
		if (error_message)
			*error_message = reason;
	}
	git_remote_free(origin);
	git_repository_free(repo);
	return error;
}

// Whether the last fetch brought the file, without reading it.
bool community_sites_has(const std::string &localdir, const std::string &branch, const std::string &path)
{
	git_repository *repo = nullptr;
	if (git_repository_open_bare(&repo, localdir.c_str()) != 0)
		return false;
	git_oid id;
	bool found = find_file(repo, branch, path, &id) == FileState::Found;
	git_repository_free(repo);
	return found;
}

// A loop rather than std::regex: the name comes from a source's file, and
// libstdc++'s regex recurses per character, so a long one could overflow
// the stack.
bool community_short_name_valid(const std::string &name)
{
	auto alnum = [](char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9'); };
	if (name.empty() || !alnum(name[0]))
		return false;
	return std::all_of(name.begin(), name.end(), [&alnum](char c) { return alnum(c) || c == '.' || c == '-' || c == '_'; });
}

// The file from the last fetch, or empty if there is none.
std::string community_sites_read(const std::string &localdir, const std::string &branch, const std::string &path)
{
	std::string text;
	git_repository *repo = nullptr;
	if (git_repository_open_bare(&repo, localdir.c_str()) != 0)
		return text;
	git_oid id;
	git_blob *blob = nullptr;
	if (find_file(repo, branch, path, &id) == FileState::Found && git_blob_lookup(&blob, repo, &id) == 0)
		text.assign(static_cast<const char *>(git_blob_rawcontent(blob)), git_blob_rawsize(blob));
	git_blob_free(blob);
	git_repository_free(repo);
	return text;
}

// The links below are read with loops rather than std::regex, for the same
// reason as the short name: they come from a paste, a file or the log, and
// the regex's stack use grows with their length.
// Whether c is an ASCII digit, whatever the locale.
static bool is_digit(char c)
{
	return c >= '0' && c <= '9';
}

// Whether c is white space, as a paste may start or end with.
static bool is_space(char c)
{
	return std::isspace(static_cast<unsigned char>(c)) != 0;
}

// text in lower case, ASCII only, as OpenStreetMap's types are.
static std::string lower(std::string text)
{
	for (char &c: text)
		c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
	return text;
}

// Whether text, from pos on, starts with prefix, case ignored. If it does,
// pos moves past it.
static bool skip_prefix(const std::string &text, size_t &pos, const char *prefix)
{
	size_t n = strlen(prefix);
	if (text.size() - pos < n || lower(text.substr(pos, n)) != prefix)
		return false;
	pos += n;
	return true;
}

// "node/123", "way/123" or "relation/123" at pos, case ignored, as
// "node/123". If tail is true, anything may follow after a "/", "?" or "#".
// The number loses any zeros in front, so "node/0123" is the extract's
// "node/123", and OpenStreetMap's numbers fit in 64 bits, so 19 digits at most.
static std::string osm_object(const std::string &text, size_t pos, bool tail)
{
	std::string type;
	for (const char *t: { "node/", "way/", "relation/" }) {
		if (skip_prefix(text, pos, t)) {
			type = t;
			break;
		}
	}
	if (type.empty())
		return std::string();
	size_t digits = pos;
	while (pos < text.size() && is_digit(text[pos]))
		pos++;
	if (pos == digits)
		return std::string();
	if (pos < text.size() && !(tail && (text[pos] == '/' || text[pos] == '?' || text[pos] == '#')))
		return std::string();
	while (digits < pos && text[digits] == '0')
		digits++;
	if (digits == pos || pos - digits > 19)
		return std::string();
	return type + text.substr(digits, pos - digits);
}

// Read the link a diver pasted. OpenStreetMap forms come first, because
// "https://www.openstreetmap.org/node/123" also looks like "source:id".
std::string community_ref_from_text(const std::string &textIn)
{
	size_t first = 0, last = textIn.size();
	while (first < last && is_space(textIn[first]))
		first++;
	while (last > first && is_space(textIn[last - 1]))
		last--;
	std::string text = textIn.substr(first, last - first);
	if (text.empty())
		return std::string();
	if (std::all_of(text.begin(), text.end(), is_digit)) {
		std::string object = osm_object("node/" + text, 0, false);
		return object.empty() ? std::string() : "osm:" + object;
	}
	// "osm:node/1", "openstreetmap.org/node/1", with "http(s)://" and "www."
	// if the diver likes, or just "node/1".
	size_t pos = 0;
	if (!skip_prefix(text, pos, "osm:")) {
		size_t url = pos;
		if (!skip_prefix(text, url, "https://"))
			skip_prefix(text, url, "http://");
		skip_prefix(text, url, "www.");
		if (skip_prefix(text, url, "openstreetmap.org/"))
			pos = url;
	}
	std::string object = osm_object(text, pos, true);
	if (!object.empty())
		return object.size() <= static_cast<size_t>(community_id_max) ? "osm:" + object : std::string();
	// Another source's link: a short name as the model reads it, a colon and
	// an id, with no space anywhere. "osm:" that isn't an OpenStreetMap link
	// is a mistake, not another source.
	size_t colon = text.find(':');
	if (colon == std::string::npos || colon + 1 == text.size() ||
	    colon > static_cast<size_t>(community_short_name_max) || text.size() - colon - 1 > static_cast<size_t>(community_id_max) ||
	    std::any_of(text.begin(), text.end(), is_space) ||
	    !community_short_name_valid(text.substr(0, colon)) ||
	    text.find("://") != std::string::npos || lower(text.substr(0, 4)) == "osm:")
		return std::string();
	return text;
}

// The OpenStreetMap page of an "osm:" link.
std::string community_ref_osm_url(const std::string &ref)
{
	if (ref.compare(0, 4, "osm:") != 0)
		return std::string();
	std::string object = osm_object(ref, 4, false);
	// Refs are stored in lower case; one that isn't, or is too long, wasn't
	// made here.
	if (object.empty() || object != ref.substr(4) || object.size() > static_cast<size_t>(community_id_max))
		return std::string();
	return "https://www.openstreetmap.org/" + object;
}

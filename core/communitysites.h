// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef COMMUNITYSITES_H
#define COMMUNITYSITES_H

#include <cstddef>
#include <string>

// The largest file a source may have. A larger one is treated like a missing
// file, so the local copy keeps the last good one. The file is read on the
// GUI thread, so this keeps a hostile one from freezing Subsurface for long;
// the OpenStreetMap extract is about 1.5 MB.
const size_t community_sites_max_file_bytes = 16 * 1024 * 1024;

// A source of community dive sites is a git repository with one GeoJSON file
// on one branch, such as the daily extract of OpenStreetMap's dive sites
// (branch "data", file "sites.geojson"). Subsurface keeps a copy of that
// branch in a local bare repository, so each fetch brings only what changed.
// Nothing about the user's dives is sent: a fetch only reads.

// Fetch branch from url into the bare repository at localdir, creating the
// repository on first use. proxy is a proxy URL, or empty to connect
// directly. It blocks until done, so call it off the GUI thread. Returns 0 on
// success, or a libgit2 error code; if error is given, it then gets the
// reason. A source without that branch, or without a file at path on it,
// counts as an error, so a mistyped source doesn't look like an empty one,
// and so does a file larger than community_sites_max_file_bytes. A fetch
// that brings more than 256 MB, or is still bringing data after 5 minutes, is
// stopped. The local copy then keeps the branch as it was, with the last good
// file. A server that stops answering altogether isn't stopped: nothing
// should wait for this to return. A branch name that isn't one fails at once.
int community_sites_fetch(const std::string &localdir, const std::string &url, const std::string &branch,
			  const std::string &path, const std::string &proxy, std::string *error = nullptr);

// The file at path on branch, as last fetched into localdir, or an empty
// string if nothing has been fetched yet or the file is too large.
std::string community_sites_read(const std::string &localdir, const std::string &branch, const std::string &path);

// Whether the last fetch into localdir brought a file at path on branch,
// without reading it.
bool community_sites_has(const std::string &localdir, const std::string &branch, const std::string &path);

// AI-generated (Claude)
// Whether a source's short name, such as "osm" or "dive-sites.net", can start
// a link: a letter or digit, then letters, digits, dots, dashes and
// underscores. Anything else, a space or a colon say, would make links that
// can't be read back.
bool community_short_name_valid(const std::string &name);

// A short name and an id are a few words at most; longer ones, which only a
// broken or hostile file would give, make no links, as every link repeats them.
static const int community_short_name_max = 64;
static const int community_id_max = 256;

// A dive site is linked to a community site by a ref, "source:id", such as
// "osm:node/123" for an OpenStreetMap node.

// Read a link from what a diver pastes: "node/123", "osm:node/123", an
// openstreetmap.org address, or a bare number, which is taken as a node.
// Another source's "source:id" is kept as it is. Returns an empty string if
// the text can't be read as a link.
std::string community_ref_from_text(const std::string &text);

// The OpenStreetMap page of an "osm:" link, e.g.
// https://www.openstreetmap.org/node/123; empty for other sources.
std::string community_ref_osm_url(const std::string &ref);

#endif

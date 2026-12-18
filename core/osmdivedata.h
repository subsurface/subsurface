// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef OSMDIVEDATA_H
#define OSMDIVEDATA_H

#include <string>

// The daily extract of OpenStreetMap's dive sites is a git repository whose
// "data" branch holds one file, sites.geojson. Subsurface keeps a copy of
// that branch in a bare repository, so each fetch brings only what changed.

// Fetch the data branch from url into the bare repository at localdir,
// creating the repository on first use. proxy is a proxy URL, or empty to
// connect directly. It blocks until done, so call it off the GUI thread.
// Returns 0 on success, or a libgit2 error code.
int osm_dive_data_fetch(const std::string &localdir, const std::string &url, const std::string &proxy);

// The sites.geojson last fetched into localdir, or an empty string if
// nothing has been fetched yet.
std::string osm_dive_data_read(const std::string &localdir);

#endif

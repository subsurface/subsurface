// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef CYLINDERCHANGES_H
#define CYLINDERCHANGES_H

#include <string>
#include <vector>

// The cylinders that importing dives changed, when an import replaced existing
// dives with "prefer downloaded", one text per dive. process_imported_dives()
// clears them, and merging a dive adds to them.
void clear_cylinder_changes();
void add_cylinder_change(std::string text);
const std::vector<std::string> &get_cylinder_changes();

// The changes as the text of the file, with a heading; empty if there are none.
std::string cylinder_changes_text();

// Writes the changes to a new text file in the given directory, by default the
// one for the dive log. Returns its path, or an empty string if there are no
// changes or the file can't be written.
std::string write_cylinder_changes(const std::string &dir);
std::string write_cylinder_changes();

#endif // CYLINDERCHANGES_H

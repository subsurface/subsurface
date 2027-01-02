// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef COMMUNITYSITECOMPARE_H
#define COMMUNITYSITECOMPARE_H

#include <QCoreApplication>

class QWidget;
struct dive_site;

// Comparing one of the user's sites with the community site it is linked to.
// Where the name or position differs, the two are shown side by side with a
// radio button on each side, and the diver chooses which to keep. Nothing
// changes without that, and the change is one undo step. Only the site's own
// values change, so nothing new is stored in the log.
class CommunitySiteCompare {
	Q_DECLARE_TR_FUNCTIONS(CommunitySiteCompare)
public:
	// Compare ds with its community site. When the diver asked (the site
	// page's button), say why there is nothing to compare; when it is
	// offered after linking, say nothing then.
	static void offer(QWidget *parent, dive_site *ds, bool asked);
};

#endif

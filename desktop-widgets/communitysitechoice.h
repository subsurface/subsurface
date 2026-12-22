// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef COMMUNITYSITECHOICE_H
#define COMMUNITYSITECHOICE_H

#include <QCoreApplication>
#include <QGeoCoordinate>
#include <QString>

class QWidget;

// Choosing a community dive site, e.g. one from OpenStreetMap, as the site of
// the selected dives. The dives get the user's own site that is linked to it,
// or a new site made from it and linked to it. A site the user already has is
// never changed without asking.

class CommunitySiteChoice {
	Q_DECLARE_TR_FUNCTIONS(CommunitySiteChoice)
public:
	// From the map's card: if the current dive already has a different site,
	// ask whether to link that site to the community site or use another site.
	static void useForSelectedDives(QWidget *parent, const QString &ref);

	// From the site search, where choosing a site replaces the dive's site as
	// usual: use the user's site linked to ref, or make one. Returns the
	// number of dives changed.
	static int setForSelectedDives(const QString &name, const QGeoCoordinate &coordinate, const QString &ref);
};

#endif

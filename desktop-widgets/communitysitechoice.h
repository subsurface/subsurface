// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef COMMUNITYSITECHOICE_H
#define COMMUNITYSITECHOICE_H

#include <QCoreApplication>
#include <QGeoCoordinate>
#include <QString>
#include <cstdint>

class QWidget;

// Choosing a community dive site, e.g. one from OpenStreetMap, as the site of
// the selected dives. The dives get one of the user's own sites linked to it,
// or a new site made from it and linked to it. A site the user already has is
// never changed without asking.

class CommunitySiteChoice {
	Q_DECLARE_TR_FUNCTIONS(CommunitySiteChoice)
public:
	// From the map's card: if the current dive already has a different site,
	// ask whether to link that site to the community site or use another site.
	// ref is a copy: the community sites can be read again while it asks.
	static void useForSelectedDives(QWidget *parent, QString ref);

	// From the card on one of the user's own flags: use that site, or ask for
	// a name and make a new site at the same place, with the same link. The
	// sites are given by uuid, as they can go while the card is shown.
	static void useSiteForSelectedDives(uint32_t uuid);
	static void makeSiteAtSamePlace(QWidget *parent, uint32_t uuid);

	// From the same card: link the site to the community site ref, then offer
	// to compare the two.
	static void linkSite(QWidget *parent, uint32_t uuid, const QString &ref);

	// From the site search, where choosing a site replaces the dive's site as
	// usual: use the user's site linked to ref, asking which if there are
	// several, or make one. Returns the number of dives changed. The strings
	// are copies: the community sites can be read again while it asks.
	static int setForSelectedDives(QWidget *parent, QString name, QGeoCoordinate coordinate, QString ref);
};

#endif

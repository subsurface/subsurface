// SPDX-License-Identifier: GPL-2.0
#ifndef QMLMAPWIDGETHELPER_H
#define QMLMAPWIDGETHELPER_H

#include "core/units.h"
#include "core/subsurface-qt/divelistnotifier.h"
#include <QObject>
#include <QGeoCoordinate>
#include <QSet>
#include <QVariantMap>

#if defined(Q_OS_IOS) || defined(Q_OS_ANDROID)
#include <QtPlugin>
Q_IMPORT_PLUGIN(QGeoServiceProviderFactoryGooglemaps)
#endif

#include "qt-models/maplocationmodel.h"
#include "qt-models/communitysitemodel.h"
class MapLocation;
struct dive_site;

class MapWidgetHelper : public QObject {

	Q_OBJECT
	Q_PROPERTY(QObject *map MEMBER m_map)
	Q_PROPERTY(MapLocationModel *model MEMBER m_mapLocationModel NOTIFY modelChanged)
	Q_PROPERTY(CommunitySiteModel *communityModel MEMBER m_communitySiteModel CONSTANT)
	Q_PROPERTY(bool editMode MEMBER m_editMode NOTIFY editModeChanged)
	Q_PROPERTY(QString pluginObject READ pluginObject NOTIFY pluginObjectChanged)
	Q_PROPERTY(bool showCentreCrosshair READ showCentreCrosshair CONSTANT)
	// Whether the map's card offers to use a community site for the selected
	// dives. The desktop turns it on; it handles communitySiteChosen.
	Q_PROPERTY(bool canUseCommunitySites MEMBER m_canUseCommunitySites NOTIFY canUseCommunitySitesChanged)
	// Goes up whenever the selection, the dives' sites or a site changes, so
	// that QML bindings that ask about them are evaluated again.
	Q_PROPERTY(int logRevision READ logRevision NOTIFY logRevisionChanged)

public:
	explicit MapWidgetHelper(QObject *parent = NULL);

	void centerOnSelectedDiveSite();
	Q_INVOKABLE QGeoCoordinate getCoordinates(struct dive_site *ds);
	Q_INVOKABLE void centerOnDiveSite(struct dive_site *ds);
	Q_INVOKABLE void reloadMapLocations();
	Q_INVOKABLE void copyToClipboardCoordinates(QGeoCoordinate coord, bool formatTraditional);
	Q_INVOKABLE void calculateSmallCircleRadius(QGeoCoordinate coord);
	Q_INVOKABLE void updateCurrentDiveSiteCoordinatesFromMap(struct dive_site *ds, QGeoCoordinate coord);
	Q_INVOKABLE void selectVisibleLocations();
	Q_INVOKABLE void selectedLocationChanged(struct dive_site *ds);
	Q_INVOKABLE QVariantMap communitySite(const QString &ref) const;
	Q_INVOKABLE QString logbookSiteName(const QString &ref) const;
	Q_INVOKABLE int logbookSiteCount(const QString &ref) const;
	Q_INVOKABLE bool isCurrentDiveSite(const QString &ref) const;
	Q_INVOKABLE bool hasLinkedFlag(const QString &ref) const;
	Q_INVOKABLE int selectedDiveCount() const;
	Q_INVOKABLE void useCommunitySite(const QString &ref);
	Q_INVOKABLE unsigned int siteUuid(struct dive_site *ds) const;
	Q_INVOKABLE QVariantMap flagCard(unsigned int uuid) const;
	void setSelected(const std::vector<dive_site *> divesites);
	QString pluginObject();
	bool editMode() const;
	bool showCentreCrosshair() const;
	int logRevision() const;

private:
	void updateEditMode();
	QObject *m_map;
	MapLocationModel *m_mapLocationModel;
	CommunitySiteModel *m_communitySiteModel;
	qreal m_smallCircleRadius;
	bool m_editMode;
	bool m_canUseCommunitySites = false;
	int m_logRevision = 0;
	QSet<QString> m_flaggedRefs; // refs of the user's sites whose flags are drawn
	void bumpLogRevision();

private slots:
	void diveSiteChanged(struct dive_site *ds, int field);

signals:
	void modelChanged();
	void editModeChanged();
	void selectedDivesChanged(const QList<int> &list);
	void coordinatesChanged(struct dive_site *ds, const location_t &);
	void pluginObjectChanged();
	void canUseCommunitySitesChanged();
	void logRevisionChanged();
	// The diver chose the community site ref, e.g. "osm:node/123", for the selected dives.
	void communitySiteChosen(const QString &ref);
	// On a flag's card, the diver chose one of their own sites for the
	// selected dives, or wants a new one where the flag is.
	void ownSiteChosen(unsigned int uuid);
	void newSiteWanted(unsigned int uuid);
	// The diver says that this site of theirs is the community site ref.
	void linkWanted(unsigned int uuid, const QString &ref);
};

#endif

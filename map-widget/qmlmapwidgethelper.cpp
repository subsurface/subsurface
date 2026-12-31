// SPDX-License-Identifier: GPL-2.0
#include <QApplication>
#include <QClipboard>
#include <QDebug>
#include <QVector>

#include "qmlmapwidgethelper.h"
#include "core/divefilter.h"
#include "core/divelist.h"
#include "core/divelog.h"
#include "core/divesite.h"
#include "core/pref.h"
#include "core/trip.h" // AI-generated (Claude): for the tripSelected signal
#include "core/qthelper.h"
#include "core/range.h"
#include "core/selection.h"
#include "core/string-format.h"
#include "qt-models/maplocationmodel.h"
#include "qt-models/divelocationmodel.h"
#ifndef SUBSURFACE_MOBILE
#include "desktop-widgets/mapwidget.h"
#endif

#define SMALL_CIRCLE_RADIUS_PX            26.0

// Sets up the models behind the map: the user's dive sites, and the
// community dive sites, which start loading at once.
MapWidgetHelper::MapWidgetHelper(QObject *parent) : QObject(parent)
{
	m_mapLocationModel = new MapLocationModel(this);
	m_communitySiteModel = CommunitySiteModel::instance();
	m_communitySiteModel->refresh();
	m_smallCircleRadius = SMALL_CIRCLE_RADIUS_PX;
	m_map = nullptr;
	m_editMode = false;
	connect(&diveListNotifier, &DiveListNotifier::diveSiteChanged, this, &MapWidgetHelper::diveSiteChanged);
	// AI-generated (Claude): the community site card, and which dots are drawn, depend on these.
	connect(&diveListNotifier, &DiveListNotifier::diveSiteChanged, this, &MapWidgetHelper::bumpLogRevision);
	connect(&diveListNotifier, &DiveListNotifier::diveSiteAdded, this, &MapWidgetHelper::bumpLogRevision);
	connect(&diveListNotifier, &DiveListNotifier::diveSiteDeleted, this, &MapWidgetHelper::bumpLogRevision);
	connect(&diveListNotifier, &DiveListNotifier::divesSelected, this, &MapWidgetHelper::bumpLogRevision);
	connect(&diveListNotifier, &DiveListNotifier::tripSelected, this, &MapWidgetHelper::bumpLogRevision);
	connect(&diveListNotifier, &DiveListNotifier::divesChanged, this, &MapWidgetHelper::bumpLogRevision);
	connect(&diveListNotifier, &DiveListNotifier::dataReset, this, &MapWidgetHelper::bumpLogRevision);
	// And on the community sites read: a source can be turned off or removed.
	connect(m_communitySiteModel, &QAbstractItemModel::modelReset, this, &MapWidgetHelper::bumpLogRevision);
	// And on which flags are drawn: a filter can hide a site's dives.
	connect(m_mapLocationModel, &QAbstractItemModel::modelReset, this, &MapWidgetHelper::bumpLogRevision);
}

// AI-generated (Claude)
// The map coordinate of a dive site, or an invalid QGeoCoordinate if the
// site has no GPS location or one that cannot exist (e.g. latitude and
// longitude stored the wrong way round). Note that QGeoCoordinate::distanceTo()
// returns 0 for an invalid coordinate, so callers must check isValid()
// rather than rely on distances.
static QGeoCoordinate siteCoordinate(const struct dive_site *ds)
{
	if (!ds || !ds->has_gps_location())
		return QGeoCoordinate();
	return QGeoCoordinate(ds->location.lat.udeg * 0.000001, ds->location.lon.udeg * 0.000001);
}

// The dive site's coordinate for QML, which treats 0, 0 as "no location".
QGeoCoordinate MapWidgetHelper::getCoordinates(struct dive_site *ds)
{
	QGeoCoordinate coord = siteCoordinate(ds);
	return coord.isValid() ? coord : QGeoCoordinate(0.0, 0.0);
}

// Select the dive site on the map and move the map to it, if it has a usable
// location.
void MapWidgetHelper::centerOnDiveSite(struct dive_site *ds)
{
	m_mapLocationModel->setSelected(ds);
	QGeoCoordinate dsCoord = siteCoordinate(ds);
	if (!dsCoord.isValid()) {
		// dive site with no usable GPS location
		QMetaObject::invokeMethod(m_map, "deselectMapLocation");
	} else {
		QMetaObject::invokeMethod(m_map, "centerOnCoordinate", Q_ARG(QVariant, QVariant::fromValue(dsCoord)));
	}
}

// The sites of the selected dives changed: draw their flags as selected.
void MapWidgetHelper::setSelected(const std::vector<dive_site *> divesites)
{
	m_mapLocationModel->setSelected(std::move(divesites));
	m_mapLocationModel->selectionChanged();
	updateEditMode();
	// AI-generated (Claude): a selection made in the dive list comes only
	// this way, without the notifier's divesSelected.
	bumpLogRevision();
}

// Move the map to show the selected dive sites that have a usable location:
// centred on a single site, or zoomed to fit several.
void MapWidgetHelper::centerOnSelectedDiveSite()
{
	std::vector<struct dive_site *> selDS = m_mapLocationModel->selectedDs();

	if (selDS.empty()) {
		// no selected dives with GPS coordinates
		QMetaObject::invokeMethod(m_map, "deselectMapLocation");
		return;
	}

	// find the most top-left and bottom-right dive sites on the map coordinate system.
	qreal minLat = 0.0, minLon = 0.0, maxLat = 0.0, maxLon = 0.0;
	int count = 0;
	QGeoCoordinate firstCoord;
	for(struct dive_site *dss: selDS) {
		QGeoCoordinate coord = siteCoordinate(dss);
		if (!coord.isValid())
			continue;
		qreal lat = coord.latitude();
		qreal lon = coord.longitude();
		if (++count == 1) {
			firstCoord = coord;
			minLat = maxLat = lat;
			minLon = maxLon = lon;
			continue;
		}
		if (lat < minLat)
			minLat = lat;
		else if (lat > maxLat)
			maxLat = lat;
		if (lon < minLon)
			minLon = lon;
		else if (lon > maxLon)
			maxLon = lon;
	}

	// Pass coordinates to QML, either as a point or as a rectangle.
	// If we didn't find any coordinates, do nothing.
	if (count == 1) {
		// Use the one site that has a location, which need not be selDS[0].
		QMetaObject::invokeMethod(m_map, "centerOnCoordinate", Q_ARG(QVariant, QVariant::fromValue(firstCoord)));
	} else if (count > 1) {
		QGeoCoordinate coordTopLeft(minLat, minLon);
		QGeoCoordinate coordBottomRight(maxLat, maxLon);
		QGeoCoordinate coordCenter(minLat + (maxLat - minLat) * 0.5, minLon + (maxLon - minLon) * 0.5);
		QMetaObject::invokeMethod(m_map, "centerOnRectangle",
					  Q_ARG(QVariant, QVariant::fromValue(coordTopLeft)),
					  Q_ARG(QVariant, QVariant::fromValue(coordBottomRight)),
					  Q_ARG(QVariant, QVariant::fromValue(coordCenter)));
	}
}

void MapWidgetHelper::updateEditMode()
{
#ifndef SUBSURFACE_MOBILE
	// The filter being set to dive site is the signal that we are in dive site edit mode.
	// This is the case when either the dive site edit tab or the dive site list tab are active.
	bool old = m_editMode;
	m_editMode = DiveFilter::instance()->diveSiteMode();
	if (old != m_editMode)
		emit editModeChanged();
#endif
}

void MapWidgetHelper::reloadMapLocations()
{
	updateEditMode();
	m_mapLocationModel->reload(m_map);
}

// Called when a flag is clicked: select the dives at that location (on the
// desktop, all dives within a small circle around it) and report them.
void MapWidgetHelper::selectedLocationChanged(struct dive_site *ds_in)
{
	QList<int> selectedDiveIds;

	if (!ds_in)
		return;
	const MapLocation *location = m_mapLocationModel->getMapLocation(ds_in);
	if (!location)
		return;
	QGeoCoordinate locationCoord = location->coordinate;

	for (auto [idx, dive]: enumerated_range(divelog.dives)) {
		struct dive_site *ds = dive->dive_site;
		QGeoCoordinate dsCoord = siteCoordinate(ds);
		if (!dsCoord.isValid())
			continue;
#ifndef SUBSURFACE_MOBILE
		if (locationCoord.distanceTo(dsCoord) < m_smallCircleRadius)
			selectedDiveIds.append(idx);
	}
#else // the mobile version doesn't support multi-dive selection
		if (ds == location->divesite)
			selectedDiveIds.append(dive->id); // use id here instead of index
	}
	int last; // get latest dive chronologically
	if (!selectedDiveIds.isEmpty()) {
		 last = selectedDiveIds.last();
		 selectedDiveIds.clear();
		 selectedDiveIds.append(last);
	}
#endif
	emit selectedDivesChanged(selectedDiveIds);
}

void MapWidgetHelper::selectVisibleLocations()
{
	QList<int> selectedDiveIds;
	for (auto [idx, dive]: enumerated_range(divelog.dives)) {
		struct dive_site *ds = dive->dive_site;
		if (!ds || ds->has_gps_location())
			continue;
		const qreal latitude = ds->location.lat.udeg * 0.000001;
		const qreal longitude = ds->location.lon.udeg * 0.000001;
		QGeoCoordinate dsCoord(latitude, longitude);
		QPointF point;
		QMetaObject::invokeMethod(m_map, "fromCoordinate", Q_RETURN_ARG(QPointF, point),
		                          Q_ARG(QGeoCoordinate, dsCoord));
		if (!qIsNaN(point.x()))
#ifndef SUBSURFACE_MOBILE // indices on desktop
			selectedDiveIds.append(idx);
	}
#else // use id on mobile instead of index
			selectedDiveIds.append(dive->id);
	}
	int last; // get latest dive chronologically
	if (!selectedDiveIds.isEmpty()) {
		 last = selectedDiveIds.last();
		 selectedDiveIds.clear();
		 selectedDiveIds.append(last);
	}
#endif
	emit selectedDivesChanged(selectedDiveIds);
}

/*
 * Based on a 2D Map widget circle with center "coord" and radius SMALL_CIRCLE_RADIUS_PX,
 * obtain a "small circle" with radius m_smallCircleRadius in meters:
 *     https://en.wikipedia.org/wiki/Circle_of_a_sphere
 *
 * The idea behind this circle is to be able to select multiple nearby dives, when clicking on
 * the map. This code can be in QML, but it is in C++ instead for performance reasons.
 *
 * This can be made faster with an exponential regression [a * exp(b * x)], with a pretty
 * decent R-squared, but it becomes bound to map provider zoom level mappings and the
 * SMALL_CIRCLE_RADIUS_PX value, which makes the code hard to maintain.
 */
void MapWidgetHelper::calculateSmallCircleRadius(QGeoCoordinate coord)
{
	QPointF point;
	QMetaObject::invokeMethod(m_map, "fromCoordinate", Q_RETURN_ARG(QPointF, point),
	                          Q_ARG(QGeoCoordinate, coord));
	QPointF point2(point.x() + SMALL_CIRCLE_RADIUS_PX, point.y());
	QGeoCoordinate coord2;
	QMetaObject::invokeMethod(m_map, "toCoordinate", Q_RETURN_ARG(QGeoCoordinate, coord2),
	                          Q_ARG(QPointF, point2));
	m_smallCircleRadius = coord2.distanceTo(coord);
}

static location_t mk_location(QGeoCoordinate coord)
{
	return create_location(coord.latitude(), coord.longitude());
}

void MapWidgetHelper::copyToClipboardCoordinates(QGeoCoordinate coord, bool formatTraditional)
{
	bool savep = prefs.coordinates_traditional;
	prefs.coordinates_traditional = formatTraditional;
	location_t location = mk_location(coord);
	QApplication::clipboard()->setText(printGPSCoords(&location), QClipboard::Clipboard);

	prefs.coordinates_traditional = savep;
}

void MapWidgetHelper::updateCurrentDiveSiteCoordinatesFromMap(struct dive_site *ds, QGeoCoordinate coord)
{
	MapLocation *loc = m_mapLocationModel->getMapLocation(ds);
	if (loc)
		loc->coordinate = coord;
	location_t location = mk_location(coord);
	emit coordinatesChanged(ds, location);
}

void MapWidgetHelper::diveSiteChanged(struct dive_site *ds, int field)
{
	centerOnDiveSite(ds);
}

bool MapWidgetHelper::editMode() const
{
	return m_editMode;
}

bool MapWidgetHelper::showCentreCrosshair() const
{
#ifdef SUBSURFACE_MOBILE
	return true;
#else
	return false;
#endif
}

QString MapWidgetHelper::pluginObject()
{
	QString lang = getUiLanguage().replace('_', '-');
	QString cacheFolder = QString::fromStdString(system_default_directory() + "/googlemaps").replace("\\", "/");
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	const char *locationImport = "import QtLocation 6.0;";
#else
	const char *locationImport = "import QtLocation 5.3;";
#endif
	return QStringLiteral("import QtQuick 2.0;"
			      "%3"
			      "Plugin {"
			      "    id: mapPlugin;"
			      "    name: 'googlemaps';"
			      "    PluginParameter { name: 'googlemaps.maps.language'; value: '%1' }"
			      "    PluginParameter { name: 'googlemaps.cachefolder'; value: '%2' }"
			      "    Component.onCompleted: {"
			      "        if (availableServiceProviders.indexOf(name) === -1) {"
			      "            console.warn('MapWidget.qml: cannot find a plugin named: ' + name);"
			      "        }"
			      "    }"
			      "}").arg(lang, cacheFolder, QLatin1String(locationImport));
}

// AI-generated (Claude)
// What the map's card shows about the community site with this ref, in view
// or not, as read now; empty if there is none, e.g. as its source was turned
// off. The card follows it, so it never shows what a source used to say.
QVariantMap MapWidgetHelper::communitySite(const QString &ref) const
{
	QVariantMap result;
	const CommunitySiteModel::Site *site = m_communitySiteModel->find(ref, true);
	if (!site)
		return result;
	result["coordinate"] = QVariant::fromValue(site->coordinate);
	result["title"] = site->title;
	result["details"] = site->details;
	result["description"] = site->description;
	result["url"] = site->url;
	result["linkText"] = site->linkText;
	result["colour"] = site->colour;
	result["ref"] = site->ref;
	result["pickable"] = site->pickable;
	result["sourceName"] = site->sourceName;
	return result;
}

// AI-generated (Claude)
// What the map calls one of the user's sites.
static QString shownSiteName(const dive_site &ds)
{
	return ds.name.empty() ? MapWidgetHelper::tr("Dive site without a name") : QString::fromStdString(ds.name);
}

// AI-generated (Claude)
// The name of the user's site linked to the community site ref, or an empty
// string if none is. The map's card says so. If several are linked, it is the
// current dive's site if that is one of them, or else the first.
QString MapWidgetHelper::logbookSiteName(const QString &ref) const
{
	if (isCurrentDiveSite(ref))
		return shownSiteName(*current_dive->dive_site);
	const std::vector<dive_site *> linked = divelog.sites.get_all_by_ref(ref.toStdString());
	return linked.empty() ? QString() : shownSiteName(*linked[0]);
}

// AI-generated (Claude)
// How many of the user's sites are linked to the community site ref.
int MapWidgetHelper::logbookSiteCount(const QString &ref) const
{
	return static_cast<int>(divelog.sites.get_all_by_ref(ref.toStdString()).size());
}

// AI-generated (Claude)
// Whether the current dive's site is linked to ref.
bool MapWidgetHelper::isCurrentDiveSite(const QString &ref) const
{
	return current_dive && current_dive->dive_site && !ref.isEmpty() &&
	       current_dive->dive_site->ref == ref.toStdString();
}

// AI-generated (Claude)
// Whether the map draws the flag of a site of the user's linked to ref. The
// flag then stands for the community site too, so the map leaves out the
// dot. A linked site whose dives are all filtered out has no flag, so its
// dot stays.
bool MapWidgetHelper::hasLinkedFlag(const QString &ref) const
{
	return !ref.isEmpty() && m_flaggedRefs.contains(ref);
}

// AI-generated (Claude)
// How many dives the card's button would change: like other site edits,
// the selected dives that share the current dive's site.
int MapWidgetHelper::selectedDiveCount() const
{
	if (!current_dive)
		return 0;
	int count = 0;
	for (auto &d: divelog.dives) {
		if (d->selected && d->dive_site == current_dive->dive_site)
			++count;
	}
	return count;
}

// AI-generated (Claude)
// A counter for QML bindings about the log; see logRevisionChanged.
int MapWidgetHelper::logRevision() const
{
	return m_logRevision;
}

// AI-generated (Claude)
// The selection, the dives' sites, a site or the flags drawn changed. The
// refs of the flags drawn are worked out once here, not for every dot.
void MapWidgetHelper::bumpLogRevision()
{
	m_flaggedRefs.clear();
	for (const auto &ds: divelog.sites) {
		// A site without a position may have a flag in the map's centre
		// while it is edited; that flag isn't where the site is.
		if (!ds->ref.empty() && has_location(&ds->location) && m_mapLocationModel->getMapLocation(ds.get()))
			m_flaggedRefs.insert(QString::fromStdString(ds->ref));
	}
	++m_logRevision;
	emit logRevisionChanged();
}

// AI-generated (Claude)
// The uuid of a flag's site. The card keeps this and not the pointer, as the
// site can be deleted while the card is shown.
unsigned int MapWidgetHelper::siteUuid(struct dive_site *ds) const
{
	return ds ? ds->uuid : 0;
}

// AI-generated (Claude)
// How near a community site must be for a flag's card to suggest linking to
// it. Sites logged from a boat's or a phone's position are often this far off;
// much further and it is more likely to be another site.
static const unsigned int suggestLinkMetres = 150;

// AI-generated (Claude)
// What the card on a flag shows: the user's sites at the flag's place and the
// community site it is linked to or, if it isn't, one nearby that it could be
// linked to. Empty if the site is gone or there is nothing to choose: one
// site, linked to nothing and near nothing.
QVariantMap MapWidgetHelper::flagCard(unsigned int uuid) const
{
	const dive_site *flagged = uuid ? divelog.sites.get_by_uuid(uuid) : nullptr;
	const QGeoCoordinate coordinate = siteCoordinate(flagged);
	if (!coordinate.isValid())
		return QVariantMap();
	const std::vector<dive_site *> here = divelog.sites.get_all_at_same_place(*flagged);
	const CommunitySiteModel::Site *nearby = flagged->ref.empty() ?
		m_communitySiteModel->nearestPickable(flagged->location, suggestLinkMetres) : nullptr;
	if (here.size() < 2 && flagged->ref.empty() && !nearby)
		return QVariantMap();

	QVariantList sites;
	for (const dive_site *ds: here) {
		QVariantMap site;
		site["uuid"] = ds->uuid;
		site["name"] = shownSiteName(*ds);
		site["dives"] = static_cast<int>(ds->dives.size());
		site["isDiveSite"] = current_dive && current_dive->dive_site == ds;
		sites.push_back(site);
	}
	QVariantMap result;
	result["coordinate"] = QVariant::fromValue(coordinate);
	result["sites"] = sites;
	result["flaggedName"] = shownSiteName(*flagged);
	const QString ref = QString::fromStdString(flagged->ref);
	const CommunitySiteModel::Site *community = ref.isEmpty() ? nullptr : m_communitySiteModel->find(ref);
	// The reference itself if no source has the site, e.g. one turned off.
	result["communityName"] = community ? community->title : ref;
	result["sourceName"] = community ? community->sourceName : QString();
	if (nearby) {
		const location_t there = create_location(nearby->coordinate.latitude(), nearby->coordinate.longitude());
		result["nearbyRef"] = nearby->ref;
		result["nearbyName"] = nearby->title;
		result["nearbyDistance"] = distance_string(static_cast<int>(get_distance(flagged->location, there)));
	}
	return result;
}

// AI-generated (Claude)
// The card's button was clicked; the desktop decides what happens.
void MapWidgetHelper::useCommunitySite(const QString &ref)
{
	emit communitySiteChosen(ref);
}

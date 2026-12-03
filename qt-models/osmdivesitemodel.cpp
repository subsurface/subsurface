// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "osmdivesitemodel.h"
#include "core/errorhelper.h"
#include "core/git-access.h"
#include "core/osmdivedata.h"
#include "core/pref.h"
#include "core/string-format.h"

#include <QDateTime>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QtConcurrent>
#include <cmath>

// The daily extract of OpenStreetMap's dive sites. A trial: if the project
// adopts it, the repository moves to the Subsurface organisation.
static const char *const extractUrl = "https://github.com/notionparallax/osm-dive-data.git";
static const int refreshAfterSecs = 24 * 60 * 60;

// Starts empty: nothing is read or fetched until refresh() is called.
OsmDiveSiteModel::OsmDiveSiteModel(QObject *parent) : QAbstractListModel(parent)
{
	connect(&fetch, &QFutureWatcher<int>::finished, this, &OsmDiveSiteModel::fetchFinished);
}

// Where the local copy of the extract's repository is kept.
std::string OsmDiveSiteModel::localCopy()
{
	return system_default_directory() + "/osm-dive-data";
}

// The proxy to fetch through, following the preferences: a URL, or empty to
// connect directly. False for a SOCKS proxy, which libgit2 can't use; fetching
// directly would go around the proxy the user chose.
static bool fetchProxy(std::string &proxy)
{
	if (prefs.proxy_type == QNetworkProxy::HttpProxy) {
		proxy = getProxyString();
		return true;
	}
	if (prefs.proxy_type == QNetworkProxy::Socks5Proxy)
		return false;
	if (prefs.proxy_type != QNetworkProxy::DefaultProxy)
		return true;
	// "System proxy": ask the system which proxy it uses for the extract.
	QNetworkProxy system = QNetworkProxyFactory::systemProxyForQuery(QNetworkProxyQuery(QUrl(extractUrl))).value(0);
	if (system.type() == QNetworkProxy::Socks5Proxy)
		return false;
	if (system.type() == QNetworkProxy::HttpProxy) {
		QUrl url;
		url.setScheme("http");
		url.setHost(system.hostName());
		url.setPort(system.port());
		url.setUserName(system.user());
		url.setPassword(system.password());
		proxy = url.toString().toStdString();
	}
	return true;
}

// Show the sites from the local copy at once, then fetch in the background
// if there is no copy yet or the last fetch was more than a day ago. At most
// one fetch is tried a day, even if it fails.
void OsmDiveSiteModel::refresh()
{
	std::string dir = localCopy();
	bool loaded = loadFromJson(QByteArray::fromStdString(osm_dive_data_read(dir)));

	// libgit2 rewrites FETCH_HEAD on every fetch, so its age is the time since the last one.
	QDateTime now = QDateTime::currentDateTime();
	QFileInfo lastFetch(QString::fromStdString(dir + "/FETCH_HEAD"));
	if (loaded && lastFetch.exists() && lastFetch.lastModified().secsTo(now) < refreshAfterSecs)
		return;
	// Shared by every model, so a failing fetch isn't retried each time a map opens.
	static QDateTime lastTry;
	if (fetch.isRunning() || (lastTry.isValid() && lastTry.secsTo(now) < refreshAfterSecs))
		return;

	// Read the preferences here, on the GUI thread: they can change while the fetch runs.
	std::string proxy;
	if (!fetchProxy(proxy)) {
		report_info("OSM dive sites: not fetched, as git can't use the SOCKS proxy that is set");
		return;
	}
	lastTry = now;
	fetch.setFuture(QtConcurrent::run([dir, proxy]() { return osm_dive_data_fetch(dir, extractUrl, proxy); }));
}

// Show the sites from a fetch that worked. A failed one is already in the log.
void OsmDiveSiteModel::fetchFinished()
{
	if (fetch.result() != 0)
		return;
	if (!loadFromJson(QByteArray::fromStdString(osm_dive_data_read(localCopy()))))
		report_info("OSM dive sites: the fetched file couldn't be read");
}

// A few words on what a site is, from its OpenStreetMap tags, such as
// "Wreck, 28 m". Empty if the tags don't say.
QString OsmDiveSiteModel::details(const QJsonObject &tags)
{
	QString type = tags.value("scuba_diving:type").toString();
	QString natural = tags.value("natural").toString();
	QStringList parts;
	if (tags.value("historic").toString() == "wreck" || type == "wreck")
		parts << tr("Wreck");
	else if (natural == "cave_entrance" || type == "cave")
		parts << tr("Cave");
	else if (natural == "sinkhole")
		parts << tr("Sinkhole");
	else if (natural == "spring")
		parts << tr("Spring");
	else if (natural == "reef" || type == "reef")
		parts << tr("Reef");
	else if (type == "wall")
		parts << tr("Wall");
	else if (tags.value("scuba_diving:divespot").toString() == "entry")
		parts << tr("Entry point");

	// Depths are tagged as plain metres; anything else ("30-40", "30 m") is left out.
	QString depth = tags.value("scuba_diving:maxdepth").toString();
	if (depth.isEmpty())
		depth = tags.value("scuba_diving:depth").toString();
	bool isNumber = false;
	double metres = depth.toDouble(&isNumber);
	if (isNumber && metres > 0)
		parts << get_depth_string(lrint(metres * 1000), true, false);
	return parts.join(", ");
}

// Read the sites from a GeoJSON FeatureCollection, skipping any feature
// without a usable point. Returns false, changing nothing, for anything that
// isn't a FeatureCollection with a list of features.
bool OsmDiveSiteModel::loadFromJson(const QByteArray &json)
{
	QJsonParseError error;
	QJsonDocument doc = QJsonDocument::fromJson(json, &error);
	if (error.error != QJsonParseError::NoError || doc.object().value("type").toString() != "FeatureCollection" ||
	    !doc.object().value("features").isArray())
		return false;

	std::vector<Site> newSites;
	for (const QJsonValue &value: doc.object().value("features").toArray()) {
		QJsonObject feature = value.toObject();
		QJsonArray position = feature.value("geometry").toObject().value("coordinates").toArray();
		// A point is two numbers; anything else (null, or a line's list of points) is skipped.
		if (position.size() < 2 || !position[0].isDouble() || !position[1].isDouble())
			continue;
		// GeoJSON puts longitude first.
		QGeoCoordinate coordinate(position[1].toDouble(), position[0].toDouble());
		if (!coordinate.isValid())
			continue;
		QJsonObject tags = feature.value("properties").toObject().value("tags").toObject();
		newSites.push_back({ coordinate, tags.value("name").toString(), details(tags), feature.value("id").toString() });
	}

	beginResetModel();
	sites = std::move(newSites);
	endResetModel();
	return true;
}

// A site's position, name, details, or OpenStreetMap page, for the map's QML.
QVariant OsmDiveSiteModel::data(const QModelIndex &index, int role) const
{
	if (!index.isValid() || index.row() < 0 || index.row() >= (int)sites.size())
		return QVariant();
	const Site &site = sites[index.row()];
	switch (role) {
	case RoleCoordinate:
		return QVariant::fromValue(site.coordinate);
	case RoleName:
		return site.name;
	case RoleDetails:
		return site.details;
	case RoleUrl:
		return QString("https://www.openstreetmap.org/") + site.osmId;
	}
	return QVariant();
}

// One row per site.
int OsmDiveSiteModel::rowCount(const QModelIndex &) const
{
	return (int)sites.size();
}

// The names QML uses for the roles.
QHash<int, QByteArray> OsmDiveSiteModel::roleNames() const
{
	return {
		{ RoleCoordinate, "coordinate" },
		{ RoleName, "name" },
		{ RoleDetails, "details" },
		{ RoleUrl, "url" }
	};
}

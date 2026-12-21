// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "qPrefCommunitySites.h"
#include "qPrefPrivate.h"
#include "core/errorhelper.h"

#include <QCoreApplication>
#include <algorithm>

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

static const QString group = QStringLiteral("CommunitySites");

// The extract of OpenStreetMap's dive sites. A trial: if the project adopts
// it, the repository may move, and the default here with it.
static const char *const extractUrl = "https://github.com/notionparallax/osm-dive-data.git";

// Shown by default in trial builds, so people can see the feature is there.
// Before a release this should become false.
static const bool defaultShow = true;
static const bool defaultFetchOnStart = true;
static const int defaultFetchPeriodHours = 24;
static const int longestFetchPeriodHours = 24 * 7; // as the preferences page offers

// The default sources' names, in English as they are saved: the settings are
// read before the translations are loaded. They are translated when shown.
static const char *const osmName = QT_TRANSLATE_NOOP("qPrefCommunitySites", "OpenStreetMap");
static const char *const todoName = QT_TRANSLATE_NOOP("qPrefCommunitySites", "Sites still to map in OpenStreetMap");

bool qPrefCommunitySites::st_show = defaultShow;
bool qPrefCommunitySites::st_fetch_on_start = defaultFetchOnStart;
int qPrefCommunitySites::st_fetch_period_hours = defaultFetchPeriodHours;
std::vector<CommunitySiteSource> qPrefCommunitySites::st_sources = qPrefCommunitySites::default_sources();

// Two sources are the same if every setting matches.
bool CommunitySiteSource::operator==(const CommunitySiteSource &other) const
{
	return name == other.name && url == other.url && branch == other.branch && path == other.path &&
	       colour == other.colour && hints == other.hints && enabled == other.enabled;
}

// The one object, for the signals.
qPrefCommunitySites *qPrefCommunitySites::instance()
{
	static qPrefCommunitySites *self = new qPrefCommunitySites;
	return self;
}

// The OpenStreetMap extract, shown; the sites still to map, not shown.
std::vector<CommunitySiteSource> qPrefCommunitySites::default_sources()
{
	return {
		{ osmName, extractUrl, "data", "sites.geojson", "#1769aa", false, true },
		{ todoName, extractUrl, "todo", "todo.geojson", "#e8710a", true, false }
	};
}

// A source's name in the user's language: the default sources' names are
// translated, others are as the user typed them.
QString qPrefCommunitySites::shown_name(const QString &name)
{
	for (const char *defaultName: { osmName, todoName }) {
		if (name == QLatin1String(defaultName))
			return QCoreApplication::translate("qPrefCommunitySites", defaultName);
	}
	return name;
}

// The name to save for one shown: a default source's translated name is
// saved in English, so it is translated again in any language.
QString qPrefCommunitySites::saved_name(const QString &name)
{
	for (const char *defaultName: { osmName, todoName }) {
		if (name == QCoreApplication::translate("qPrefCommunitySites", defaultName))
			return QLatin1String(defaultName);
	}
	return name;
}

// One JSON object per source, in order.
QString qPrefCommunitySites::toJson(const std::vector<CommunitySiteSource> &sources)
{
	QJsonArray list;
	for (const CommunitySiteSource &source: sources) {
		list.append(QJsonObject {
			{ "name", source.name },
			{ "url", source.url },
			{ "branch", source.branch },
			{ "path", source.path },
			{ "colour", source.colour },
			{ "hints", source.hints },
			{ "enabled", source.enabled }
		});
	}
	return QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
}

// Read the sources back. No text gives the defaults; text that isn't a
// JSON list, e.g. one broken by hand, gives no sources rather than turning
// the defaults back on. Entries that aren't objects are skipped, and a
// source is on unless it says "enabled": false (or "false", as typed by hand).
std::vector<CommunitySiteSource> qPrefCommunitySites::fromJson(const QString &json)
{
	if (json.trimmed().isEmpty())
		return default_sources();
	QJsonDocument doc = QJsonDocument::fromJson(json.toUtf8());
	std::vector<CommunitySiteSource> sources;
	if (!doc.isArray()) {
		report_info("Community dive sites: the sources in the settings can't be read, so none are used");
		return sources;
	}
	for (const QJsonValue &value: doc.array()) {
		if (!value.isObject())
			continue;
		QJsonObject o = value.toObject();
		QJsonValue enabled = o.value("enabled");
		sources.push_back({
			o.value("name").toString(),
			o.value("url").toString(),
			o.value("branch").toString(),
			o.value("path").toString(),
			o.value("colour").toString(),
			o.value("hints").toBool(),
			!((enabled.isBool() && !enabled.toBool()) || enabled.toString() == "false")
		});
	}
	return sources;
}

// Read every setting from disk, or write every setting to it.
void qPrefCommunitySites::loadSync(bool doSync)
{
	QString defaultSources = toJson(default_sources());
	if (doSync) {
		qPrefPrivate::propSetValue(keyFromGroupAndName(group, "show"), st_show, defaultShow);
		qPrefPrivate::propSetValue(keyFromGroupAndName(group, "fetch_on_start"), st_fetch_on_start, defaultFetchOnStart);
		qPrefPrivate::propSetValue(keyFromGroupAndName(group, "fetch_period_hours"), st_fetch_period_hours, defaultFetchPeriodHours);
		qPrefPrivate::propSetValue(keyFromGroupAndName(group, "sources"), toJson(st_sources), defaultSources);
	} else {
		st_show = qPrefPrivate::propValue(keyFromGroupAndName(group, "show"), defaultShow).toBool();
		st_fetch_on_start = qPrefPrivate::propValue(keyFromGroupAndName(group, "fetch_on_start"), defaultFetchOnStart).toBool();
		// A value edited by hand is kept to what the preferences page offers.
		st_fetch_period_hours = std::clamp(qPrefPrivate::propValue(keyFromGroupAndName(group, "fetch_period_hours"), defaultFetchPeriodHours).toInt(),
						   0, longestFetchPeriodHours);
		st_sources = fromJson(qPrefPrivate::propValue(keyFromGroupAndName(group, "sources"), defaultSources).toString());
	}
}

// Each setter saves the value and tells the model, if it changed.
void qPrefCommunitySites::set_show(bool value)
{
	if (value == st_show)
		return;
	st_show = value;
	qPrefPrivate::propSetValue(keyFromGroupAndName(group, "show"), st_show, defaultShow);
	emit instance()->showChanged(value);
}

// See set_show().
void qPrefCommunitySites::set_fetch_on_start(bool value)
{
	if (value == st_fetch_on_start)
		return;
	st_fetch_on_start = value;
	qPrefPrivate::propSetValue(keyFromGroupAndName(group, "fetch_on_start"), st_fetch_on_start, defaultFetchOnStart);
	emit instance()->fetch_on_startChanged(value);
}

// See set_show(); kept to 0 to 168 hours.
void qPrefCommunitySites::set_fetch_period_hours(int value)
{
	value = std::clamp(value, 0, longestFetchPeriodHours);
	if (value == st_fetch_period_hours)
		return;
	st_fetch_period_hours = value;
	qPrefPrivate::propSetValue(keyFromGroupAndName(group, "fetch_period_hours"), st_fetch_period_hours, defaultFetchPeriodHours);
	emit instance()->fetch_period_hoursChanged(value);
}

// AI-generated (Claude)
// Hidden first, and shown again last, so that each setting on the way
// doesn't start a fetch of its own.
void qPrefCommunitySites::reset()
{
	set_show(false);
	set_sources(default_sources());
	set_fetch_on_start(defaultFetchOnStart);
	set_fetch_period_hours(defaultFetchPeriodHours);
	set_show(defaultShow);
}

// See set_show().
void qPrefCommunitySites::set_sources(const std::vector<CommunitySiteSource> &value)
{
	if (value == st_sources)
		return;
	st_sources = value;
	qPrefPrivate::propSetValue(keyFromGroupAndName(group, "sources"), toJson(st_sources), toJson(default_sources()));
	emit instance()->sourcesChanged();
}

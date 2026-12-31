// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "communitysitemodel.h"
#include "core/communitysites.h"
#include "core/dive.h"
#include "core/divesite.h"
#include "core/errorhelper.h"
#include "core/git-access.h"
#include "core/pref.h"
#include "core/settings/qPrefUnit.h"
#include "core/string-format.h"

#include <QColor>
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkProxy>
#include <QSet>
#include <QUrlQuery>
#include <algorithm>
#include <cmath>
#include <set>
#include <thread>
#include <unordered_set>

// The page where divers add a dive site to OpenStreetMap.
static const char *const divespotUrl = "https://notionparallax.github.io/osm-divespot/";
static const char *const defaultSiteColour = "#1769aa";
static const char *const defaultHintColour = "#e8710a";
// How often to look for a source that is due, and how long to wait before
// trying a source again; see retryWaitSecs() for one that keeps failing.
static const int checkEveryMs = 30 * 60 * 1000;
static const int retryAfterSecs = 60 * 60;
static const double maxSiteDepthMetres = 11000; // the Challenger Deep is about 10,935 m
static const int maxHostChars = 40; // of a page's host on a card
static const qint64 maxLocalCopyBytes = 1024LL * 1024 * 1024; // four times what one fetch may bring
static const int longestRetrySecs = 24 * 60 * 60; // when there is no fetch period
// A fetch still running after twice its own time limit has stopped
// answering: see startFetch().
static const int abandonAfterSecs = 10 * 60;
// What a file can make the map show, so that a broken or hostile one can't
// cover it: names and credits are cut, and no more than this many dots are
// drawn at once, however many sites are in view.
static const int maxNameChars = 200;
static const int maxDescriptionChars = 300;
static const int maxAttributionChars = 300;
static const size_t maxRows = 3000;

// The page where divers add a dive site to OpenStreetMap.
QString CommunitySiteModel::divespotAddress()
{
	return QString(divespotUrl);
}

// What the community site could give the user's site linked to it. Positions
// are compared as the log stores them, to a millionth of a degree, so a site
// that took the community site's position doesn't differ from it.
CommunitySiteModel::Difference CommunitySiteModel::difference(const dive_site &ds, const Site &site)
{
	Difference result;
	const std::string name = site.name.trimmed().toStdString();
	result.name = !name.empty() && name != ds.name;
	if (site.coordinate.isValid()) {
		result.location = create_location(site.coordinate.latitude(), site.coordinate.longitude());
		result.position = !ds.has_gps_location() || result.location != ds.location;
		if (result.position && ds.has_gps_location())
			result.metres = get_distance(ds.location, result.location);
	}
	return result;
}

// The values for the page about one of the user's sites. Depth is in plain
// metres, as OpenStreetMap tags it, whatever units the user has chosen.
std::vector<CommunitySiteModel::DivespotField> CommunitySiteModel::divespotFields(const dive_site &ds)
{
	std::vector<DivespotField> fields;
	if (!ds.name.empty())
		fields.push_back({ "name", QString::fromStdString(ds.name) });
	if (ds.has_gps_location()) {
		fields.push_back({ "lat", QString::number(ds.location.lat.udeg / 1000000.0, 'f', 6) });
		fields.push_back({ "lon", QString::number(ds.location.lon.udeg / 1000000.0, 'f', 6) });
	}
	int deepest = 0;
	timestamp_t last = 0;
	for (const dive *d: ds.dives) {
		deepest = std::max(deepest, d->maxdepth.mm);
		last = std::max(last, d->when);
	}
	if (deepest > 0)
		fields.push_back({ "maxdepth", QString::number(deepest / 1000.0, 'f', 1) });
	// Dive times are local times stored as if they were UTC.
	if (last > 0)
		fields.push_back({ "date", QDateTime::fromSecsSinceEpoch(last, Qt::UTC).toString("yyyy-MM-dd") });
	return fields;
}

// The page's address, with the values in its query.
QUrl CommunitySiteModel::divespotLink(const std::vector<DivespotField> &fields)
{
	QUrl url(divespotUrl);
	QUrlQuery query;
	// QUrlQuery takes encoded text: a name such as "A%20B" must stay as it is.
	for (const DivespotField &field: fields)
		query.addQueryItem(QString::fromLatin1(QUrl::toPercentEncoding(field.key)),
				   QString::fromLatin1(QUrl::toPercentEncoding(field.value)));
	url.setQuery(query);
	return url;
}

// The model the maps share. It follows the preferences: a change to the
// sources, or to whether sites are shown, reloads and fetches what is needed.
CommunitySiteModel *CommunitySiteModel::instance()
{
	static CommunitySiteModel *self = nullptr;
	if (!self) {
		self = new CommunitySiteModel;
		qPrefCommunitySites *prefs = qPrefCommunitySites::instance();
		connect(prefs, &qPrefCommunitySites::showChanged, self, &CommunitySiteModel::refresh);
		connect(prefs, &qPrefCommunitySites::sourcesChanged, self, &CommunitySiteModel::refresh);
		// A new period changes only what is due, not what is shown.
		connect(prefs, &qPrefCommunitySites::fetch_period_hoursChanged, self, &CommunitySiteModel::fetchDueSoon);
		// The cards give depths in the user's units.
		connect(qPrefUnits::instance(), &qPrefUnits::lengthChanged, self, &CommunitySiteModel::reload);
		connect(&self->periodic, &QTimer::timeout, self, [] { self->startFetch(self->dueSources()); });
		self->periodic.start(checkEveryMs);
	}
	return self;
}

// Starts empty: nothing is read or fetched until refresh() is called.
CommunitySiteModel::CommunitySiteModel(QObject *parent) : QAbstractListModel(parent)
{
	dueTimer.setSingleShot(true);
	connect(&dueTimer, &QTimer::timeout, this, [this] { startFetch(dueSources()); });
	connect(&abandonTimer, &QTimer::timeout, this, &CommunitySiteModel::abandonStalled);
}

// Where the local copy of a source is kept, named from a hash of where it
// comes from. Each source's file gets its own copy, even beside another on
// the same branch: a fetch for one moves the branch, and with it the other's
// last good file.
std::string CommunitySiteModel::localCopy(const CommunitySiteSource &source)
{
	QByteArray key = (source.url + "\n" + source.branch + "\n" + source.path).toUtf8();
	QByteArray hash = QCryptographicHash::hash(key, QCryptographicHash::Sha1).toHex().left(16);
	return system_default_directory() + "/community-sites/" + hash.toStdString();
}

// A source's own file in its local copy, for what is kept about each source.
std::string CommunitySiteModel::sourceKey(const CommunitySiteSource &source)
{
	return localCopy(source) + "\n" + source.path.toStdString();
}

// libgit2 rewrites FETCH_HEAD on every fetch, so its age is the time since the last one.
QDateTime CommunitySiteModel::lastFetched(const CommunitySiteSource &source)
{
	QFileInfo fetchHead(QString::fromStdString(localCopy(source) + "/FETCH_HEAD"));
	return fetchHead.exists() ? fetchHead.lastModified() : QDateTime();
}

// libgit2's message from the source's last fetch, if that failed.
QString CommunitySiteModel::lastError(const CommunitySiteSource &source) const
{
	auto it = errors.find(sourceKey(source));
	return it == errors.end() ? QString() : QString::fromStdString(it->second);
}

// Whether a fetch is running, for the preferences page.
bool CommunitySiteModel::fetching() const
{
	return !running.empty();
}

// The credit for the sites shown, for the map's corner.
QString CommunitySiteModel::attribution() const
{
	return attributionText;
}

// The proxy to fetch url through, following the preferences: a URL, or empty
// to connect directly. False for a SOCKS proxy, which libgit2 can't use;
// fetching directly would go around the proxy the user chose.
static bool fetchProxy(const QString &url, std::string &proxy)
{
	if (prefs.proxy_type == QNetworkProxy::HttpProxy) {
		proxy = getProxyString();
		return true;
	}
	if (prefs.proxy_type == QNetworkProxy::Socks5Proxy)
		return false;
	if (prefs.proxy_type != QNetworkProxy::DefaultProxy)
		return true;
	// "System proxy": ask the system which proxy it uses for this source.
	QNetworkProxy system = QNetworkProxyFactory::systemProxyForQuery(QNetworkProxyQuery(QUrl(url))).value(0);
	if (system.type() == QNetworkProxy::Socks5Proxy)
		return false;
	if (system.type() == QNetworkProxy::HttpProxy) {
		QUrl proxyUrl;
		proxyUrl.setScheme("http");
		proxyUrl.setHost(system.hostName());
		proxyUrl.setPort(system.port());
		proxyUrl.setUserName(system.user());
		proxyUrl.setPassword(system.password());
		proxy = proxyUrl.toString().toStdString();
	}
	return true;
}

// Show the sites from the local copies at once, then fetch the sources that
// are due in the background.
void CommunitySiteModel::refresh()
{
	reload();
	fetchDueSoon();
}

// Fetch what is due once the current event is done. Saving the preferences
// changes several settings, on several pages, one after another: the fetch
// then starts once, with all of them, the network's proxy included.
void CommunitySiteModel::fetchDueSoon()
{
	dueTimer.start(0);
}

// See the header: an hour, doubling, up to the period or a day.
int CommunitySiteModel::retryWaitSecs(int failures, int periodSecs)
{
	int longest = std::max(periodSecs > 0 ? periodSecs : longestRetrySecs, retryAfterSecs);
	int wait = retryAfterSecs;
	for (int i = 1; i < failures && wait < longest; ++i)
		wait *= 2;
	return std::min(wait, longest);
}

// The sources to fetch now: when sites are shown, each source that is turned
// on and has never been fetched, whose file isn't in its local copy, whose
// last fetch failed or is older than the preferences allow, or all of them once when
// Subsurface starts if the preferences say so. A source tried in the last
// hour waits, and one that keeps failing waits longer each time. With no
// fetch period, only a source never fetched is fetched without being asked.
std::vector<CommunitySiteSource> CommunitySiteModel::dueSources()
{
	std::vector<CommunitySiteSource> due;
	if (!qPrefCommunitySites::show())
		return due;
	bool onStart = !startFetchDone && qPrefCommunitySites::fetch_on_start();
	startFetchDone = true;
	int periodSecs = qPrefCommunitySites::fetch_period_hours() * 60 * 60;
	QDateTime now = QDateTime::currentDateTime();
	for (const CommunitySiteSource &source: qPrefCommunitySites::sources()) {
		if (!source.enabled || source.url.isEmpty())
			continue;
		QDateTime last = lastFetched(source);
		if (periodSecs == 0 && !onStart && last.isValid())
			continue;
		bool stale = periodSecs > 0 && last.secsTo(now) >= periodSecs;
		// A file new to a branch fetched for another source isn't there yet.
		bool missing = last.isValid() &&
			       !community_sites_has(localCopy(source), source.branch.toStdString(), source.path.toStdString());
		// A fetch that failed still leaves a fresh FETCH_HEAD: try again
		// before the period is up, waiting longer after each failure.
		std::string key = sourceKey(source);
		bool failed = errors.count(key) > 0;
		if (last.isValid() && !stale && !onStart && !missing && !failed)
			continue;
		auto failedTimes = failures.find(key);
		int wait = retryWaitSecs(failedTimes == failures.end() ? 0 : failedTimes->second, periodSecs);
		auto tried = lastTries.find(key);
		if (tried != lastTries.end() && tried->second.secsTo(now) < wait)
			continue;
		due.push_back(source);
	}
	return due;
}

// Fetch every source that is turned on, whatever its age. Asking starts
// the waits after failures again from an hour.
void CommunitySiteModel::fetchNow()
{
	failures.clear();
	std::vector<CommunitySiteSource> all;
	for (const CommunitySiteSource &source: qPrefCommunitySites::sources()) {
		if (source.enabled && !source.url.isEmpty())
			all.push_back(source);
	}
	startFetch(all);
}

// A local copy keeps every object it was sent, including those of files
// that failed the checks or of history a source rewrote, and git has no
// clean-up here. A copy that has grown past what a few fetches could
// bring is deleted, so the next fetch starts it again from scratch.
static void startAgainIfTooLarge(const std::string &localdir)
{
	const QString dir = QString::fromStdString(localdir);
	qint64 total = 0;
	QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::NoSymLinks, QDirIterator::Subdirectories);
	while (it.hasNext()) {
		it.next();
		total += it.fileInfo().size();
		if (total > maxLocalCopyBytes) {
			report_info("Community dive sites: %s is too large, fetching it again", qPrintable(dir));
			QDir(dir).removeRecursively();
			return;
		}
	}
}

// AI-generated (Claude)
// Fetch each source on a thread of its own, off the GUI thread. A source
// already being fetched isn't fetched again, nor is one whose fetch was given
// up on but is still going, as both would write the same local copy. Nothing
// is fetched while community sites are hidden.
//
// Nothing waits for these threads, as a server that stops answering can hold
// one for ever: quitting doesn't wait for them, and abandonStalled() gives up
// on a fetch that has run for abandonAfterSecs. Only the shared model fetches,
// and it lives as long as Subsurface does.
void CommunitySiteModel::startFetch(const std::vector<CommunitySiteSource> &sources)
{
	QDateTime now = QDateTime::currentDateTime();
	if (sources.empty() || !qPrefCommunitySites::show())
		return;
	bool changed = false;
	for (const CommunitySiteSource &source: sources) {
		std::string key = sourceKey(source);
		if (unfinished.count(key))
			continue;
		lastTries[key] = now;
		changed = true;
		// Read the preferences here, on the GUI thread: they can change while the fetch runs.
		std::string proxy;
		if (!fetchProxy(source.url, proxy)) {
			errors[key] = tr("Git can't use the SOCKS proxy set in the network preferences").toStdString();
			++failures[key];
			continue;
		}
		running[key] = now;
		unfinished.insert(key);
		std::thread([this, key, dir = localCopy(source), url = source.url.toStdString(), branch = source.branch.toStdString(),
			     path = source.path.toStdString(), proxy]() {
			startAgainIfTooLarge(dir);
			FetchResult result { key, 0, std::string() };
			result.error = community_sites_fetch(dir, url, branch, path, proxy, &result.message);
			QMetaObject::invokeMethod(this, [this, result]() { fetchFinished(result); }, Qt::QueuedConnection);
		}).detach();
	}
	if (!running.empty() && !abandonTimer.isActive())
		abandonTimer.start(60 * 1000);
	if (changed)
		emit fetchingChanged(); // also so the preferences page shows a proxy error
}

// A source's fetch ended: note how, and show what it brought, unless it was
// given up on.
void CommunitySiteModel::fetchFinished(const FetchResult &result)
{
	unfinished.erase(result.key);
	if (!running.erase(result.key))
		return;
	if (result.error) {
		errors[result.key] = result.message;
		++failures[result.key];
	} else {
		errors.erase(result.key);
		failures.erase(result.key);
	}
	if (running.empty())
		abandonTimer.stop();
	reload();
	emit fetchingChanged();
}

// AI-generated (Claude)
// Checked every minute while fetches run: one that has run for
// abandonAfterSecs counts as failed, and its result, if it ever comes, is
// ignored. The other sources' fetches go on.
void CommunitySiteModel::abandonStalled()
{
	QDateTime now = QDateTime::currentDateTime();
	bool changed = false;
	for (auto it = running.begin(); it != running.end();) {
		if (it->second.secsTo(now) < abandonAfterSecs) {
			++it;
			continue;
		}
		errors[it->first] = tr("the source stopped answering").toStdString();
		++failures[it->first];
		it = running.erase(it);
		changed = true;
	}
	if (running.empty())
		abandonTimer.stop();
	if (changed)
		emit fetchingChanged();
}

// A source goes by the name the user gave it, or else by the one its file
// gives itself.
static QString displayName(const CommunitySiteSource &source, const QString &fromFile)
{
	return source.name.trimmed().isEmpty() ? fromFile : qPrefCommunitySites::shown_name(source.name);
}

// text, cut to at most most characters. A character made of two, such as an
// emoji, is kept or left out whole.
static QString shortened(const QString &text, int most)
{
	if (text.size() <= most)
		return text;
	int kept = text[most - 2].isHighSurrogate() ? most - 2 : most - 1;
	return text.left(kept) + QStringLiteral("…");
}

// Whether a feature's id can be part of a link: one with white space or
// control characters in it wouldn't come back the same from a saved log.
static bool usableId(const QString &id)
{
	if (id.isEmpty() || id.size() > community_id_max)
		return false;
	return std::none_of(id.begin(), id.end(), [](QChar c) { return c.isSpace() || c.category() == QChar::Other_Control; });
}

// Read every source that is turned on from its local copy, or show nothing
// if the preferences say so.
void CommunitySiteModel::reload()
{
	std::vector<Site> newSites;
	QStringList credits;
	shortNames.clear();
	shortNamesTaken.clear();
	shortNamesWaiting.clear();
	namesFromFiles.clear();
	std::map<QString, QString> owners; // short name to the source that has it
	std::set<std::string> keys; // of the sources read so far
	// The first source of sites above this one that couldn't be read, if any:
	// its short name isn't known, so no source below it can claim one.
	QString unread;
	if (qPrefCommunitySites::show()) {
		for (const CommunitySiteSource &source: qPrefCommunitySites::sources()) {
			if (!source.enabled || source.url.trimmed().isEmpty())
				continue;
			std::string key = sourceKey(source);
			// The same source listed twice is read once, as the first.
			if (!keys.insert(key).second)
				continue;
			std::string text = community_sites_read(localCopy(source), source.branch.toStdString(), source.path.toStdString());
			Parsed parsed;
			if (!text.empty() && parse(QByteArray::fromStdString(text), source, parsed)) {
				lastGood[key] = text;
			} else {
				// A broken or missing file doesn't take away the sites read
				// before it. The text is kept rather than the sites, so a new
				// name or colour for the source still applies. It is kept only
				// in memory: after a restart a broken file shows no sites from
				// that source until a fetch brings a good one.
				auto it = lastGood.find(key);
				if (!text.empty())
					report_info("Community dive sites: %s couldn't be read", qPrintable(source.name));
				if (it == lastGood.end() || !parse(QByteArray::fromStdString(it->second), source, parsed)) {
					if (!source.hints && unread.isEmpty())
						unread = displayName(source, source.url);
					continue;
				}
			}
			// Two sources with one short name would give one link to two
			// sites: the first in the list keeps it, and the other's sites
			// can't be linked. Hints are never linked, so they don't count.
			// While a source above couldn't be read, its short name isn't
			// known, so none is given out: a source further down mustn't take
			// one from it, e.g. "osm" while OpenStreetMap hasn't been fetched.
			shortNames[key] = parsed.shortName;
			namesFromFiles[key] = parsed.name;
			if (!source.hints && !parsed.shortName.isEmpty()) {
				std::optional<QString> takenBy;
				if (unread.isEmpty())
					takenBy = claimShortName(owners, parsed.shortName, displayName(source, parsed.name));
				else
					shortNamesWaiting[key] = unread;
				if (takenBy) {
					// The other source may have no name.
					//: Stands for a community site source with no name, in "%1 already has the short name".
					shortNamesTaken[key] = !takenBy->isEmpty() ? *takenBy : tr("another source");
				}
				if (takenBy || !unread.isEmpty()) {
					for (Site &site: parsed.sites) {
						site.ref.clear();
						site.pickable = false;
					}
				}
			}
			newSites.insert(newSites.end(), parsed.sites.begin(), parsed.sites.end());
			if (!parsed.sites.empty() && !parsed.attribution.isEmpty() && !credits.contains(parsed.attribution))
				credits << parsed.attribution;
		}
		// Files of sources since removed or changed aren't needed again.
		for (auto it = lastGood.begin(); it != lastGood.end();)
			it = keys.count(it->first) ? std::next(it) : lastGood.erase(it);
	}
	setSites(std::move(newSites));
	QString newAttribution = credits.join(" · ");
	if (newAttribution != attributionText) {
		attributionText = newAttribution;
		emit attributionChanged();
	}
}

// AI-generated (Claude)
// The value of scuba_diving:divespot, such as "yes", as the wiki spells it: a
// mapper may have typed "Yes".
static QString divespotValue(const QJsonObject &tags)
{
	return tags.value("scuba_diving:divespot").toString().trimmed().toLower();
}

// AI-generated (Claude)
// What a place is, from scuba_diving:divespot: a way into the water, which
// older edits call "entry", a thing to see on a dive or, if it doesn't say,
// a dive site.
CommunitySiteModel::Kind CommunitySiteModel::kindFromTags(const QJsonObject &tags)
{
	QString divespot = divespotValue(tags);
	if (divespot == "entry" || divespot == "access_point")
		return KindEntryPoint;
	return divespot == "attraction" ? KindAttraction : KindSite;
}

// AI-generated (Claude)
// What the mappers wrote about a place, such as "Must be CDAA certified".
QString CommunitySiteModel::descriptionFromTags(const QJsonObject &tags)
{
	QString description = tags.value("description").toString().trimmed();
	return description.isEmpty() ? tags.value("description:en").toString().trimmed() : description;
}

// AI-generated (Claude)
// What to call a site without a name, from its OpenStreetMap-style tags: its
// English name; or a name that an edit put in scuba_diving:divespot, where a
// word such as "yes" belongs. A thing to see on a dive often has no name, only
// a description and perhaps a number, as the markers of an underwater trail
// do: then it is called by those. Empty if the tags have none of these.
QString CommunitySiteModel::nameFromOtherTags(const QJsonObject &tags)
{
	QString english = tags.value("name:en").toString().trimmed();
	if (!english.isEmpty())
		return english;

	// The tag's real values are lower case words, such as "yes" or
	// "water_tube", so anything else with a letter in it is a name, unless
	// it is a value typed with a capital.
	static const QStringList values { "yes", "no", "entry", "access_point", "attraction" };
	QString divespot = tags.value("scuba_diving:divespot").toString().trimmed();
	bool hasLetter = std::any_of(divespot.begin(), divespot.end(), [](QChar c) { return c.isLetter(); });
	bool isValue = std::all_of(divespot.begin(), divespot.end(),
				   [](QChar c) { return (c >= 'a' && c <= 'z') || c == '_' || c == ';'; });
	if (hasLetter && !isValue && !divespot.contains('_') && !values.contains(divespotValue(tags)))
		return divespot;

	if (kindFromTags(tags) != KindAttraction)
		return QString();
	QString description = descriptionFromTags(tags);
	QString number = tags.value("ref").toString().trimmed();
	if (number.isEmpty())
		return description;
	if (description.isEmpty())
		return tr("Attraction %1").arg(number);
	//: A numbered thing to see on a dive, e.g. "Numbered drum on the underwater trail (25)".
	return tr("%1 (%2)").arg(description, number);
}

// AI-generated (Claude)
// The heading for a site with nothing to call it by.
QString CommunitySiteModel::titleWithoutName(const QJsonObject &tags)
{
	switch (kindFromTags(tags)) {
	case KindAttraction:
		return tr("Attraction without a name");
	case KindEntryPoint:
		return tr("Entry point without a name");
	default:
		return tr("Dive site without a name");
	}
}

// A few words on what a site is, from its OpenStreetMap-style tags, such as
// "Wreck, 28 m". Empty if the tags don't say.
QString CommunitySiteModel::details(const QJsonObject &tags)
{
	QString type = tags.value("scuba_diving:type").toString();
	QString natural = tags.value("natural").toString();
	Kind kind = kindFromTags(tags);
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
	else if (kind == KindEntryPoint)
		parts << tr("Entry point");
	else if (kind == KindAttraction)
		parts << tr("Attraction");

	// Depths are tagged as plain metres; anything else ("30-40", "30 m"), and
	// anything deeper than the deepest sea, is left out.
	QString depth = tags.value("scuba_diving:maxdepth").toString();
	if (depth.isEmpty())
		depth = tags.value("scuba_diving:depth").toString();
	bool isNumber = false;
	double metres = depth.toDouble(&isNumber);
	if (isNumber && metres > 0 && metres <= maxSiteDepthMetres)
		parts << get_depth_string(lrint(metres * 1000), true, false);
	return parts.join(", ");
}

// Read the sites from a GeoJSON FeatureCollection, skipping any feature
// without a usable point. Returns false for anything that isn't a
// FeatureCollection with a list of features.
//
// A site's link in a dive log is the file's short name, its "source" (such
// as "osm"), and the feature's id, e.g. "osm:node/429831145". The short name
// comes from the file, never from the preferences, so every copy of a log
// reads its links the same way. The OpenStreetMap extract names no source,
// so a file credited to OpenStreetMap counts as "osm". A file without a
// short name is shown, but its sites have no links, so can't be a dive's.
bool CommunitySiteModel::parse(const QByteArray &json, const CommunitySiteSource &source, Parsed &out)
{
	QJsonParseError error;
	QJsonDocument doc = QJsonDocument::fromJson(json, &error);
	QJsonObject root = doc.object();
	if (error.error != QJsonParseError::NoError || root.value("type").toString() != "FeatureCollection" ||
	    !root.value("features").isArray())
		return false;

	QString attribution = root.value("attribution").toString().trimmed();
	out.attribution = shortened(attribution, maxAttributionChars);
	QString given = root.value("source").toString().trimmed();
	QString prefix = given;
	if (prefix.size() > community_short_name_max || !community_short_name_valid(prefix.toStdString()))
		prefix.clear(); // e.g. "Top secret": counts as none
	// Only a file that names no source is taken as OpenStreetMap from its
	// attribution; one whose name was refused makes no links at all.
	bool osm = given.isEmpty() ? attribution.contains("OpenStreetMap") : prefix == "osm";
	if (given.isEmpty() && osm)
		prefix = "osm";
	out.shortName = prefix;
	out.name = shortened(root.value("name").toString().trimmed(), maxNameChars);
	QString sourceName = displayName(source, out.name);
	// A colour typed into the settings by hand may be none, or "#fff".
	QColor chosen(source.colour);
	QString colour = chosen.isValid() ? chosen.name() :
			 source.hints ? QString(defaultHintColour) : QString(defaultSiteColour);

	out.sites.clear();
	for (const QJsonValue &value: root.value("features").toArray()) {
		QJsonObject feature = value.toObject();
		QJsonArray position = feature.value("geometry").toObject().value("coordinates").toArray();
		// A point is two numbers; anything else (null, or a line's list of points) is skipped.
		if (position.size() < 2 || !position[0].isDouble() || !position[1].isDouble())
			continue;
		// GeoJSON puts longitude first.
		QGeoCoordinate coordinate(position[1].toDouble(), position[0].toDouble());
		if (!coordinate.isValid())
			continue;
		QJsonObject properties = feature.value("properties").toObject();
		QJsonObject tags = properties.value("tags").toObject();
		// GeoJSON allows a number as an id, too. JSON numbers are read as
		// doubles, which are exact only below 2^53, so a larger or
		// fractional number may already have changed and isn't used.
		QJsonValue idValue = feature.value("id");
		QString id;
		if (idValue.isDouble()) {
			double number = idValue.toDouble();
			if (number == std::floor(number) && std::fabs(number) < 9007199254740992.0)
				id = QString::number((qint64)number);
		} else {
			id = idValue.toString();
		}
		// An id with white space or control characters in it wouldn't come
		// back the same from a saved log, so makes no link. An OpenStreetMap
		// link must name an OpenStreetMap object, as "node/123": a file
		// credited to OpenStreetMap may have other ids.
		if (!usableId(id) || (osm && community_ref_osm_url(("osm:" + id).toStdString()).empty()))
			id.clear();

		Site site;
		site.coordinate = coordinate;
		// AI-generated (Claude): a file may name its sites beside the tags.
		QString name = tags.value("name").toString().trimmed();
		if (name.isEmpty())
			name = properties.value("name").toString().trimmed();
		// A hint's name is offered to OpenStreetMap, so is never made up.
		if (name.isEmpty() && !source.hints)
			name = nameFromOtherTags(tags);
		site.name = shortened(name, maxNameChars);
		site.title = site.name.isEmpty() ? titleWithoutName(tags) : site.name;
		site.colour = colour;
		site.sourceName = sourceName;
		site.ref = id.isEmpty() || prefix.isEmpty() ? QString() : prefix + ":" + id;
		// AI-generated (Claude): only a link that reads back the same from a
		// saved log, e.g. not "OSM:node/1", which reads back as "osm:node/1".
		if (!site.ref.isEmpty() && QString::fromStdString(community_ref_from_text(site.ref.toStdString())) != site.ref)
			site.ref.clear();
		site.hint = source.hints;
		site.kind = site.hint ? KindSite : kindFromTags(tags);
		// AI-generated (Claude): an attraction may be called by its
		// description already, see nameFromOtherTags().
		QString description = descriptionFromTags(tags);
		if (!site.hint && !site.name.startsWith(description))
			site.description = shortened(description, maxDescriptionChars);
		if (site.hint) {
			// Somewhere a diver could add to OpenStreetMap: link to the page
			// that does that, with the pin and name filled in.
			site.details = tr("Not in OpenStreetMap yet");
			std::vector<DivespotField> fields {
				{ "lat", QString::number(coordinate.latitude(), 'f', 6) },
				{ "lon", QString::number(coordinate.longitude(), 'f', 6) }
			};
			if (!site.name.isEmpty())
				fields.push_back({ "name", site.name });
			site.url = divespotLink(fields).toString(QUrl::FullyEncoded);
			site.linkText = tr("Map this site in OpenStreetMap");
			site.pickable = false;
		} else {
			site.details = details(tags);
			if (osm && !id.isEmpty()) {
				site.url = QString("https://www.openstreetmap.org/") + id;
				site.linkText = tr("Open in OpenStreetMap");
			} else {
				// Only a web page, never a local file or another program's
				// link, and the card says where it goes.
				QUrl url(properties.value("url").toString(), QUrl::StrictMode);
				if (url.isValid() && !url.host().isEmpty() &&
				    (url.scheme() == "https" || url.scheme() == "http")) {
					site.url = url.toString(QUrl::FullyEncoded);
					// A long host is cut at the start, so the card stays a
					// sensible width and still shows whose site it is: the
					// end of a host, "example.org", is the part that says so.
					QString host = url.host();
					if (host.size() > maxHostChars)
						host = QStringLiteral("…") + host.right(maxHostChars - 1);
					//: A link on a community site's card, e.g. "Open on example.org".
					site.linkText = tr("Open on %1").arg(host);
				}
			}
			// Only a dive site itself, not its way in or a thing to see
			// there, is what a diver writes in a log's site field.
			// A dive's site keeps the link, so a site without one can't be picked.
			site.pickable = !site.ref.isEmpty() && divespotValue(tags) == "yes";
		}
		out.sites.push_back(site);
	}
	return true;
}

// See the header: the first claim wins.
std::optional<QString> CommunitySiteModel::claimShortName(std::map<QString, QString> &owners, const QString &shortName, const QString &sourceName)
{
	auto [it, claimed] = owners.emplace(shortName, sourceName);
	if (claimed)
		return std::nullopt;
	return it->second;
}

// The short name a source's file gave, as last read.
std::optional<QString> CommunitySiteModel::shortName(const CommunitySiteSource &source) const
{
	auto it = shortNames.find(sourceKey(source));
	if (it == shortNames.end())
		return std::nullopt;
	return it->second;
}

// The name a source's file gave, as last read.
QString CommunitySiteModel::nameFromFile(const CommunitySiteSource &source) const
{
	auto it = namesFromFiles.find(sourceKey(source));
	return it == namesFromFiles.end() ? QString() : it->second;
}

// The source that has this source's short name, as last read.
QString CommunitySiteModel::shortNameTakenBy(const CommunitySiteSource &source) const
{
	auto it = shortNamesTaken.find(sourceKey(source));
	return it == shortNamesTaken.end() ? QString() : it->second;
}

// The source above this one that couldn't be read, as last read.
QString CommunitySiteModel::shortNameWaitingFor(const CommunitySiteSource &source) const
{
	auto it = shortNamesWaiting.find(sourceKey(source));
	return it == shortNamesWaiting.end() ? QString() : it->second;
}

// See the header.
int CommunitySiteModel::sitesRevision() const
{
	return sitesCount;
}

// See the header.
int CommunitySiteModel::rowsRevision() const
{
	return rowsCount;
}

// Replace every site, and show those in view.
void CommunitySiteModel::setSites(std::vector<Site> newSites)
{
	// A ref names one site: if a source has it twice, keep the first, so
	// every lookup finds the same one. A site beats a hint with its ref,
	// wherever the hint is in the list, as only a site can be a dive's.
	QSet<QString> siteRefs, seen;
	for (const Site &site: newSites) {
		if (!site.hint && !site.ref.isEmpty())
			siteRefs.insert(site.ref);
	}
	newSites.erase(std::remove_if(newSites.begin(), newSites.end(), [&siteRefs, &seen](const Site &site) {
			       if (site.ref.isEmpty())
				       return false;
			       if ((site.hint && siteRefs.contains(site.ref)) || seen.contains(site.ref))
				       return true;
			       seen.insert(site.ref);
			       return false;
		       }), newSites.end());
	beginResetModel();
	sites = std::move(newSites);
	rows = rowsInView();
	endResetModel();
	++sitesCount;
	++rowsCount;
	emit sitesChanged();
	emit rowsChanged();
}

// The map moved: show the sites in its new view.
void CommunitySiteModel::setView(const QGeoCoordinate &topLeft, const QGeoCoordinate &bottomRight, double width, double height)
{
	View next;
	// Beyond the poles the map has no coordinates; take the edge of the world.
	next.north = topLeft.isValid() ? topLeft.latitude() : 85.0;
	next.south = bottomRight.isValid() ? bottomRight.latitude() : -85.0;
	next.west = topLeft.isValid() ? topLeft.longitude() : -180.0;
	next.east = bottomRight.isValid() ? bottomRight.longitude() : 180.0;
	next.width = width;
	next.height = height;
	next.valid = width > 0 && height > 0 && next.north > next.south;
	view = next;
	std::vector<size_t> nextRows = rowsInView();
	if (nextRows == rows)
		return;
	beginResetModel();
	rows = std::move(nextRows);
	endResetModel();
	++rowsCount;
	emit rowsChanged();
}

// Web Mercator's vertical position of a latitude: the map's y, in
// proportion, so that a few pixels mean the same anywhere on the map.
static double mercatorY(double latitude)
{
	// The map itself stops at about 85.0511 degrees.
	double clamped = std::max(-85.0511, std::min(85.0511, latitude));
	return std::log(std::tan(M_PI / 4 + clamped * M_PI / 360));
}

// The rows to show: the sites in view, padded by a margin so that dots don't
// pop in at the edges while panning, and one per cell of a few pixels. Sites
// come before entry points, those before attractions, and hints are last, so
// none of them ever hides a site in the same cell, however many markers its
// underwater trail has. If that is still more than maxRows, e.g. a source with
// sites spread evenly over the world, the cells grow until it isn't.
std::vector<size_t> CommunitySiteModel::rowsInView() const
{
	std::vector<size_t> next;
	for (double cellPixels = 6.0; cellPixels < 10000; cellPixels *= 2) {
		next = rowsInView(cellPixels);
		if (next.size() <= maxRows)
			break;
	}
	return next;
}

// The rows to show with cells of cellPixels; see above. Before the map's view
// is known, the first maxRows sites.
std::vector<size_t> CommunitySiteModel::rowsInView(double cellPixels) const
{
	std::vector<size_t> next;
	if (!view.valid) {
		for (size_t i = 0; i < sites.size() && i < maxRows; ++i)
			next.push_back(i);
	} else {
		double lonSpan = view.east - view.west;
		if (lonSpan <= 0)
			lonSpan += 360; // the view crosses the date line
		double north = mercatorY(view.north), south = mercatorY(view.south);
		double marginLon = lonSpan * 0.1, marginY = (north - south) * 0.1;
		double cellLon = lonSpan / view.width * cellPixels;
		double cellY = (north - south) / view.height * cellPixels;
		// A view too thin to divide, e.g. a sliver beyond the map's edge,
		// shows the first maxRows sites rather than dividing by nothing.
		if (!(cellLon > 0) || !(cellY > 0) || !std::isfinite(cellLon) || !std::isfinite(cellY)) {
			for (size_t i = 0; i < sites.size() && i < maxRows; ++i)
				next.push_back(i);
			return next;
		}
		std::unordered_set<long long> taken;
		const int hintPass = KindAttraction + 1;
		for (int pass = 0; pass <= hintPass; ++pass) {
			for (size_t i = 0; i < sites.size(); ++i) {
				const Site &site = sites[i];
				if (pass != (site.hint ? hintPass : site.kind))
					continue;
				double y = mercatorY(site.coordinate.latitude());
				if (y > north + marginY || y < south - marginY)
					continue;
				// Longitude east of the view's west edge, less the margin, in 0..360.
				double x = std::fmod(site.coordinate.longitude() - view.west + marginLon + 720.0, 360.0) - marginLon;
				if (lonSpan + 2 * marginLon < 360 && x > lonSpan + marginLon)
					continue;
				long long cell = static_cast<long long>(std::floor(x / cellLon)) * 1000003LL +
						 static_cast<long long>(std::floor((north - y) / cellY));
				if (taken.insert(cell).second)
					next.push_back(i);
			}
		}
	}
	return next;
}

// Replace the sites with those from one file, as if from source.
bool CommunitySiteModel::loadFromJson(const QByteArray &json, const CommunitySiteSource &source)
{
	Parsed parsed;
	if (!parse(json, source, parsed))
		return false;
	setSites(std::move(parsed.sites));
	if (parsed.attribution != attributionText) {
		attributionText = parsed.attribution;
		emit attributionChanged();
	}
	return true;
}

// The site with this ref. A linear search: it's called for a click, a
// card or a site's page, not for every dot.
const CommunitySiteModel::Site *CommunitySiteModel::find(const QString &ref, bool hints) const
{
	if (ref.isEmpty())
		return nullptr;
	for (const Site &site: sites) {
		if (site.ref == ref && (hints || !site.hint))
			return &site;
	}
	return nullptr;
}

// Every site a diver could choose for a dive whose name contains text, for
// the site search, which ranks them all before offering the best few.
std::vector<const CommunitySiteModel::Site *> CommunitySiteModel::pickableMatching(const QString &text) const
{
	std::vector<const Site *> found;
	QString wanted = text.trimmed();
	if (wanted.isEmpty())
		return found;
	for (const Site &site: sites) {
		if (site.pickable && !site.ref.isEmpty() && site.name.contains(wanted, Qt::CaseInsensitive))
			found.push_back(&site);
	}
	return found;
}

// AI-generated (Claude)
// The community site that one of the user's sites may well be. A linear
// search: it's called for the flag under the mouse, not for every flag.
const CommunitySiteModel::Site *CommunitySiteModel::nearestPickable(const location_t &location, unsigned int maxMetres) const
{
	if (!has_location(&location))
		return nullptr;
	const Site *nearest = nullptr;
	unsigned int nearestMetres = 0;
	for (const Site &site: sites) {
		if (!site.pickable)
			continue;
		unsigned int metres = get_distance(location, create_location(site.coordinate.latitude(), site.coordinate.longitude()));
		if (metres <= maxMetres && (!nearest || metres < nearestMetres)) {
			nearest = &site;
			nearestMetres = metres;
		}
	}
	return nearest;
}

// A site's position, name, details, colour and links, for the map's QML.
QVariant CommunitySiteModel::data(const QModelIndex &index, int role) const
{
	if (!index.isValid() || index.row() < 0 || index.row() >= (int)rows.size())
		return QVariant();
	const Site &site = sites[rows[index.row()]];
	switch (role) {
	case RoleCoordinate:
		return QVariant::fromValue(site.coordinate);
	case RoleName:
		return site.name;
	case RoleDetails:
		return site.details;
	case RoleUrl:
		return site.url;
	case RoleLinkText:
		return site.linkText;
	case RoleColour:
		return site.colour;
	case RoleHint:
		return site.hint;
	case RoleRef:
		return site.ref;
	case RolePickable:
		return site.pickable;
	case RoleSourceName:
		return site.sourceName;
	case RoleTitle:
		return site.title;
	case RoleKind:
		return site.kind;
	case RoleDescription:
		return site.description;
	}
	return QVariant();
}

// One row per site; a row has none of its own.
int CommunitySiteModel::rowCount(const QModelIndex &parent) const
{
	return parent.isValid() ? 0 : (int)rows.size();
}

// The names QML uses for the roles.
QHash<int, QByteArray> CommunitySiteModel::roleNames() const
{
	return {
		{ RoleCoordinate, "coordinate" },
		{ RoleName, "name" },
		{ RoleDetails, "details" },
		{ RoleUrl, "url" },
		{ RoleLinkText, "linkText" },
		{ RoleColour, "colour" },
		{ RoleHint, "hint" },
		{ RoleRef, "ref" },
		{ RolePickable, "pickable" },
		{ RoleSourceName, "sourceName" },
		{ RoleTitle, "title" },
		{ RoleKind, "kind" },
		{ RoleDescription, "description" }
	};
}

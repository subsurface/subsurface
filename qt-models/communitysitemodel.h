// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef COMMUNITYSITEMODEL_H
#define COMMUNITYSITEMODEL_H

#include "core/settings/qPrefCommunitySites.h"
#include "core/units.h"

#include <QAbstractListModel>
#include <QDateTime>
#include <QGeoCoordinate>
#include <QString>
#include <QTimer>
#include <QUrl>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

class QJsonObject;

// Community dive sites, read from the sources in the preferences: the daily
// extract of OpenStreetMap's dive sites by default. Each source is a GeoJSON
// file in a git repository. The map shows the sites read-only, beside the
// user's own. Nothing about the user's dives is sent anywhere: a source is
// fetched as a whole into a local copy, when the preferences say.
class CommunitySiteModel : public QAbstractListModel {
	Q_OBJECT
	// Who the sites shown come from, for the map's corner, e.g.
	// "© OpenStreetMap contributors". Empty when nothing is shown.
	Q_PROPERTY(QString attribution READ attribution NOTIFY attributionChanged)
	// Counts that go up when the sites are read again, and when the rows
	// shown change (as they also do when the map moves), for QML to follow.
	Q_PROPERTY(int sitesRevision READ sitesRevision NOTIFY sitesChanged)
	Q_PROPERTY(int rowsRevision READ rowsRevision NOTIFY rowsChanged)
public:
	enum Roles {
		RoleCoordinate = Qt::UserRole + 1,
		RoleName,
		RoleDetails,
		RoleUrl,
		RoleLinkText,
		RoleColour,
		RoleHint,
		RoleRef,
		RolePickable,
		RoleSourceName,
		RoleTitle,
		RoleKind,
		RoleDescription
	};

	// What a place is. Where dots would overlap, the first of these is shown.
	enum Kind { KindSite, KindEntryPoint, KindAttraction };
	Q_ENUM(Kind)

	// One community site, as shown on the map.
	struct Site {
		QGeoCoordinate coordinate;
		QString name; // or what it can be called by, see nameFromOtherTags()
		QString title; // the name, or else e.g. "Attraction without a name"
		QString details; // e.g. "Wreck, 28 m"
		QString description; // in its mappers' words, unless it is called by that
		QString url; // a page about the site, if the source has one
		QString linkText;
		QString colour;
		QString ref; // e.g. "osm:node/429831145"
		QString sourceName; // the source's name in the preferences
		bool hint;
		bool pickable; // can be chosen as a dive's site
		Kind kind;
	};

	// The page where divers add a dive site to OpenStreetMap.
	static QString divespotAddress();
	// One value that can be passed to that page, in its web address.
	struct DivespotField {
		QString key; // e.g. "maxdepth"
		QString value; // e.g. "28.5"
	};
	// What the page could be told about one of the user's sites: its name,
	// position, the deepest dive there (metres) and the date of the last
	// one. Values the site doesn't have are left out.
	static std::vector<DivespotField> divespotFields(const struct dive_site &ds);
	// The page's address with these values filled in.
	static QUrl divespotLink(const std::vector<DivespotField> &fields);

	// What a community site has that one of the user's sites, linked to it,
	// could take: its name and its position, where they differ.
	struct Difference {
		bool name = false; // the community site has a name, and it isn't the site's
		bool position = false; // the community site has a position, and it isn't the site's
		location_t location; // the community site's position, as the log stores one
		unsigned int metres = 0; // how far apart the two are, if the site has a position
		bool any() const { return name || position; }
	};
	static Difference difference(const struct dive_site &ds, const Site &site);

	// The one model, shared by every map.
	static CommunitySiteModel *instance();
	explicit CommunitySiteModel(QObject *parent = nullptr);
	QVariant data(const QModelIndex &index, int role) const override;
	int rowCount(const QModelIndex &parent = QModelIndex()) const override;
	QString attribution() const;
	int sitesRevision() const;
	int rowsRevision() const;

	// Show the sites from the local copies, then fetch in the background
	// any source that the preferences say is due.
	void refresh();
	// Fetch every source that is turned on, now, whatever its age.
	void fetchNow();
	bool fetching() const;
	// When a source was last fetched, invalid if never; and the error from
	// its last fetch, empty if it worked.
	static QDateTime lastFetched(const CommunitySiteSource &source);
	QString lastError(const CommunitySiteSource &source) const;
	// The short name a source's file gives itself, such as "osm", which
	// starts the links to its sites; empty if it gives none, and nothing if
	// the file hasn't been read. And the source that already has that short
	// name, if another does: then this one's sites can't be linked.
	std::optional<QString> shortName(const CommunitySiteSource &source) const;
	QString shortNameTakenBy(const CommunitySiteSource &source) const;
	// The source above this one in the list that couldn't be read, if one
	// couldn't: until it is, this one's sites can't be linked either, as
	// the short names go by the order of the list.
	QString shortNameWaitingFor(const CommunitySiteSource &source) const;
	// The name a source's file gives itself, such as "OpenStreetMap", empty
	// if it gives none or hasn't been read. A source the user hasn't named
	// goes by it.
	QString nameFromFile(const CommunitySiteSource &source) const;
	// Claim shortName for the source called sourceName, unless owners (short
	// name to source name) already has it. Returns the name of the source
	// that has it, which may be empty, or nothing if the claim succeeded.
	static std::optional<QString> claimShortName(std::map<QString, QString> &owners, const QString &shortName, const QString &sourceName);
	// How long to wait before trying a source again after this many fetches
	// in a row have failed: an hour, doubled for each failure after the
	// first, but never longer than the fetch period (a day if there is none).
	static int retryWaitSecs(int failures, int periodSecs);

	// Replace the sites with those in a GeoJSON FeatureCollection, as if
	// they came from source. Returns false, leaving the sites unchanged, if
	// the text can't be read.
	bool loadFromJson(const QByteArray &json, const CommunitySiteSource &source = CommunitySiteSource());

	// Which part of the world the map shows, as its corners and size in
	// pixels. Only the sites in view are rows, and no more than one in each
	// few pixels, so a map of the world doesn't draw thousands of dots on top
	// of each other. Until this is called, every site is a row.
	Q_INVOKABLE void setView(const QGeoCoordinate &topLeft, const QGeoCoordinate &bottomRight, double width, double height);

	// The site with this ref, e.g. "osm:node/123", or nullptr if none is read.
	// Hints are never a dive's site, so only the map's card asks for them.
	const Site *find(const QString &ref, bool hints = false) const;
	// Every site that can be a dive's site and whose name contains text,
	// ignoring case, in the order they were read.
	std::vector<const Site *> pickableMatching(const QString &text) const;
	// The nearest site to location that can be a dive's site and is no more
	// than maxMetres away, or nullptr if there is none.
	const Site *nearestPickable(const location_t &location, unsigned int maxMetres) const;

signals:
	void attributionChanged();
	// A fetch started or finished; the preferences page shows the progress.
	void fetchingChanged();
	// The sites were read again, e.g. after a fetch or a change of sources.
	void sitesChanged();
	// The rows shown changed: the sites were read again, or the map moved.
	void rowsChanged();

protected:
	QHash<int, QByteArray> roleNames() const override;

private:
	// Sites read from one source's file, and who to credit for them.
	struct Parsed {
		std::vector<Site> sites;
		QString attribution;
		QString shortName; // see shortName()
		QString name; // see nameFromFile()
	};
	// The result of fetching one source.
	struct FetchResult {
		std::string key; // see sourceKey()
		int error;
		std::string message;
	};

	std::vector<Site> sites; // every site read
	std::vector<size_t> rows; // those shown, as indexes into sites
	// The map's view, see setView().
	struct View {
		bool valid = false;
		double west, east, north, south; // degrees; west > east across the date line
		double width, height; // pixels
	} view;
	void setSites(std::vector<Site> newSites);
	std::vector<size_t> rowsInView() const;
	std::vector<size_t> rowsInView(double cellPixels) const;
	QString attributionText;
	int sitesCount = 0, rowsCount = 0; // see sitesRevision and rowsRevision
	QTimer periodic;
	QTimer dueTimer; // see fetchDueSoon()
	QTimer abandonTimer; // see abandonStalled()
	std::map<std::string, QDateTime> running; // by sourceKey(): fetches awaited, and when each started
	std::set<std::string> unfinished; // by sourceKey(): fetches still going, even those given up on
	std::map<std::string, std::string> lastGood; // by sourceKey(): the last file that could be read
	bool startFetchDone = false;
	std::map<std::string, std::string> errors; // by sourceKey()
	std::map<std::string, QString> shortNames; // by sourceKey(), of the sources read
	std::map<std::string, QString> shortNamesTaken; // by sourceKey(): the source that has the short name
	std::map<std::string, QString> shortNamesWaiting; // by sourceKey(): the source above that couldn't be read
	std::map<std::string, QString> namesFromFiles; // by sourceKey(), of the sources read
	std::map<std::string, QDateTime> lastTries; // by sourceKey()
	std::map<std::string, int> failures; // by sourceKey(): fetches in a row that failed

	void reload();
	void fetchDueSoon();
	std::vector<CommunitySiteSource> dueSources();
	void startFetch(const std::vector<CommunitySiteSource> &sources);
	void fetchFinished(const FetchResult &result);
	void abandonStalled();
	static bool parse(const QByteArray &json, const CommunitySiteSource &source, Parsed &out);
	static QString details(const QJsonObject &tags);
	static Kind kindFromTags(const QJsonObject &tags);
	static QString descriptionFromTags(const QJsonObject &tags);
	static QString nameFromOtherTags(const QJsonObject &tags);
	static QString titleWithoutName(const QJsonObject &tags);
	static std::string localCopy(const CommunitySiteSource &source);
	// One file in one local copy: two sources can be files on one branch.
	static std::string sourceKey(const CommunitySiteSource &source);
};

#endif

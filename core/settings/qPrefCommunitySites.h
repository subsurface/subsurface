// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef QPREFCOMMUNITYSITES_H
#define QPREFCOMMUNITYSITES_H

#include <QObject>
#include <QString>
#include <vector>

// One source of community dive sites: a GeoJSON file on a branch of a git
// repository. A source of hints holds places someone thinks are dive sites
// but nobody has mapped yet; they are drawn as rings and can't be chosen as
// a dive's site.
struct CommunitySiteSource {
	QString name;
	QString url;
	QString branch;
	QString path;
	QString colour; // "#rrggbb"
	bool hints = false;
	bool enabled = true;
	bool operator==(const CommunitySiteSource &other) const;
	bool operator!=(const CommunitySiteSource &other) const { return !(*this == other); }
};

// Preferences for community dive sites: whether the map shows them, which
// sources they come from, and when Subsurface fetches them. Kept only in the
// settings, not in the preferences struct, because only the Qt parts of
// Subsurface use them.
class qPrefCommunitySites : public QObject {
	Q_OBJECT
public:
	static qPrefCommunitySites *instance();

	// Load/Sync local settings (disk)
	static void loadSync(bool doSync);
	static void load() { loadSync(false); }
	static void sync() { loadSync(true); }

	// Show community dive sites on the map.
	static bool show() { return st_show; }
	// Fetch every source once each time Subsurface starts.
	static bool fetch_on_start() { return st_fetch_on_start; }
	// Fetch again when the last fetch is this many hours old, up to 168; 0
	// means only when asked, when Subsurface starts if fetch_on_start says
	// so, or once for a source that has never been fetched.
	static int fetch_period_hours() { return st_fetch_period_hours; }
	static const std::vector<CommunitySiteSource> &sources() { return st_sources; }
	// The sources Subsurface starts with: the OpenStreetMap extract, and the
	// sites still to map there, which are off until the user turns them on.
	static std::vector<CommunitySiteSource> default_sources();

	// The sources as JSON text, as they are kept in the settings, and back.
	// fromJson gives the defaults for no text, and no sources for text that
	// isn't a JSON list.
	static QString toJson(const std::vector<CommunitySiteSource> &sources);
	static std::vector<CommunitySiteSource> fromJson(const QString &json);
	// A source's name as shown, translated if it is a default source's; and
	// back, as it is saved.
	static QString shown_name(const QString &name);
	static QString saved_name(const QString &name);

public slots:
	static void set_show(bool value);
	static void set_fetch_on_start(bool value);
	static void set_fetch_period_hours(int value);
	static void set_sources(const std::vector<CommunitySiteSource> &value);
	// Every setting back to its default, for "Reset all preferences".
	static void reset();

signals:
	void showChanged(bool value);
	void fetch_on_startChanged(bool value);
	void fetch_period_hoursChanged(int value);
	void sourcesChanged();

private:
	qPrefCommunitySites() {}

	static bool st_show;
	static bool st_fetch_on_start;
	static int st_fetch_period_hours;
	static std::vector<CommunitySiteSource> st_sources;
};

#endif

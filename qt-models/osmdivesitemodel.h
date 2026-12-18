// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef OSMDIVESITEMODEL_H
#define OSMDIVESITEMODEL_H

#include <QAbstractListModel>
#include <QFutureWatcher>
#include <QGeoCoordinate>
#include <QString>
#include <string>
#include <vector>

class QJsonObject;

// Dive sites mapped in OpenStreetMap, read from a daily extract kept as a
// GeoJSON file in a git repository. The map shows them read-only, beside the
// user's own dive sites. Nothing about the user's dives is sent anywhere: the
// repository is fetched as a whole, at most once a day, into a local copy.
class OsmDiveSiteModel : public QAbstractListModel {
	Q_OBJECT
public:
	enum Roles {
		RoleCoordinate = Qt::UserRole + 1,
		RoleName,
		RoleDetails,
		RoleUrl
	};

	explicit OsmDiveSiteModel(QObject *parent = nullptr);
	QVariant data(const QModelIndex &index, int role) const override;
	int rowCount(const QModelIndex &parent = QModelIndex()) const override;

	// Show the sites from the local copy, and fetch the extract in the
	// background if there is no copy yet or it is more than a day old.
	void refresh();
	// Replace the sites with those in a GeoJSON FeatureCollection. Returns
	// false, leaving the sites unchanged, if the text can't be read.
	bool loadFromJson(const QByteArray &json);

protected:
	QHash<int, QByteArray> roleNames() const override;

private:
	struct Site {
		QGeoCoordinate coordinate;
		QString name;
		QString details; // e.g. "Wreck, 28 m"
		QString osmId; // e.g. "node/429831145"
	};
	std::vector<Site> sites;
	QFutureWatcher<int> fetch;

	void fetchFinished();
	static QString details(const QJsonObject &tags);
	static std::string localCopy();
};

#endif

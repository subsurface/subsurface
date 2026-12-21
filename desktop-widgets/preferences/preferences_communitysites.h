// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef PREFERENCES_COMMUNITYSITES_H
#define PREFERENCES_COMMUNITYSITES_H

#include "abstractpreferenceswidget.h"
#include "core/settings/qPrefCommunitySites.h"

#include <vector>

class QCheckBox;
class QLabel;
class QModelIndex;
class QPushButton;
class QSpinBox;
class QStandardItemModel;
class TableView;

// The "Dive sites" page: whether the map shows community dive sites, the
// sources they come from (each with its own colour), and when to fetch them.
class PreferencesCommunitySites : public AbstractPreferencesWidget {
	Q_OBJECT
public:
	PreferencesCommunitySites();
	void refreshSettings() override;
	void syncSettings() override;

private:
	QCheckBox *showSites;
	TableView *sources;
	QStandardItemModel *model;
	bool filling = false; // the page, not the user, is changing cells
	bool justClicked = false; // a cell was clicked in the event being handled
	QPushButton *fetchNow;
	QLabel *status;
	QCheckBox *fetchOnStart;
	QSpinBox *fetchPeriod;

	void setSources(const std::vector<CommunitySiteSource> &sources);
	void addRow(const CommunitySiteSource &source);
	std::vector<CommunitySiteSource> tableSources() const;
	void cellClicked(const QModelIndex &index);
	void updateStatus();
	void fitNameColumn();
};

#endif

// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#ifndef COMMUNITYSITESHARE_H
#define COMMUNITYSITESHARE_H

#include "qt-models/communitysitemodel.h"
#include <QDialog>
#include <vector>

class QCheckBox;
class QPlainTextEdit;
struct dive_site;

// Before a site is added to OpenStreetMap: shows exactly what Subsurface will
// put in the address of the page that adds it, OSM-divespot, and lets the
// diver leave any of it out. Accepting opens that page in the browser.
class CommunitySiteShareDialog : public QDialog {
	Q_OBJECT
public:
	CommunitySiteShareDialog(const dive_site &ds, QWidget *parent = nullptr);
	// The page's address, with the ticked values.
	QUrl link() const;

private:
	struct Row {
		QString what; // e.g. "Deepest dive here, in metres"
		std::vector<CommunitySiteModel::DivespotField> fields; // one, or two for a position
		QCheckBox *box;
	};
	std::vector<Row> rows;
	QPlainTextEdit *address;
	void updateAddress();
};

#endif

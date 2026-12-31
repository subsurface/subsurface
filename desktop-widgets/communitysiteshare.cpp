// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "desktop-widgets/communitysiteshare.h"
#include "core/divesite.h"

#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QGridLayout>
#include <QGroupBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QVBoxLayout>

// What each value is, in words, for the list.
static QString describe(const QString &key)
{
	if (key == "name")
		return CommunitySiteShareDialog::tr("Site name");
	if (key == "lat")
		return CommunitySiteShareDialog::tr("Position");
	if (key == "maxdepth")
		return CommunitySiteShareDialog::tr("Deepest dive here, in metres");
	if (key == "date")
		return CommunitySiteShareDialog::tr("Date of your last dive here");
	return key;
}

// Lay out the explanation, one row per value with a box to tick, and the
// address that results. Everything starts ticked: the diver can still
// change or clear each value on the page itself.
CommunitySiteShareDialog::CommunitySiteShareDialog(const dive_site &ds, QWidget *parent) : QDialog(parent)
{
	setWindowTitle(tr("Add this site to OpenStreetMap"));
	QVBoxLayout *layout = new QVBoxLayout(this);

	QLabel *intro = new QLabel(tr("Subsurface will open OSM-divespot, a web page for adding dive sites to "
				      "OpenStreetMap, with the values you tick below filled in. "
				      "You can change or clear any of them on the page before you save."));
	intro->setWordWrap(true);
	layout->addWidget(intro);

	QGroupBox *group = new QGroupBox(tr("What Subsurface puts in the page's address"));
	QGridLayout *grid = new QGridLayout(group);
	QFont fixed = QFontDatabase::systemFont(QFontDatabase::FixedFont);
	fixed.setPointSizeF(font().pointSizeF());
	std::vector<CommunitySiteModel::DivespotField> fields = CommunitySiteModel::divespotFields(ds);
	for (size_t i = 0; i < fields.size(); ++i) {
		Row row { describe(fields[i].key), { fields[i] }, nullptr };
		// Latitude and longitude only make sense together.
		if (fields[i].key == "lat" && i + 1 < fields.size() && fields[i + 1].key == "lon")
			row.fields.push_back(fields[++i]);
		row.box = new QCheckBox(row.what);
		row.box->setChecked(true);
		int line = grid->rowCount();
		grid->addWidget(row.box, line, 0);
		QStringList pairs;
		for (const CommunitySiteModel::DivespotField &field: row.fields)
			pairs << field.key + " = " + field.value;
		QLabel *value = new QLabel(pairs.join("\n"));
		value->setFont(fixed);
		value->setTextFormat(Qt::PlainText);
		value->setTextInteractionFlags(Qt::TextSelectableByMouse);
		grid->addWidget(value, line, 1);
		// An unticked value is greyed out: it won't be sent.
		connect(row.box, &QCheckBox::toggled, value, &QWidget::setEnabled);
		connect(row.box, &QCheckBox::toggled, this, &CommunitySiteShareDialog::updateAddress);
		rows.push_back(row);
	}
	if (rows.empty())
		grid->addWidget(new QLabel(tr("Nothing: this site has no name, position or dives yet.")), 0, 0);
	grid->setColumnStretch(1, 1);
	layout->addWidget(group);

	QLabel *nothingElse = new QLabel(tr("Subsurface puts only these values in the address. Nothing else from "
					    "your log goes with them: not your other sites, dives, notes or buddies. "
					    "Your browser then fetches the page as it would any other. Saving happens "
					    "on the page, with your own OpenStreetMap account, and makes the site "
					    "public under the Open Database License."));
	nothingElse->setWordWrap(true);
	layout->addWidget(nothingElse);

	// The whole address, wrapped, so all of it can be read.
	address = new QPlainTextEdit;
	address->setReadOnly(true);
	address->setFont(fixed);
	address->setLineWrapMode(QPlainTextEdit::WidgetWidth);
	address->setWordWrapMode(QTextOption::WrapAnywhere);
	address->setFixedHeight(QFontMetrics(fixed).lineSpacing() * 3 + 12);
	layout->addWidget(new QLabel(tr("The address:")));
	layout->addWidget(address);

	QLabel *after = new QLabel(tr("When you've saved, the page shows the new site's number, such as "
				      "node/123. Copy it into the Community site field here to link "
				      "your site to it."));
	after->setWordWrap(true);
	layout->addWidget(after);

	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
	QPushButton *open = buttons->addButton(tr("Open in the browser"), QDialogButtonBox::AcceptRole);
	open->setDefault(true);
	connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
	connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
	layout->addWidget(buttons);

	updateAddress();
	setMinimumWidth(560);
}

// The address, with only the ticked values.
QUrl CommunitySiteShareDialog::link() const
{
	std::vector<CommunitySiteModel::DivespotField> ticked;
	for (const Row &row: rows) {
		if (row.box->isChecked())
			ticked.insert(ticked.end(), row.fields.begin(), row.fields.end());
	}
	return CommunitySiteModel::divespotLink(ticked);
}

// Show the address as it will be opened, after a box is ticked or cleared,
// with spaces and accents as they are rather than %-encoded.
void CommunitySiteShareDialog::updateAddress()
{
	address->setPlainText(link().toString());
}

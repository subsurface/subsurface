// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "desktop-widgets/communitysitecompare.h"
#include "commands/command.h"
#include "core/communitysites.h"
#include "core/divelog.h"
#include "core/divesite.h"
#include "core/string-format.h"
#include "qt-models/communitysitemodel.h"

#include <QButtonGroup>
#include <QDesktopServices>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QRadioButton>
#include <QScopedValueRollback>
#include <QUrl>
#include <QVBoxLayout>

// A label that shows text as it is: a site's name is never read as markup.
static QLabel *plainLabel(const QString &text)
{
	QLabel *label = new QLabel(text);
	label->setTextFormat(Qt::PlainText);
	return label;
}

// A message about a site, its name shown as it is.
static void plainMessage(QWidget *parent, const QString &title, const QString &text)
{
	QMessageBox box(parent);
	box.setIcon(QMessageBox::Information);
	box.setWindowTitle(title);
	box.setTextFormat(Qt::PlainText);
	box.setText(text);
	box.exec();
}

// A label for one value in the comparison, which wraps and can be selected,
// so the diver can copy a value by hand.
static QLabel *valueLabel(const QString &text, Qt::Alignment alignment)
{
	QLabel *label = plainLabel(text);
	label->setWordWrap(true);
	label->setAlignment(alignment | Qt::AlignTop);
	label->setTextInteractionFlags(Qt::TextSelectableByMouse);
	return label;
}

// One value that differs: the diver's on the left, the community site's on
// the right, and between them "(o) Name ( )", the radio button on the side
// that is kept.
struct ChoiceRow {
	QRadioButton *keepYours;
	QRadioButton *takeTheirs;
};

static ChoiceRow addChoice(QGridLayout *grid, QButtonGroup *group, int row, const QString &what,
			   const QString &yours, const QString &theirs, const QString &source, bool takeTheirs)
{
	ChoiceRow choice;
	choice.keepYours = new QRadioButton;
	choice.takeTheirs = new QRadioButton;
	//: Read by screen readers for the radio button beside the diver's own value, e.g. "Keep your Name".
	choice.keepYours->setAccessibleName(CommunitySiteCompare::tr("Keep your %1").arg(what));
	//: Read by screen readers for the radio button beside the community site's value, e.g. "Use OpenStreetMap's Name".
	choice.takeTheirs->setAccessibleName(CommunitySiteCompare::tr("Use %1's %2").arg(source, what));
	// The value itself, so a screen reader says what is kept without the
	// diver having to find it in the grid.
	choice.keepYours->setAccessibleDescription(yours);
	choice.takeTheirs->setAccessibleDescription(theirs);
	group->addButton(choice.keepYours);
	group->addButton(choice.takeTheirs);
	(takeTheirs ? choice.takeTheirs : choice.keepYours)->setChecked(true);
	QLabel *label = plainLabel(what);
	// Everything sits at the top of its row, so the first lines of two
	// values of different lengths, e.g. a position and its distance, line up.
	label->setAlignment(Qt::AlignHCenter | Qt::AlignTop);
	grid->addWidget(valueLabel(yours, Qt::AlignRight), row, 0);
	grid->addWidget(choice.keepYours, row, 1, Qt::AlignTop);
	grid->addWidget(label, row, 2);
	grid->addWidget(choice.takeTheirs, row, 3, Qt::AlignTop);
	grid->addWidget(valueLabel(theirs, Qt::AlignLeft), row, 4);
	return choice;
}

// Show the site's name and position beside the community site's, one row
// for each value that differs. Change the site as chosen, in one undo step.
void CommunitySiteCompare::offer(QWidget *parent, dive_site *ds, bool asked)
{
	// One window at a time: a link saved as the Compare button is clicked
	// also offers one, from a timer that can run while the first is open.
	static bool showing = false;
	if (!ds || ds->ref.empty() || showing)
		return;
	QScopedValueRollback<bool> guard(showing, true);
	const std::string ref = ds->ref;
	const CommunitySiteModel::Site *found = CommunitySiteModel::instance()->find(QString::fromStdString(ref));
	if (!found) {
		if (!asked)
			return;
		// Not read from any source yet, e.g. just added to OpenStreetMap.
		// Its page may still be there to look at.
		QMessageBox box(parent);
		box.setIcon(QMessageBox::Information);
		box.setWindowTitle(tr("Compare with the community site"));
		box.setTextFormat(Qt::PlainText);
		box.setText(tr("Subsurface hasn't read %1 from any community source yet. A site that was "
			       "added recently arrives with the source's next file; its source may also be "
			       "turned off in the preferences.").arg(QString::fromStdString(ref)));
		const QString url = QString::fromStdString(community_ref_osm_url(ref));
		QPushButton *open = url.isEmpty() ? nullptr : box.addButton(tr("Open in OpenStreetMap"), QMessageBox::ActionRole);
		box.addButton(QMessageBox::Ok);
		box.exec();
		if (open && box.clickedButton() == open)
			QDesktopServices::openUrl(QUrl(url));
		return;
	}
	// Copy what's needed: the model can reload while the window is open.
	const CommunitySiteModel::Site site = *found;
	const CommunitySiteModel::Difference diff = CommunitySiteModel::difference(*ds, site);
	if (!diff.any()) {
		if (asked)
			plainMessage(parent, tr("Compare with the community site"),
				tr("“%1” already has the name and position of “%2” from %3.")
				.arg(QString::fromStdString(ds->name), site.title, site.sourceName));
		return;
	}

	const QString yourName = QString::fromStdString(ds->name);
	QDialog dialog(parent);
	dialog.setWindowTitle(tr("Compare with the community site"));
	QVBoxLayout *layout = new QVBoxLayout(&dialog);
	QLabel *intro = plainLabel(tr("“%1” is linked to “%2” from %3. Where they differ, choose which to keep: "
				      "yours on the left, or %3's on the right.")
				   .arg(yourName, site.title, site.sourceName));
	intro->setWordWrap(true);
	layout->addWidget(intro);

	QGridLayout *grid = new QGridLayout;
	QLabel *yoursHeading = new QLabel(tr("Your site"));
	QLabel *theirsHeading = plainLabel(site.sourceName);
	QFont bold = yoursHeading->font();
	bold.setBold(true);
	yoursHeading->setFont(bold);
	theirsHeading->setFont(bold);
	yoursHeading->setAlignment(Qt::AlignRight);
	grid->addWidget(yoursHeading, 0, 0);
	grid->addWidget(theirsHeading, 0, 4);
	//: Shown where the diver's own site has no value, e.g. no position.
	const QString none = tr("(none)");
	std::optional<ChoiceRow> nameChoice, positionChoice;
	// The community site's values are chosen to start with, unless another
	// of the user's sites is linked to it too: two dives from one way in
	// would both get its name.
	const bool takeTheirs = divelog.sites.get_all_by_ref(ref).size() <= 1;
	int row = 1;
	if (diff.name) {
		QButtonGroup *group = new QButtonGroup(&dialog);
		nameChoice = addChoice(grid, group, row++, tr("Name"), yourName.isEmpty() ? none : yourName,
				       site.name, site.sourceName, takeTheirs);
	}
	if (diff.position) {
		QString theirs = printGPSCoords(&diff.location);
		if (ds->has_gps_location())
			//: How far the community site's position is from the diver's, e.g. "35 m away".
			theirs += "\n" + tr("%1 away").arg(distance_string((int)diff.metres));
		QButtonGroup *group = new QButtonGroup(&dialog);
		positionChoice = addChoice(grid, group, row++, tr("Position"),
					   ds->has_gps_location() ? printGPSCoords(&ds->location) : none,
					   theirs, site.sourceName, takeTheirs);
	}
	grid->setColumnStretch(0, 1);
	grid->setColumnStretch(4, 1);
	layout->addLayout(grid);

	QLabel *note = new QLabel(tr("Your description, notes and dives are not changed. "
				     "Edit → Undo puts back what you had."));
	note->setWordWrap(true);
	layout->addWidget(note);

	QDialogButtonBox *buttons = new QDialogButtonBox;
	QPushButton *update = buttons->addButton(tr("Update my site"), QDialogButtonBox::AcceptRole);
	buttons->addButton(tr("Keep mine"), QDialogButtonBox::RejectRole);
	layout->addWidget(buttons);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	// "Update my site" only when something on the right is chosen.
	auto updateButton = [&]() {
		update->setEnabled((nameChoice && nameChoice->takeTheirs->isChecked()) ||
				   (positionChoice && positionChoice->takeTheirs->isChecked()));
	};
	if (nameChoice)
		QObject::connect(nameChoice->takeTheirs, &QRadioButton::toggled, &dialog, updateButton);
	if (positionChoice)
		QObject::connect(positionChoice->takeTheirs, &QRadioButton::toggled, &dialog, updateButton);
	updateButton();
	dialog.resize(600, dialog.sizeHint().height());

	if (dialog.exec() != QDialog::Accepted)
		return;
	// The site may have gone, or been linked elsewhere, while the window was open.
	if (divelog.sites.get_idx(ds) == std::string::npos || ds->ref != ref)
		return;
	std::optional<std::string> name;
	std::optional<location_t> location;
	if (nameChoice && nameChoice->takeTheirs->isChecked())
		name = site.name.trimmed().toStdString();
	if (positionChoice && positionChoice->takeTheirs->isChecked())
		location = diff.location;
	if (name || location)
		Command::editDiveSiteFromCommunity(ds, name, location);
}

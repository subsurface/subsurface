// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "desktop-widgets/communitysitechoice.h"
#include "desktop-widgets/communitysitecompare.h"
#include "commands/command.h"
#include "core/dive.h"
#include "core/divelog.h"
#include "core/divesite.h"
#include "core/selection.h"
#include "qt-models/communitysitemodel.h"

#include <QMessageBox>
#include <QPushButton>
#include <QTextDocument>

// A site name for a button's text, where "&" would mark a shortcut key.
static QString buttonText(QString name)
{
	return name.replace('&', QStringLiteral("&&"));
}

// Use the user's site linked to ref for the selected dives, or make a new
// site from the community one, linked to it. One undo step either way.
// Returns the number of dives changed.
int CommunitySiteChoice::setForSelectedDives(const QString &name, const QGeoCoordinate &coordinate, const QString &ref)
{
	if (!current_dive || ref.isEmpty())
		return 0;
	if (dive_site *linked = divelog.sites.get_by_ref(ref.toStdString()))
		return Command::editDiveSite(linked, false);
	location_t location;
	if (coordinate.isValid())
		location = create_location(coordinate.latitude(), coordinate.longitude());
	return Command::editDiveSiteNewLinked(name, location, ref.toStdString(), false);
}

// The diver clicked "Use this site" on the map's card. A dive without a site
// just gets it. A dive that already has one could mean either "my site is
// this one" (link it, keeping everything the diver wrote) or "this dive was
// somewhere else" (switch), so ask.
void CommunitySiteChoice::useForSelectedDives(QWidget *parent, const QString &ref)
{
	const CommunitySiteModel::Site *found = CommunitySiteModel::instance()->find(ref);
	if (!current_dive || !found || !found->pickable)
		return;
	// Copy what's needed: the model can reload while the question is open.
	const QString name = found->name;
	const QGeoCoordinate coordinate = found->coordinate;
	const QString source = found->sourceName;

	dive_site *current = current_dive->dive_site;
	dive_site *linked = divelog.sites.get_by_ref(ref.toStdString());
	if (!current || current->is_empty()) {
		setForSelectedDives(name, coordinate, ref);
		return;
	}
	// The current dive is there already. Like every edit of several dives,
	// choosing a site changes only the selected dives that share the
	// current dive's site, so there is nothing to do.
	if (current == linked)
		return;

	const QString currentName = QString::fromStdString(current->name);
	QMessageBox box(parent);
	box.setIcon(QMessageBox::Question);
	// Site names are shown as they are, never read as markup.
	box.setTextFormat(Qt::PlainText);
	box.setWindowTitle(tr("Use a community dive site"));
	box.setText(tr("This dive's site is “%1”. Is that the community site “%2”?").arg(currentName, name));

	QString info;
	QPushButton *link = nullptr;
	if (!linked) {
		if (current->ref.empty())
			info = tr("Linking adds a link to “%2” from %3 to your site “%1”. It then shows the two "
					   "names and positions side by side, so you can choose which to keep. Your notes "
					   "stay as they are.").arg(currentName, name, source);
		else
			info = tr("“%1” is already linked to another community site. Linking replaces that link; "
					   "its name, position and notes stay as they are.").arg(currentName);
		info += "\n\n" + tr("The link belongs to the site, so it applies to every dive at “%1”.").arg(currentName);
		link = box.addButton(tr("Yes, link “%1”").arg(buttonText(currentName)), QMessageBox::AcceptRole);
	} else {
		info = tr("You already have “%1”, linked to this community site.").arg(QString::fromStdString(linked->name));
	}
	QPushButton *use = box.addButton(linked ? tr("Use “%1” instead").arg(buttonText(QString::fromStdString(linked->name)))
						: tr("No, make a new site"),
					 QMessageBox::ActionRole);
	box.addButton(QMessageBox::Cancel);
	// The informative text guesses its format: give it as rich text that
	// shows the plain text exactly.
	box.setInformativeText(Qt::convertFromPlainText(info, Qt::WhiteSpaceNormal));
	box.exec();

	// The dive or its site may have gone while the question was open.
	if (!current_dive || current_dive->dive_site != current)
		return;
	if (link && box.clickedButton() == link) {
		Command::editDiveSiteRef(current, ref.toStdString());
		// Linked: compare the community site's name and position with the site's.
		CommunitySiteCompare::offer(parent, current, false);
	}
	else if (box.clickedButton() == use)
		setForSelectedDives(name, coordinate, ref);
}

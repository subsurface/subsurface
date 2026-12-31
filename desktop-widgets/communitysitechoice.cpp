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

#include <QDialog>
#include <QDialogButtonBox>
#include <QInputDialog>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QTextDocument>
#include <QVBoxLayout>

// A site name for a button's text, where "&" would mark a shortcut key.
static QString buttonText(QString name)
{
	return name.replace('&', QStringLiteral("&&"));
}

// What to call one of the diver's own sites in a question.
static QString shownName(const dive_site &ds)
{
	return ds.name.empty() ? CommunitySiteChoice::tr("Dive site without a name") : QString::fromStdString(ds.name);
}

// Ask what to call a new site. Empty if the diver cancels or gives no name.
static QString askName(QWidget *parent)
{
	return QInputDialog::getText(parent, CommunitySiteChoice::tr("New dive site"),
				     CommunitySiteChoice::tr("Name of the new dive site:")).trimmed();
}

// What the diver chose in askWhichSite().
struct SiteAnswer {
	enum { CANCEL, USE, LINK, NEW } action = CANCEL;
	dive_site *site = nullptr; // for USE
};

// The user has sites linked to a community site already: ask which of them the
// dives should use, or whether to make a new one. If toLink is given, linking
// that site, the dive's own, is offered too. A site that went away while the
// question was open counts as cancelling.
static SiteAnswer askWhichSite(QWidget *parent, const QString &communityName, const std::vector<dive_site *> &linked, const dive_site *toLink)
{
	QDialog dialog(parent);
	dialog.setWindowTitle(CommunitySiteChoice::tr("Use a community dive site"));
	QVBoxLayout *layout = new QVBoxLayout(&dialog);
	// Site names are shown as they are, never read as markup.
	auto addLabel = [layout](const QString &text) {
		QLabel *label = new QLabel;
		label->setTextFormat(Qt::PlainText);
		label->setWordWrap(true);
		label->setText(text);
		layout->addWidget(label);
	};
	addLabel((linked.size() == 1 ? CommunitySiteChoice::tr("You already have a site linked to the community site “%1”. Which site do you want to use?")
				     : CommunitySiteChoice::tr("You already have sites linked to the community site “%1”. Which site do you want to use?")).arg(communityName));

	std::vector<SiteAnswer> answers;
	QListWidget *list = new QListWidget;
	for (dive_site *ds: linked) {
		const int count = static_cast<int>(ds->dives.size());
		const QString dives = count == 1 ? CommunitySiteChoice::tr("1 dive") : CommunitySiteChoice::tr("%n dives", "", count);
		//: One of the diver's own sites and its number of dives, e.g. "Gordons Bay (12 dives)".
		list->addItem(CommunitySiteChoice::tr("%1 (%2)").arg(shownName(*ds), dives));
		answers.push_back({ SiteAnswer::USE, ds });
	}
	if (toLink) {
		list->addItem(CommunitySiteChoice::tr("Keep “%1”, and link it to “%2” too").arg(shownName(*toLink), communityName));
		answers.push_back({ SiteAnswer::LINK, nullptr });
	}
	list->addItem(CommunitySiteChoice::tr("Make a new site"));
	answers.push_back({ SiteAnswer::NEW, nullptr });
	list->setCurrentRow(0);
	layout->addWidget(list);
	if (toLink) {
		const QString name = shownName(*toLink);
		addLabel(toLink->ref.empty() ?
			CommunitySiteChoice::tr("A link belongs to the site, so it applies to every dive at “%1”.").arg(name) :
			CommunitySiteChoice::tr("“%1” is linked to another community site. Linking it here replaces that link, for every dive at “%1”.").arg(name));
	}

	QDialogButtonBox *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel);
	layout->addWidget(buttons);
	QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
	QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
	QObject::connect(list, &QListWidget::itemDoubleClicked, &dialog, &QDialog::accept);

	if (dialog.exec() != QDialog::Accepted || list->currentRow() < 0)
		return SiteAnswer();
	const SiteAnswer answer = answers[list->currentRow()];
	if (answer.site && divelog.sites.get_idx(answer.site) == std::string::npos)
		return SiteAnswer();
	return answer;
}

// Make a new site from a community site, linked to it, for the selected dives.
// If the community site has no name, ask for one: a dive's site without a name
// looks like no site at all.
static int makeLinkedSite(QWidget *parent, QString name, const QGeoCoordinate &coordinate, const QString &ref)
{
	if (name.isEmpty()) {
		const dive *asked = current_dive;
		name = askName(parent);
		if (name.isEmpty() || current_dive != asked)
			return 0;
	}
	location_t location;
	if (coordinate.isValid())
		location = create_location(coordinate.latitude(), coordinate.longitude());
	return Command::editDiveSiteNewLinked(name, location, ref.toStdString(), false);
}

// Use the user's site linked to ref for the selected dives, asking which if
// there are several, or make a new site from the community one, linked to it.
// One undo step either way. Returns the number of dives changed.
int CommunitySiteChoice::setForSelectedDives(QWidget *parent, QString name, QGeoCoordinate coordinate, QString ref)
{
	if (!current_dive || ref.isEmpty())
		return 0;
	const std::vector<dive_site *> linked = divelog.sites.get_all_by_ref(ref.toStdString());
	if (linked.empty())
		return makeLinkedSite(parent, name, coordinate, ref);
	if (linked.size() == 1)
		return Command::editDiveSite(linked[0], false);
	const dive *asked = current_dive;
	const SiteAnswer answer = askWhichSite(parent, name, linked, nullptr);
	if (current_dive != asked)
		return 0;
	switch (answer.action) {
	case SiteAnswer::USE:
		return Command::editDiveSite(answer.site, false);
	case SiteAnswer::NEW:
		return makeLinkedSite(parent, name, coordinate, ref);
	default:
		return 0;
	}
}

// The diver chose one of their own sites on a flag's card: no question, as it
// was picked by name and can be undone.
void CommunitySiteChoice::useSiteForSelectedDives(uint32_t uuid)
{
	dive_site *ds = divelog.sites.get_by_uuid(uuid);
	if (current_dive && ds)
		Command::editDiveSite(ds, false);
}

// The diver clicked "New site here" on a flag's card: ask for the name, then
// make a site at the same place for the selected dives. It takes the position
// and the community link, but no notes or description.
void CommunitySiteChoice::makeSiteAtSamePlace(QWidget *parent, uint32_t uuid)
{
	const dive_site *ds = divelog.sites.get_by_uuid(uuid);
	if (!current_dive || !ds)
		return;
	// Copy what's needed: the site can go while the question is open.
	const location_t location = ds->location;
	const std::string ref = ds->ref;
	const dive *asked = current_dive;
	const QString name = askName(parent);
	if (name.isEmpty() || current_dive != asked)
		return;
	Command::editDiveSiteNewLinked(name, location, ref, false);
}

// The diver clicked "Link" on a flag's card, which names both sites: no
// question, as the link changes nothing else and can be undone.
void CommunitySiteChoice::linkSite(QWidget *parent, uint32_t uuid, const QString &ref)
{
	dive_site *ds = divelog.sites.get_by_uuid(uuid);
	const CommunitySiteModel::Site *found = CommunitySiteModel::instance()->find(ref);
	// The card offers this only for a site without a link: never replace one.
	if (!ds || !ds->ref.empty() || !found || !found->pickable)
		return;
	Command::editDiveSiteRef(ds, ref.toStdString());
	CommunitySiteCompare::offer(parent, ds, false);
}

// The diver clicked "Use this site" on the map's card. A dive without a site
// just gets it. A dive that already has one could mean either "my site is
// this one" (link it, keeping everything the diver wrote) or "this dive was
// somewhere else" (switch), so ask.
void CommunitySiteChoice::useForSelectedDives(QWidget *parent, QString ref)
{
	const CommunitySiteModel::Site *found = CommunitySiteModel::instance()->find(ref);
	if (!current_dive || !found || !found->pickable)
		return;
	// Copy what's needed: the model can reload while the question is open.
	const QString name = found->name; // which can be empty
	const QString title = found->title;
	const QGeoCoordinate coordinate = found->coordinate;
	const QString source = found->sourceName;

	dive_site *current = current_dive->dive_site;
	if (!current || current->is_empty()) {
		setForSelectedDives(parent, name, coordinate, ref);
		return;
	}
	// The current dive is there already. Like every edit of several dives,
	// choosing a site changes only the selected dives that share the
	// current dive's site, so there is nothing to do.
	if (current->ref == ref.toStdString())
		return;

	// Link the dive's own site, then compare the community site's name and
	// position with it.
	auto linkCurrent = [&]() {
		Command::editDiveSiteRef(current, ref.toStdString());
		CommunitySiteCompare::offer(parent, current, false);
	};

	const std::vector<dive_site *> linked = divelog.sites.get_all_by_ref(ref.toStdString());
	if (!linked.empty()) {
		const SiteAnswer answer = askWhichSite(parent, title, linked, current);
		// The dive or its site may have gone while the question was open.
		if (!current_dive || current_dive->dive_site != current)
			return;
		if (answer.action == SiteAnswer::USE)
			Command::editDiveSite(answer.site, false);
		else if (answer.action == SiteAnswer::LINK)
			linkCurrent();
		else if (answer.action == SiteAnswer::NEW)
			makeLinkedSite(parent, name, coordinate, ref);
		return;
	}

	const QString currentName = shownName(*current);
	QMessageBox box(parent);
	box.setIcon(QMessageBox::Question);
	// Site names are shown as they are, never read as markup. As plain text,
	// Qt 5 would still guess the informative text's format, so both are given
	// as rich text that shows the plain text exactly.
	box.setTextFormat(Qt::RichText);
	box.setWindowTitle(tr("Use a community dive site"));
	const QString question = tr("This dive's site is “%1”. Is that the community site “%2”?").arg(currentName, title);
	box.setText(Qt::convertFromPlainText(question, Qt::WhiteSpaceNormal));

	QString info;
	if (current->ref.empty())
		info = tr("Linking adds a link to “%2” from %3 to your site “%1”. It then shows the two "
			  "names and positions side by side, so you can choose which to keep. Your notes "
			  "stay as they are.").arg(currentName, title, source);
	else
		info = tr("“%1” is already linked to another community site. Linking replaces that link. "
			  "It then shows the two names and positions side by side, so you can choose which "
			  "to keep. Your notes stay as they are.").arg(currentName);
	info += "\n\n" + tr("The link belongs to the site, so it applies to every dive at “%1”.").arg(currentName);
	QPushButton *link = box.addButton(tr("Yes, link “%1”").arg(buttonText(currentName)), QMessageBox::AcceptRole);
	QPushButton *make = box.addButton(tr("No, make a new site"), QMessageBox::ActionRole);
	box.addButton(QMessageBox::Cancel);
	box.setInformativeText(Qt::convertFromPlainText(info, Qt::WhiteSpaceNormal));
	box.exec();

	// The dive or its site may have gone while the question was open.
	if (!current_dive || current_dive->dive_site != current)
		return;
	if (box.clickedButton() == link)
		linkCurrent();
	else if (box.clickedButton() == make)
		makeLinkedSite(parent, name, coordinate, ref);
}

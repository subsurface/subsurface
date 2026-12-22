// SPDX-License-Identifier: GPL-2.0
#include "desktop-widgets/locationinformation.h"
#include "desktop-widgets/importgps.h"
#include "core/subsurface-string.h"
#include "desktop-widgets/mainwindow.h"
#include "desktop-widgets/divelistview.h"
#include "core/qthelper.h"
#include "desktop-widgets/mapwidget.h"
#include "core/color.h"
#include "core/divefilter.h"
#include "core/divelog.h"
#include "core/divesite.h"
#include "core/divesitehelpers.h"
#include "desktop-widgets/modeldelegates.h"
#include "core/subsurface-qt/divelistnotifier.h"
#include "core/taxonomy.h"
#include "core/selection.h"
#include "core/settings/qPrefUnit.h"
#include "core/string-format.h"
#include "commands/command.h"
#include "core/communitysites.h"
#ifdef MAP_SUPPORT
#include "desktop-widgets/communitysitecompare.h"
#include "desktop-widgets/communitysiteshare.h"
#include "qt-models/communitysitemodel.h"
#endif
#include <QPointer>
#include <QTimer>

#include <QDesktopServices>
#include <QShowEvent>
#include <QItemSelectionModel>
#include <qmessagebox.h>
#include <cstdlib>
#include <unordered_map>
#include <cmath>
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
#include <QDesktopWidget>
#endif
#include <QFileDialog>
#include <QPainter>
#include <QRegularExpression>
#include <QScrollBar>
#include <algorithm>

// The dive site edit panel: its fields, the "Done" action and the list of
// nearby sites.
LocationInformationWidget::LocationInformationWidget(QWidget *parent) : QGroupBox(parent), diveSite(nullptr), closeDistance(0)
{
	ui.setupUi(this);
	ui.diveSiteMessage->setCloseButtonVisible(false);

	QAction *acceptAction = new QAction(tr("Done"), this);
	connect(acceptAction, &QAction::triggered, this, &LocationInformationWidget::acceptChanges);

	ui.diveSiteMessage->setText(tr("Dive site management"));
	ui.diveSiteMessage->addAction(acceptAction);

	connect(ui.geoCodeButton, &QPushButton::clicked, this, &LocationInformationWidget::reverseGeocode);
	ui.diveSiteCoordinates->installEventFilter(this);

	connect(&diveListNotifier, &DiveListNotifier::diveSiteChanged, this, &LocationInformationWidget::diveSiteChanged);
	connect(&diveListNotifier, &DiveListNotifier::diveSiteDeleted, this, &LocationInformationWidget::diveSiteDeleted);
	connect(qPrefUnits::instance(), &qPrefUnits::unit_systemChanged, this, &LocationInformationWidget::unitsChanged);

	ui.diveSiteListView->setModel(&filter_model);
	ui.diveSiteListView->setModelColumn(LocationInformationModel::NAME);
	ui.diveSiteListView->installEventFilter(this);

	// AI-generated (Claude): the button says "Open", beside "Compare…", or
	// "Add to OpenStreetMap…" on its own; see updateRef.
	addButtonWidth = ui.diveSiteRefButton->sizeHint().width();
#ifndef MAP_SUPPORT
	// Community sites come with the map.
	ui.diveSiteRefLabel->hide();
	ui.diveSiteRef->hide();
	ui.diveSiteRefButton->hide();
	ui.diveSiteCompareButton->hide();
#endif
}

void LocationInformationWidget::keyPressEvent(QKeyEvent *e)
{
	if (e->key() == Qt::Key_Escape)
		MainWindow::instance()->setFocus();
	return QGroupBox::keyPressEvent(e);
}

bool LocationInformationWidget::eventFilter(QObject *, QEvent *ev)
{
	if (ev->type() == QEvent::ContextMenu) {
		QContextMenuEvent *ctx = (QContextMenuEvent *)ev;
		QMenu contextMenu;
		contextMenu.addAction(tr("Merge into current site"), this, &LocationInformationWidget::mergeSelectedDiveSites);
		const QModelIndexList selection = ui.diveSiteListView->selectionModel()->selectedIndexes();
		if (selection.count() == 1)
			contextMenu.addAction(tr("Merge current site into this site"), this, &LocationInformationWidget::mergeIntoSelectedDiveSite);
		contextMenu.exec(ctx->globalPos());
		return true;
	}
	return false;
}

void LocationInformationWidget::enableLocationButtons(bool enable)
{
	ui.geoCodeButton->setEnabled(enable);
}

void LocationInformationWidget::mergeSelectedDiveSites()
{
	if (!diveSite)
		return;

	const QModelIndexList selection = ui.diveSiteListView->selectionModel()->selectedIndexes();
	QVector<dive_site *> selected_dive_sites;
	selected_dive_sites.reserve(selection.count());
	for (const QModelIndex &idx: selection) {
		dive_site *ds = idx.data(LocationInformationModel::DIVESITE_ROLE).value<dive_site *>();
		if (ds)
			selected_dive_sites.push_back(ds);
	}
	Command::mergeDiveSites(diveSite, selected_dive_sites);
}

void LocationInformationWidget::mergeIntoSelectedDiveSite()
{
	if (!diveSite)
		return;

	const QModelIndexList selection = ui.diveSiteListView->selectionModel()->selectedIndexes();
	if (selection.count() != 1)
		return;

	dive_site *selected_dive_site = selection[0].data(LocationInformationModel::DIVESITE_ROLE).value<dive_site *>();
	if (!selected_dive_site)
		return;

	QVector<dive_site *> dive_sites;
	dive_sites.push_back(diveSite);
	Command::mergeDiveSites(selected_dive_site, dive_sites);
}

// If we can't parse the coordinates, inform the user with a visual clue
void LocationInformationWidget::coordinatesSetWarning(bool warn)
{
	QPalette palette;
	if (warn) {
		palette.setColor(QPalette::Base, REDORANGE1_MED_TRANS);
		palette.setColor(QPalette::Text, WHITE1);
	} else {
		ui.diveSiteCoordinates->setToolTip(QString());
	}
	ui.diveSiteCoordinates->setPalette(palette);
}

// Fill every field from the site being edited, or clear them if there is none.
void LocationInformationWidget::updateLabels()
{
	if (!diveSite) {
		clearLabels();
		return;
	}
	if (!diveSite->name.empty())
		ui.diveSiteName->setText(QString::fromStdString(diveSite->name));
	else
		ui.diveSiteName->clear();
	std::string country = taxonomy_get_country(diveSite->taxonomy);
	if (!country.empty())
		ui.diveSiteCountry->setText(QString::fromStdString(country));
	else
		ui.diveSiteCountry->clear();
	if (!diveSite->description.empty())
		ui.diveSiteDescription->setText(QString::fromStdString(diveSite->description));
	else
		ui.diveSiteDescription->clear();
	if (!diveSite->notes.empty())
		ui.diveSiteNotes->setPlainText(QString::fromStdString(diveSite->notes));
	else
		ui.diveSiteNotes->clear();
	if (has_location(&diveSite->location))
		ui.diveSiteCoordinates->setText(printGPSCoords(&diveSite->location));
	else
		ui.diveSiteCoordinates->clear();
	coordinatesSetWarning(false);

	ui.locationTags->setText(QString::fromStdString(taxonomy_get_location_tags(diveSite->taxonomy, false)));
	updateRef();
}

// AI-generated (Claude)
// Show the site's community link, and offer to open it or, if there is
// none, to add the site to OpenStreetMap. A linked site can also be compared with
// the community site, to choose whose name and position to keep. With
// keepText, only the buttons change: the field keeps what the user typed.
void LocationInformationWidget::updateRef(bool keepText)
{
	if (!keepText)
		refSetWarning(false);
#ifdef MAP_SUPPORT
	const bool linked = diveSite && !diveSite->ref.empty();
	ui.diveSiteCompareButton->setVisible(linked);
	// "Open" and "Compare…" together take about the room of "Add to
	// OpenStreetMap…", so the fields beside them don't jump.
	ui.diveSiteRefButton->setMinimumWidth(linked ? 0 : addButtonWidth);
#endif
	if (!diveSite) {
		ui.diveSiteRef->clear();
		ui.diveSiteRefButton->setText(tr("Add to OpenStreetMap…"));
		ui.diveSiteRefButton->setEnabled(false);
		return;
	}
	if (!keepText)
		ui.diveSiteRef->setText(QString::fromStdString(diveSite->ref));
	if (diveSite->ref.empty()) {
		ui.diveSiteRefButton->setText(tr("Add to OpenStreetMap…"));
		ui.diveSiteRefButton->setToolTip(diveSite->has_gps_location() ?
			tr("Show what would be sent, then open a web page that adds this site to OpenStreetMap") :
			tr("Give the site coordinates first"));
		ui.diveSiteRefButton->setEnabled(diveSite->has_gps_location());
	} else {
		ui.diveSiteRefButton->setText(tr("Open"));
		ui.diveSiteRefButton->setToolTip(tr("Open the community site's page"));
		ui.diveSiteRefButton->setEnabled(true);
	}
}

// AI-generated (Claude)
// Mark the community site field when its text can't be read as a link.
void LocationInformationWidget::refSetWarning(bool warn)
{
	QPalette palette;
	if (warn) {
		palette.setColor(QPalette::Base, REDORANGE1_MED_TRANS);
		palette.setColor(QPalette::Text, WHITE1);
		ui.diveSiteRef->setToolTip(tr("Paste the site's OpenStreetMap node, such as node/123, or its openstreetmap.org address"));
	} else {
		ui.diveSiteRef->setToolTip(tr("The community site this is, e.g. osm:node/123 for a node in OpenStreetMap"));
	}
	ui.diveSiteRef->setPalette(palette);
}

void LocationInformationWidget::unitsChanged()
{
	if (prefs.units.length == units::METERS) {
		ui.diveSiteDistanceUnits->setText("m");
		ui.diveSiteDistance->setText(QString::number(lrint(closeDistance / 1000.0)));
	} else {
		ui.diveSiteDistanceUnits->setText("ft");
		ui.diveSiteDistance->setText(QString::number(lrint(mm_to_feet(closeDistance))));
	}
}

// Update the field that changed, e.g. after an undo, if it is the site being
// edited.
void LocationInformationWidget::diveSiteChanged(struct dive_site *ds, int field)
{
	if (diveSite != ds)
		return; // A different dive site was changed -> do nothing.
	switch (field) {
	case LocationInformationModel::NAME:
		ui.diveSiteName->setText(QString::fromStdString(diveSite->name));
		return;
	case LocationInformationModel::DESCRIPTION:
		ui.diveSiteDescription->setText(QString::fromStdString(diveSite->description));
		return;
	case LocationInformationModel::NOTES:
		ui.diveSiteNotes->setText(QString::fromStdString(diveSite->notes));
		return;
	case LocationInformationModel::TAXONOMY:
		ui.diveSiteCountry->setText(QString::fromStdString(taxonomy_get_country(diveSite->taxonomy)));
		ui.locationTags->setText(QString::fromStdString(taxonomy_get_location_tags(diveSite->taxonomy, false)));
		return;
	case LocationInformationModel::REF:
		updateRef();
		return;
	case LocationInformationModel::LOCATION:
		updateRef(true); // the button needs a position
		filter_model.setCoordinates(diveSite->location);
		if (has_location(&diveSite->location)) {
			enableLocationButtons(true);
			ui.diveSiteCoordinates->setText(printGPSCoords(&diveSite->location));
		} else {
			enableLocationButtons(false);
			ui.diveSiteCoordinates->clear();
		}
		coordinatesSetWarning(false);
		return;
	default:
		return;
	}
}

// Empty every field.
void LocationInformationWidget::clearLabels()
{
	ui.diveSiteName->clear();
	ui.diveSiteCountry->clear();
	ui.diveSiteDescription->clear();
	ui.diveSiteNotes->clear();
	ui.diveSiteCoordinates->clear();
	coordinatesSetWarning(false);
	ui.locationTags->clear();
	updateRef();
}

// Parse GPS text into location_t
static location_t parseGpsText(const QString &text)
{
	double lat, lon;
	if (parseGpsText(text.trimmed(), &lat, &lon))
		return create_location(lat, lon);
	return location_t();
}

// Check if GPS text is parseable
static bool validateGpsText(const QString &textIn)
{
	double lat, lon;
	QString text = textIn.trimmed();
	return text.isEmpty() || parseGpsText(text.trimmed(), &lat, &lon);
}

// AI-generated (Claude)
// Explain why GPS text is not accepted, or return an empty string if it is.
static QString gpsTextProblem(const QString &textIn)
{
	double lat, lon;
	QString text = textIn.trimmed();
	if (text.isEmpty() || parseGpsText(text, &lat, &lon))
		return QString();
	if (!parseGpsTextUnchecked(text, &lat, &lon))
		return LocationInformationWidget::tr("These coordinates cannot be read. Enter the latitude, then the longitude, e.g. 48.8584, 2.2945");
	// Only suggest a swap when it would give a real location. Plain decimal
	// numbers like that are swapped by parseGpsText() and never get here;
	// with degrees or N/S/E/W the user has to swap them.
	if (std::fabs(lat) > 90.0 && gpsCoordinatesInRange(lon, lat))
		return LocationInformationWidget::tr("The latitude must be between -90 and 90. Are the latitude and longitude the wrong way round?");
	if (std::fabs(lat) > 90.0)
		return LocationInformationWidget::tr("The latitude must be between -90 and 90.");
	return LocationInformationWidget::tr("The longitude must be between -180 and 180.");
}

void LocationInformationWidget::diveSiteDeleted(struct dive_site *ds, int)
{
	// If the currently edited dive site was removed under our feet, close the widget.
	// This will reset the dangling pointer.
	if (ds && ds == diveSite)
		acceptChanges();
}

void LocationInformationWidget::acceptChanges()
{
	closeDistance = 0;

	MainWindow::instance()->diveList->setEnabled(true);
	MainWindow::instance()->setEnabledToolbar(true);
	MainWindow::instance()->enterPreviousState();
	DiveFilter::instance()->stopFilterDiveSites();

	// Subtlety alert: diveSite must be cleared *after* exiting the dive-site mode.
	// Exiting dive-site mode removes the focus from the active widget and
	// thus fires the corresponding editingFinished signal, which in turn creates
	// an undo-command. To set an undo-command, the widget has to know the
	// currently edited dive-site.
	diveSite = nullptr;
}

void LocationInformationWidget::initFields(dive_site *ds)
{
	diveSite = ds;
	if (ds) {
		filter_model.set(ds, ds->location);
		updateLabels();
		enableLocationButtons(ds->has_gps_location());
		DiveFilter::instance()->startFilterDiveSites(std::vector<dive_site *>{ ds });
		filter_model.invalidate();
	} else {
		filter_model.set(0, location_t());
		clearLabels();
	}

	unitsChanged();
}

void LocationInformationWidget::on_GPSbutton_clicked()
{
	QFileInfo finfo(QString::fromStdString(system_default_directory()));
	QString fileName = QFileDialog::getOpenFileName(this,
							tr("Select GPS file to open"),
							finfo.absolutePath(),
							tr("GPS files (*.gpx *.GPX)"));
	if (fileName.isEmpty())
		return;

	ImportGPS GPSDialog(this, fileName, &ui); // Create a GPS import QDialog
	GPSDialog.coords.start_dive = current_dive->when; // initialise
	GPSDialog.coords.end_dive = current_dive->endtime();
	if (getCoordsFromGPXFile(&GPSDialog.coords, fileName) == 0) { // Get coordinates from GPS file
		GPSDialog.updateUI();         // If successful, put results in Dialog
		if (!GPSDialog.exec())        // and show QDialog
			return;
	}
}

void LocationInformationWidget::on_diveSiteCoordinates_editingFinished()
{
	if (diveSite && validateGpsText(ui.diveSiteCoordinates->text()))
		Command::editDiveSiteLocation(diveSite, parseGpsText(ui.diveSiteCoordinates->text()));
}

// While the coordinates are typed, mark the field if they would not be
// accepted, and say why in its tooltip.
void LocationInformationWidget::on_diveSiteCoordinates_textEdited(const QString &s)
{
	QString problem = gpsTextProblem(s);
	coordinatesSetWarning(!problem.isEmpty());
	ui.diveSiteCoordinates->setToolTip(problem);
}

void LocationInformationWidget::on_diveSiteCountry_editingFinished()
{
	if (diveSite)
		Command::editDiveSiteCountry(diveSite, ui.diveSiteCountry->text());
}

void LocationInformationWidget::on_diveSiteDescription_editingFinished()
{
	if (diveSite)
		Command::editDiveSiteDescription(diveSite, ui.diveSiteDescription->text());
}

void LocationInformationWidget::on_diveSiteName_editingFinished()
{
	if (diveSite)
		Command::editDiveSiteName(diveSite, ui.diveSiteName->text());
}

void LocationInformationWidget::on_diveSiteNotes_editingFinished()
{
	if (diveSite)
		Command::editDiveSiteNotes(diveSite, ui.diveSiteNotes->toPlainText());
}

// AI-generated (Claude)
// Link the site to what was pasted, e.g. "node/123" or an openstreetmap.org
// address, at once; or unlink it if the field was cleared. Text that can't
// be read as a link is left marked, and the link stays as it was.
void LocationInformationWidget::on_diveSiteRef_editingFinished()
{
	if (!diveSite)
		return;
	QString text = ui.diveSiteRef->text().trimmed();
	std::string ref = community_ref_from_text(text.toStdString());
	if (!text.isEmpty() && ref.empty()) {
		refSetWarning(true);
		return;
	}
	// The link as it was, e.g. after Enter in a field that wasn't changed:
	// nothing to do, and another site with the same link keeps it.
	if (ref == diveSite->ref) {
		updateRef();
		return;
	}
	const bool linked = !ref.empty();
	// A community site is linked to only one site: ask before taking the
	// link from another. The field would lose focus to the question and
	// finish editing again, so it is quiet meanwhile.
	const dive_site *other = linked ? divelog.sites.get_by_ref(ref) : nullptr;
	if (other && other != diveSite) {
		QSignalBlocker quiet(ui.diveSiteRef);
		dive_site *asked = diveSite;
		QMessageBox box(this);
		box.setIcon(QMessageBox::Question);
		box.setWindowTitle(tr("Community site"));
		box.setTextFormat(Qt::PlainText); // site names, never markup
		box.setText(tr("Your site “%1” is already linked to %2. A community site can be linked to only one of "
			       "your sites. Move the link to “%3”?")
			    .arg(QString::fromStdString(other->name), QString::fromStdString(ref), QString::fromStdString(diveSite->name)));
		QPushButton *move = box.addButton(tr("Move the link"), QMessageBox::AcceptRole);
		box.addButton(QMessageBox::Cancel);
		box.exec();
		// The page may show another site, or none, by now.
		if (box.clickedButton() != move || diveSite != asked) {
			updateRef(); // show the link as it was
			return;
		}
	}
	Command::editDiveSiteRef(diveSite, ref);
	updateRef(); // show the link as stored, e.g. "osm:node/123"
#ifdef MAP_SUPPORT
	// A new link: offer the community site's name and position, once the
	// field has finished losing focus. Nothing is offered for a site that
	// no source has yet, such as one just added to OpenStreetMap.
	if (linked) {
		QPointer<LocationInformationWidget> self(this);
		dive_site *ds = diveSite;
		QTimer::singleShot(0, this, [self, ds]() {
			if (self && self->diveSite == ds)
				CommunitySiteCompare::offer(self, ds, false);
		});
	}
#endif
}

// AI-generated (Claude)
// Compare the site with the community site it is linked to, and take what
// the diver ticks.
void LocationInformationWidget::on_diveSiteCompareButton_clicked()
{
#ifdef MAP_SUPPORT
	CommunitySiteCompare::offer(this, diveSite, true);
#endif
}

// AI-generated (Claude)
// While a link is typed or pasted, mark it if it can't be read.
void LocationInformationWidget::on_diveSiteRef_textEdited(const QString &s)
{
	QString text = s.trimmed();
	refSetWarning(!text.isEmpty() && community_ref_from_text(text.toStdString()).empty());
}

// AI-generated (Claude)
// With a link: open the community site's page. Without: show what would be
// sent to OSM-divespot, then open it to add the site to OpenStreetMap.
void LocationInformationWidget::on_diveSiteRefButton_clicked()
{
	if (!diveSite)
		return;
#ifdef MAP_SUPPORT
	if (!diveSite->ref.empty()) {
		QString url = QString::fromStdString(community_ref_osm_url(diveSite->ref));
		if (url.isEmpty()) {
			const CommunitySiteModel::Site *site = CommunitySiteModel::instance()->find(QString::fromStdString(diveSite->ref));
			if (site)
				url = site->url;
		}
		if (url.isEmpty()) {
			// The link comes from the log, which may come from anywhere: never markup.
			QMessageBox box(QMessageBox::Information, tr("Community site"),
					tr("Subsurface doesn't know a web page for %1. Its source may be turned off in the preferences.")
					.arg(QString::fromStdString(diveSite->ref)), QMessageBox::Ok, this);
			box.setTextFormat(Qt::PlainText);
			box.exec();
		} else
			QDesktopServices::openUrl(QUrl(url));
		return;
	}
	CommunitySiteShareDialog dialog(*diveSite, this);
	if (dialog.exec() == QDialog::Accepted)
		QDesktopServices::openUrl(dialog.link());
#endif
}

void LocationInformationWidget::on_diveSiteDistance_textChanged(const QString &s)
{
	bool ok;
	uint64_t d = s.toLongLong(&ok);
	if (!ok)
		d = 0;
	closeDistance = prefs.units.length == units::METERS ? d * 1000 : feet_to_mm(d);
	filter_model.setDistance(closeDistance);
}

void LocationInformationWidget::reverseGeocode()
{
	dive_site *ds = diveSite; /* Save local copy; possibility of user closing the widget while reverseGeoLookup is running (see #2930) */
	location_t location = parseGpsText(ui.diveSiteCoordinates->text());
	if (!ds || !has_location(&location))
		return;
	taxonomy_data taxonomy = reverseGeoLookup(location.lat, location.lon);
	if (ds != diveSite)
		return;
	// This call transfers ownership of the taxonomy memory into an EditDiveSiteTaxonomy object
	Command::editDiveSiteTaxonomy(ds, taxonomy);
}

DiveLocationFilterProxyModel::DiveLocationFilterProxyModel(QObject *)
{
}

void DiveLocationFilterProxyModel::setFilter(const QString &filterIn)
{
	filter = filterIn;
	invalidate();
	sort(LocationInformationModel::NAME);
}

void DiveLocationFilterProxyModel::setCurrentLocation(location_t loc)
{
	currentLocation = loc;
	sort(LocationInformationModel::NAME);
}

// Which rows the site search shows: the "new site" rows only once something is
// typed, then sites whose name contains the text.
bool DiveLocationFilterProxyModel::filterAcceptsRow(int source_row, const QModelIndex&) const
{
	// We don't want to show the first two entries (add dive site with that name)
	// if there is no filter text.
	if (filter.isEmpty() && source_row <= 1)
		return false;

	if (source_row == 0)
		return true;

	// Community sites were chosen by name already.
	if (source_row >= static_cast<const DiveLocationModel *>(sourceModel())->firstCommunityRow())
		return true;

	QString sourceString = sourceModel()->index(source_row, LocationInformationModel::NAME).data(Qt::DisplayRole).toString();
	return sourceString.contains(filter, Qt::CaseInsensitive);
}

// Order the user's sites by distance from the dive, or by name; the special
// rows keep their places.
bool DiveLocationFilterProxyModel::lessThan(const QModelIndex &source_left, const QModelIndex &source_right) const
{
	// The first two entries are special - we never want to change their order.
	// Nor do community sites, which come last, in the order they were offered.
	int firstCommunity = static_cast<const DiveLocationModel *>(sourceModel())->firstCommunityRow();
	if (source_left.row() <= 1 || source_right.row() <= 1 ||
	    source_left.row() >= firstCommunity || source_right.row() >= firstCommunity)
		return source_left.row() < source_right.row();

	// If there is a current location, sort by that - otherwise use the provided column
	if (has_location(&currentLocation)) {
		// The dive sites are -2 because of the first two synthetic items.
		auto loc1 = (divelog.sites)[source_left.row() - 2]->location;
		auto loc2 = (divelog.sites)[source_right.row() - 2]->location;
		return get_distance(loc1, currentLocation) < get_distance(loc2, currentLocation);
	}
	return source_left.data().toString().compare(source_right.data().toString(), Qt::CaseInsensitive) < 0;
}

DiveLocationModel::DiveLocationModel(QObject *)
{
	resetModel();
}

void DiveLocationModel::resetModel()
{
	beginResetModel();
	endResetModel();
}

// The two "new site" rows, then the user's sites, then any community sites.
QVariant DiveLocationModel::data(const QModelIndex &index, int role) const
{
	static const QIcon plusIcon(":list-add-icon");

	if (index.row() < 0 || index.row() >= rowCount())
		return QVariant();

	// AI-generated (Claude)
	if (index.row() >= firstCommunityRow()) {
		const CommunityRow &row = community[index.row() - firstCommunityRow()];
		if (index.column() == LocationInformationModel::DIVESITE)
			return QVariant::fromValue<dive_site *>(nullptr);
		switch (role) {
		case Qt::DisplayRole:
			return row.name;
		case Qt::ToolTipRole:
			return row.detail;
		case Qt::DecorationRole:
			return row.icon;
		case LocationInformationModel::COMMUNITY_REF_ROLE:
			return row.ref;
		}
		return QVariant();
	}

	if (index.row() <= 1) { // two special cases.
		if (index.column() == LocationInformationModel::DIVESITE)
			return QVariant::fromValue<dive_site *>(nullptr);
		switch (role) {
		case Qt::DisplayRole:
			return new_ds_value[index.row()];
		case Qt::ToolTipRole:
			return tr("Create a new dive site with this name");
		case Qt::DecorationRole:
			return plusIcon;
		}
		return QVariant();
	}

	// The dive sites are -2 because of the first two items.
	const auto &ds = (divelog.sites)[index.row() - 2];
	return LocationInformationModel::getDiveSiteData(*ds, index.column(), role);
}

int DiveLocationModel::columnCount(const QModelIndex&) const
{
	return LocationInformationModel::COLUMNS;
}

// The two "new site" rows, the user's sites, then any community sites.
int DiveLocationModel::rowCount(const QModelIndex&) const
{
	return firstCommunityRow() + (int)community.size();
}

// AI-generated (Claude)
// The row of the first community site, just after the user's own sites.
int DiveLocationModel::firstCommunityRow() const
{
	return (int)divelog.sites.size() + 2;
}

// AI-generated (Claude)
// Offer these community sites after the user's own, if they changed.
void DiveLocationModel::setCommunityRows(std::vector<CommunityRow> rows)
{
	// Typing usually leaves them as they were; then keep the list, and the
	// row chosen in it, as it is.
	if (std::equal(rows.begin(), rows.end(), community.begin(), community.end(),
		       [](const CommunityRow &a, const CommunityRow &b) {
			       return a.ref == b.ref && a.name == b.name && a.detail == b.detail && a.colour == b.colour;
		       }))
		return;
	beginResetModel();
	community = std::move(rows);
	endResetModel();
}

Qt::ItemFlags DiveLocationModel::flags(const QModelIndex &index) const
{
	// This is crazy: If an entry is not marked as editable, the QListView
	// (or rather the QAbstractItemView base class) clears the WA_InputMethod
	// flag, which means that key-composition events are disabled. This
	// breaks composition as long as the popup is open. Therefore,
	// make all items editable.
	return QAbstractItemModel::flags(index) | Qt::ItemIsEditable;
}

bool DiveLocationModel::setData(const QModelIndex &index, const QVariant &value, int)
{
	if (!index.isValid())
		return false;
	if (index.row() > 1)
		return false;

	new_ds_value[index.row()] = value.toString();

	dataChanged(index, index);
	return true;
}

DiveLocationLineEdit::DiveLocationLineEdit(QWidget *parent) : QLineEdit(parent),
							      proxy(new DiveLocationFilterProxyModel),
							      model(new DiveLocationModel),
							      view(new DiveLocationListView),
							      currDs(nullptr)
{
	proxy->setSourceModel(model);
	proxy->setFilterKeyColumn(LocationInformationModel::NAME);

	view->setModel(proxy);
	view->setModelColumn(LocationInformationModel::NAME);
	view->setItemDelegate(&delegate);
	view->setEditTriggers(QAbstractItemView::NoEditTriggers);
	view->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
	view->setSelectionBehavior(QAbstractItemView::SelectRows);
	view->setSelectionMode(QAbstractItemView::SingleSelection);
	view->setParent(0, Qt::Popup);
	view->installEventFilter(this);
	view->setFocusPolicy(Qt::NoFocus);
	view->setFocusProxy(this);
	view->setMouseTracking(true);

	connect(this, &QLineEdit::textEdited, this, &DiveLocationLineEdit::setTemporaryDiveSiteName);
	connect(view, &QAbstractItemView::activated, this, &DiveLocationLineEdit::itemActivated);
	connect(view, &QAbstractItemView::entered, this, &DiveLocationLineEdit::entered);
	connect(view, &DiveLocationListView::currentIndexChanged, this, &DiveLocationLineEdit::currentChanged);
}

bool DiveLocationLineEdit::eventFilter(QObject *, QEvent *e)
{
	if (e->type() == QEvent::KeyPress) {
		QKeyEvent *keyEv = (QKeyEvent *)e;

		if (keyEv->key() == Qt::Key_Escape) {
			view->hide();
			return true;
		}

		if (keyEv->key() == Qt::Key_Return ||
		    keyEv->key() == Qt::Key_Enter) {
#if __APPLE__
			// for some reason it seems like on a Mac hitting return/enter
			// doesn't call 'activated' for that index. so let's do it manually
			if (view->currentIndex().isValid())
				itemActivated(view->currentIndex());
#endif
			view->hide();
			return false;
		}

		if (keyEv->key() == Qt::Key_Tab) {
			itemActivated(view->currentIndex());
			view->hide();
			return false;
		}
		event(e);
	} else if (e->type() == QEvent::MouseButtonPress) {
		if (!view->underMouse()) {
			view->hide();
			return true;
		}
	} else if (e->type() == QEvent::InputMethod) {
		inputMethodEvent(static_cast<QInputMethodEvent *>(e));
	}

	return false;
}

void DiveLocationLineEdit::focusOutEvent(QFocusEvent *ev)
{
	if (!view->isVisible())
		QLineEdit::focusOutEvent(ev);
}

// A site was chosen from the list: remember it, put its name in the field and
// say so.
void DiveLocationLineEdit::itemActivated(const QModelIndex &index)
{
	// E.g. Tab with nothing chosen in the list, or after the list was refilled.
	if (!index.isValid())
		return;
	QModelIndex idx = index;
	if (index.column() == LocationInformationModel::DIVESITE)
		idx = index.model()->index(index.row(), LocationInformationModel::NAME);

	// Synthetic rows return nullptr for the dive site column; a real site returns its pointer.
	// A null ds signals that a new site should be created from the entered text.
	dive_site *ds = index.model()->index(index.row(), LocationInformationModel::DIVESITE)
			    .data().value<dive_site *>();
	currDs = ds;
	// A community site: the dive gets a site linked to it.
	currRef = idx.data(LocationInformationModel::COMMUNITY_REF_ROLE).toString();
	currRefName = idx.data().toString();
	setText(idx.data().toString());
	if (view->isVisible())
		view->hide();
	emit diveSiteSelected();
}

void DiveLocationLineEdit::refreshDiveSiteCache()
{
	model->resetModel();
}

static struct dive_site *get_dive_site_name_start_which_str(const QString &str)
{
	for (const auto &ds: divelog.sites) {
		QString dsName = QString::fromStdString(ds->name);
		if (dsName.toLower().startsWith(str.toLower()))
			return ds.get();
	}
	return nullptr;
}

// Fill the list for what has been typed: the "new site" rows, the user's
// matching sites and any matching community sites, and show it.
void DiveLocationLineEdit::setTemporaryDiveSiteName(const QString &name)
{
	// This function fills the first two entries with potential names of
	// a dive site to be generated. The first entry is simply the entered
	// text. The second entry is the first known dive site name starting
	// with the entered text.
	QModelIndex i0 = model->index(0, LocationInformationModel::NAME);
	QModelIndex i1 = model->index(1, LocationInformationModel::NAME);
	model->setData(i0, name);

	// Note: if i1_name stays empty, the line will automatically
	// be filtered out by the proxy filter, as it does not contain
	// the user entered text.
	QString i1_name;
	const QString trimmed = name.trimmed();
	if (struct dive_site *ds = get_dive_site_name_start_which_str(trimmed)) {
		const QString closestName = QString::fromStdString(ds->name);
		const bool exactMatch = !trimmed.isEmpty() &&
					QString::compare(trimmed, closestName, Qt::CaseInsensitive) == 0;
		if (!exactMatch)
			i1_name = closestName;
	}
	model->setData(i1, i1_name);
	// The user's sites and the community sites are matched against the same
	// text, so a community site left out for a user's site linked to it is
	// left out only when that site is listed.
	updateCommunityRows(trimmed);
	proxy->setFilter(trimmed);
	fixPopupPosition();
	if (!view->isVisible()) {
		view->show();
		// TODO: For some reason the show() call clears this flag,
		// which breaks key composition. Find the real cause for
		// this strange behavior!
		view->setAttribute(Qt::WA_InputMethodEnabled);
	}
}

// Typing forgets the site chosen from the list; Up and Down open the list.
void DiveLocationLineEdit::keyPressEvent(QKeyEvent *ev)
{
	const QString before = text();
	const int key = ev->key();
	QLineEdit::keyPressEvent(ev);
	const bool textChanged = (text() != before);
	if (key == Qt::Key_Escape) {
		view->hide();
	} else if (key == Qt::Key_Up || key == Qt::Key_Down) {
		showPopup();
	} else if (textChanged) {
		currDs = nullptr;
		currRef.clear();
	}
}

// AI-generated (Claude)
// A dot in a community source's colour, as the map draws its sites.
#ifdef MAP_SUPPORT
static QIcon communityDot(const QString &colour)
{
	QPixmap pixmap(20, 20);
	pixmap.fill(Qt::transparent);
	QPainter painter(&pixmap);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(QPen(Qt::white, 1.5));
	painter.setBrush(QColor(colour));
	painter.drawEllipse(QRectF(4.5, 4.5, 11, 11));
	return QIcon(pixmap);
}
#endif

#ifdef MAP_SUPPORT
// AI-generated (Claude)
// How well a name matches what was typed: 0 if it starts with it, 1 if one
// of its words does, 2 if it only contains it.
static int matchRank(const QString &name, const QString &text)
{
	if (name.startsWith(text, Qt::CaseInsensitive))
		return 0;
	static const QRegularExpression wordStart("[\\s\\-(]+");
	for (const QString &word: name.split(wordStart, SKIP_EMPTY)) {
		if (word.startsWith(text, Qt::CaseInsensitive))
			return 1;
	}
	return 2;
}
#endif

// AI-generated (Claude)
// Offer community sites whose name contains text, after the user's own
// sites: the best matches first and, among those, the nearest to the dive
// if it has a position. Sites the user already has a site linked to are
// left out, as that site is offered instead, unless the user renamed it so
// that it no longer matches. Nothing is offered for less than two letters.
void DiveLocationLineEdit::updateCommunityRows(const QString &text)
{
	std::vector<DiveLocationModel::CommunityRow> rows;
#ifdef MAP_SUPPORT
	const size_t maxOffered = 8;
	if (text.size() >= 2) {
		std::vector<const CommunitySiteModel::Site *> found =
			CommunitySiteModel::instance()->pickableMatching(text);
		// A linked site of the user's is offered instead, unless the user
		// renamed it so that it doesn't match. The log's links are looked
		// up once, not once for each match: a common pair of letters can
		// match thousands of sites. The first site with a link is the one
		// get_by_ref() would find.
		std::unordered_map<std::string, const dive_site *> linkedSites;
		for (const auto &ds: divelog.sites) {
			if (!ds->ref.empty())
				linkedSites.emplace(ds->ref, ds.get());
		}
		// A site without a name would leave the field empty, which means
		// no site at all.
		found.erase(std::remove_if(found.begin(), found.end(), [&text, &linkedSites](const CommunitySiteModel::Site *site) {
				    if (site->name.isEmpty())
					    return true;
				    auto it = linkedSites.find(site->ref.toStdString());
				    return it != linkedSites.end() && QString::fromStdString(it->second->name).contains(text, Qt::CaseInsensitive);
			    }), found.end());
		// Rank every match, then keep the best few: how well the name
		// matches, then how near it is. Each is worked out once.
		bool located = has_location(&currentLocation);
		struct Ranked {
			const CommunitySiteModel::Site *site;
			int rank;
			unsigned int distance;
		};
		std::vector<Ranked> ranked;
		ranked.reserve(found.size());
		for (const CommunitySiteModel::Site *site: found) {
			unsigned int distance = located ?
				get_distance(create_location(site->coordinate.latitude(), site->coordinate.longitude()), currentLocation) : 0;
			ranked.push_back({ site, matchRank(site->name, text), distance });
		}
		// Ties keep the order the sites were read in: the pointers are
		// into one vector.
		auto better = [](const Ranked &a, const Ranked &b) {
			if (a.rank != b.rank)
				return a.rank < b.rank;
			if (a.distance != b.distance)
				return a.distance < b.distance;
			return a.site < b.site;
		};
		size_t kept = std::min(maxOffered, ranked.size());
		std::partial_sort(ranked.begin(), ranked.begin() + kept, ranked.end(), better);
		for (size_t i = 0; i < kept; ++i) {
			const CommunitySiteModel::Site *site = ranked[i].site;
			QString detail = located ?
				tr("Community site from %1, %2 away").arg(site->sourceName, distance_string(ranked[i].distance)) :
				tr("Community site from %1").arg(site->sourceName);
			rows.push_back({ site->name, site->ref, detail, site->colour, communityDot(site->colour) });
		}
	}
#else
	Q_UNUSED(text);
#endif
	model->setCommunityRows(std::move(rows));
}

// AI-generated (Claude)
// The community site chosen in the list, e.g. "osm:node/123", or an empty
// string if the field holds anything else: a diver who picks a community site
// and then types another name gets a plain new site with that name.
QString DiveLocationLineEdit::currCommunityRef() const
{
	return text().trimmed() == currRefName.trimmed() ? currRef : QString();
}

void DiveLocationLineEdit::fixPopupPosition()
{
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
	const QRect screen = this->screen()->availableGeometry();
#else
	const QRect screen = QApplication::desktop()->availableGeometry(this);
#endif
	const int maxVisibleItems = 5;
	QPoint pos;
	int rh, w;
	int h = (view->sizeHintForRow(0) * std::min(maxVisibleItems, view->model()->rowCount()) + 3) + 3;
	QScrollBar *hsb = view->horizontalScrollBar();
	if (hsb && hsb->isVisible())
		h += view->horizontalScrollBar()->sizeHint().height();

	rh = height();
	pos = mapToGlobal(QPoint(0, height() - 2));
	w = width();

	if (w > screen.width())
		w = screen.width();
	if ((pos.x() + w) > (screen.x() + screen.width()))
		pos.setX(screen.x() + screen.width() - w);
	if (pos.x() < screen.x())
		pos.setX(screen.x());

	int top = pos.y() - rh - screen.top() + 2;
	int bottom = screen.bottom() - pos.y();
	h = std::max(h, view->minimumHeight());
	if (h > bottom) {
		h = std::min(std::max(top, bottom), h);
		if (top > bottom)
			pos.setY(pos.y() - h - rh + 2);
	}

	view->setGeometry(pos.x(), pos.y(), w, h);
	if (!view->currentIndex().isValid() && view->model()->rowCount()) {
		view->setCurrentIndex(view->model()->index(0, 1));
	}
}

// Show the dive's site, and remember where the dive was to sort the list by
// distance.
void DiveLocationLineEdit::setCurrentDiveSite(struct dive *d)
{
	currentLocation = location_t();
	currRef.clear();
	if (d) {
		currDs = d->dive_site;
		currentLocation = d->get_gps_location();
	} else {
		currDs = nullptr;
	}
	if (!currDs)
		clear();
	else
		setText(QString::fromStdString(currDs->name));
	proxy->setCurrentLocation(currentLocation);
	delegate.setCurrentLocation(currentLocation);
}

void DiveLocationLineEdit::showPopup()
{
	if (!view->isVisible())
		setTemporaryDiveSiteName(text());
}

void DiveLocationLineEdit::showAllSites()
{
	if (!view->isVisible()) {
		// By setting the "temporary dive site name" to the empty string,
		// all dive sites are shown sorted by distance from the site of
		// the current dive.
		setTemporaryDiveSiteName(QString());

		// By selecting the whole text, the user can immediately start
		// typing to activate the full-text filter.
		selectAll();
	}
}

struct dive_site *DiveLocationLineEdit::currDiveSite() const
{
	// If there is no text, this corresponds to the empty dive site
	return text().trimmed().isEmpty() ? nullptr : currDs;
}

DiveLocationListView::DiveLocationListView(QWidget *parent) : QListView(parent)
{
}

void DiveLocationListView::currentChanged(const QModelIndex &current, const QModelIndex &previous)
{
	QListView::currentChanged(current, previous);
	emit currentIndexChanged(current);
}

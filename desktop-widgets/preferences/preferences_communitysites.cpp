// SPDX-License-Identifier: GPL-2.0
// AI-generated (Claude)
#include "preferences_communitysites.h"
#include "desktop-widgets/tableview.h"
#include "qt-models/cleanertablemodel.h"
#include "qt-models/communitysitemodel.h"

#include <QApplication>
#include <QCheckBox>
#include <QColorDialog>
#include <QPainter>
#include <QComboBox>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSpinBox>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QTimer>
#include <QVBoxLayout>
#include <algorithm>

// The table's columns, in order. As in the cylinders table, the first holds
// the bin that removes its row.
// The name cell's data when the page filled it in from the source's file,
// rather than the user: it is saved as no name, so it follows the file.
static const int NameFromFileRole = Qt::UserRole + 1;

enum Column {
	ColumnRemove,
	ColumnShow,
	ColumnName,
	ColumnShortName,
	ColumnColour,
	ColumnKind,
	ColumnUrl,
	ColumnBranch,
	ColumnPath,
	ColumnFetched,
	ColumnCount
};

// Colors offered to new sources in turn, before the user picks their own.
static const char *const newColours[] = { "#c62828", "#2e7d32", "#6a1b9a", "#00838f", "#ad1457" };

// Lays out the page: what the feature is, the sources, and when to fetch.
PreferencesCommunitySites::PreferencesCommunitySites() :
	AbstractPreferencesWidget(tr("Dive sites"), QIcon(":globe-icon"), 8.5)
{
	QVBoxLayout *layout = new QVBoxLayout(this);

	QLabel *intro = new QLabel(tr("Community dive sites are sites that other divers have mapped. The map shows them "
				      "beside your own. Subsurface downloads each source whole, so nothing about your "
				      "dives is sent anywhere."));
	intro->setWordWrap(true);
	layout->addWidget(intro);
	showSites = new QCheckBox(tr("Show community dive sites on the map"));
	layout->addWidget(showSites);

	QLabel *sourcesHelp = new QLabel(tr("Each source is a GeoJSON file in a git repository. Sources of hints show "
					    "places still to map, as rings; they can't be used as a dive's site. "
					    "Click a color to change it."));
	sourcesHelp->setWordWrap(true);
	layout->addWidget(sourcesHelp);

	// The same table as the cylinders and weights: + in the title adds a
	// row, the bin in a row removes it.
	sources = new TableView;
	sources->setObjectName("communitySiteSources");
	sources->setTitle(tr("Sources"));
	sources->setBtnToolTip(tr("Add a source"));
	model = new QStandardItemModel(0, ColumnCount, sources);
	//: Column headings of the table of community dive site sources. "Short name" is the one the source's file gives itself, such as "osm", which starts the links to its sites. "Kind" is Sites or Hints. The first column, of bins, has none.
	model->setHorizontalHeaderLabels({ QString(), tr("Show"), tr("Name"), tr("Short name"), tr("Color"), tr("Kind"),
					   tr("Address"), tr("Branch"), tr("File"), tr("Last fetched") });
	sources->setModel(model);
	QTableView *view = sources->view();
	// TableView's own delegate gives every column one width, which would
	// undo the sizes below.
	view->setItemDelegate(new QStyledItemDelegate(view));
	view->verticalHeader()->hide();
	view->setIconSize(QSize(32, 16));
	view->setSelectionBehavior(QAbstractItemView::SelectRows);
	view->setSelectionMode(QAbstractItemView::SingleSelection);
	// Short columns fit their contents, the name fits its own up to a limit
	// (see fitNameColumn()), and the address, the longest, takes what's left.
	view->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
	view->horizontalHeader()->setSectionResizeMode(ColumnName, QHeaderView::Interactive);
	view->horizontalHeader()->setSectionResizeMode(ColumnUrl, QHeaderView::Stretch);
	view->setWordWrap(false);
	view->setTextElideMode(Qt::ElideMiddle);
	// A click, noted until the event is done: see activated below.
	connect(sources, &TableView::itemClicked, this, [this](const QModelIndex &index) {
		justClicked = true;
		cellClicked(index);
		// Cleared once the picker has closed and the click's own
		// activation, if any, has gone by.
		QTimer::singleShot(0, this, [this] { justClicked = false; });
	});
	// Enter on the color cell opens the picker too, and on a bin removes its
	// row, so the keyboard can do both. A double-click also activates, but
	// its first click has already done it; so does a single click, where the
	// system activates on one, right after the click itself.
	connect(view, &QTableView::activated, this, [this](const QModelIndex &index) {
		if (!justClicked && QApplication::mouseButtons() == Qt::NoButton &&
		    (index.column() == ColumnColour || index.column() == ColumnRemove))
			cellClicked(index);
	});
	// A source whose address, branch or file changed is another source, with
	// its own fetch history. The status columns changing is updateStatus
	// itself. A name the user types is theirs, no longer the file's.
	connect(model, &QStandardItemModel::itemChanged, this, [this](QStandardItem *item) {
		if (filling)
			return;
		if (item->column() == ColumnName) {
			item->setData(QVariant(), NameFromFileRole);
			item->setData(QVariant(), Qt::ForegroundRole);
		} else if (item->column() != ColumnFetched && item->column() != ColumnShortName) {
			updateStatus();
		}
	});
	connect(sources, &TableView::addButtonClicked, this, [this]() {
		int n = model->rowCount();
		// No name: once fetched, it takes the one its file gives.
		addRow({ QString(), QString(), "main", "sites.geojson",
			 newColours[n % (sizeof(newColours) / sizeof(newColours[0]))], false, true });
		updateStatus();
		sources->view()->selectRow(n);
		sources->edit(model->index(n, ColumnUrl));
	});
	layout->addWidget(sources);

	QHBoxLayout *buttons = new QHBoxLayout;
	QPushButton *defaults = new QPushButton(tr("Restore the default sources"));
	fetchNow = new QPushButton(tr("Save and fetch now"));
	buttons->addWidget(defaults);
	buttons->addStretch();
	buttons->addWidget(fetchNow);
	layout->addLayout(buttons);
	status = new QLabel;
	status->setWordWrap(true);
	status->setTextFormat(Qt::PlainText); // source names and git's messages aren't markup
	layout->addWidget(status);

	connect(defaults, &QPushButton::clicked, this, [this]() {
		setSources(qPrefCommunitySites::default_sources());
	});
	// Fetch what the table says, so save the page first, as the button says.
	connect(fetchNow, &QPushButton::clicked, this, [this]() {
		syncSettings();
		CommunitySiteModel::instance()->fetchNow();
	});
	connect(CommunitySiteModel::instance(), &CommunitySiteModel::fetchingChanged, this, &PreferencesCommunitySites::updateStatus);
	// A reload without a fetch, e.g. after Apply, can still change what the
	// status line says, such as which source has a short name. Not when the
	// map moves: that changes the rows, but not the sites read.
	connect(CommunitySiteModel::instance(), &CommunitySiteModel::sitesChanged, this, &PreferencesCommunitySites::updateStatus);
	connect(showSites, &QCheckBox::toggled, this, &PreferencesCommunitySites::updateStatus);

	QGroupBox *fetchBox = new QGroupBox(tr("Fetching"));
	QVBoxLayout *fetchLayout = new QVBoxLayout(fetchBox);
	fetchOnStart = new QCheckBox(tr("Fetch every source when Subsurface starts"));
	fetchLayout->addWidget(fetchOnStart);
	QHBoxLayout *periodLayout = new QHBoxLayout;
	periodLayout->addWidget(new QLabel(tr("Fetch again every")));
	fetchPeriod = new QSpinBox;
	fetchPeriod->setRange(0, 24 * 7);
	fetchPeriod->setSuffix(tr(" hours"));
	//: The fetch period of 0: sources are fetched only with "Save and fetch now", at the start if chosen, and once when new.
	fetchPeriod->setSpecialValueText(tr("only when asked"));
	periodLayout->addWidget(fetchPeriod);
	periodLayout->addStretch();
	fetchLayout->addLayout(periodLayout);
	layout->addWidget(fetchBox);
	layout->addStretch();
}

// Show the preferences as they are saved.
void PreferencesCommunitySites::refreshSettings()
{
	showSites->setChecked(qPrefCommunitySites::show());
	fetchOnStart->setChecked(qPrefCommunitySites::fetch_on_start());
	fetchPeriod->setValue(qPrefCommunitySites::fetch_period_hours());
	setSources(qPrefCommunitySites::sources());
}

// Save what the page shows. Rows without an address aren't sources yet, so
// they aren't kept.
void PreferencesCommunitySites::syncSettings()
{
	// Each change reads the sites again, and the model fetches what is due
	// once all the preferences, on every page, are saved. Hiding the sites
	// goes first, so that nothing is read for nothing.
	if (!showSites->isChecked())
		qPrefCommunitySites::set_show(false);
	std::vector<CommunitySiteSource> list = tableSources();
	list.erase(std::remove_if(list.begin(), list.end(), [](const CommunitySiteSource &s) { return s.url.isEmpty(); }), list.end());
	qPrefCommunitySites::set_sources(list);
	qPrefCommunitySites::set_fetch_on_start(fetchOnStart->isChecked());
	qPrefCommunitySites::set_fetch_period_hours(fetchPeriod->value());
	qPrefCommunitySites::set_show(showSites->isChecked());
}

// Fill the table with one row per source.
void PreferencesCommunitySites::setSources(const std::vector<CommunitySiteSource> &list)
{
	model->setRowCount(0);
	for (const CommunitySiteSource &source: list)
		addRow(source);
	updateStatus();
}

// A swatch of the colour, for its cell. An icon rather than the cell's
// background, so it still shows when the row is selected.
static QIcon swatch(const QColor &colour)
{
	QPixmap pixmap(32, 16);
	pixmap.fill(Qt::transparent);
	QPainter painter(&pixmap);
	painter.setRenderHint(QPainter::Antialiasing);
	painter.setPen(colour.darker(130));
	painter.setBrush(colour);
	painter.drawRoundedRect(QRectF(0.5, 0.5, 31, 15), 3, 3);
	return QIcon(pixmap);
}

// Show a color in its cell: only the swatch; the color's code is kept in
// the item's data and its tooltip. No color, or one that isn't, stays as it
// is, and the map uses the default; the swatch shows that.
static void setColour(QStandardItem *item, const QString &code, bool hints)
{
	QColor colour(code);
	item->setData(colour.isValid() ? colour.name() : QString(), Qt::UserRole);
	if (!colour.isValid())
		colour = QColor(hints ? "#e8710a" : "#1769aa");
	item->setIcon(swatch(colour));
	item->setToolTip(PreferencesCommunitySites::tr("%1. Click to choose another color").arg(colour.name()));
}

// A cell the user can't edit.
static QStandardItem *fixedItem()
{
	QStandardItem *item = new QStandardItem;
	item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable);
	return item;
}

// Add a row for one source. The colour cell shows the colour itself; the
// bin and last-fetched cells can't be edited. The caller updates the status
// once the row is complete.
void PreferencesCommunitySites::addRow(const CommunitySiteSource &source)
{
	// The view has to hear of the new row, so the model's signals aren't
	// blocked; a row that is only half filled in isn't a source yet.
	filling = true;
	int row = model->rowCount();
	model->insertRow(row);

	QStandardItem *remove = fixedItem();
	remove->setIcon(QIcon(trashIcon()));
	remove->setToolTip(tr("Remove this source"));
	remove->setData(tr("Remove this source"), Qt::AccessibleTextRole);
	model->setItem(row, ColumnRemove, remove);

	QStandardItem *showItem = fixedItem();
	showItem->setFlags(Qt::ItemIsUserCheckable | Qt::ItemIsEnabled | Qt::ItemIsSelectable);
	showItem->setCheckState(source.enabled ? Qt::Checked : Qt::Unchecked);
	model->setItem(row, ColumnShow, showItem);
	model->setItem(row, ColumnName, new QStandardItem(qPrefCommunitySites::shown_name(source.name)));
	// Set by the source's file, not here: see updateStatus().
	model->setItem(row, ColumnShortName, fixedItem());

	QStandardItem *colour = fixedItem();
	setColour(colour, source.colour, source.hints);
	model->setItem(row, ColumnColour, colour);

	model->setItem(row, ColumnKind, fixedItem());
	QComboBox *kind = new QComboBox;
	//: The kind of a source: one whose places are dive sites.
	kind->addItem(tr("Sites"));
	//: The kind of a source: one whose places are only hints of sites still to add to OpenStreetMap.
	kind->addItem(tr("Hints"));
	kind->setCurrentIndex(source.hints ? 1 : 0);
	sources->view()->setIndexWidget(model->index(row, ColumnKind), kind);
	// Hints have no short name to check, and a different default color.
	connect(kind, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this, colour](int index) {
		setColour(colour, colour->data(Qt::UserRole).toString(), index == 1);
		updateStatus();
	});

	QStandardItem *url = new QStandardItem(source.url);
	url->setToolTip(source.url);
	model->setItem(row, ColumnUrl, url);
	model->setItem(row, ColumnBranch, new QStandardItem(source.branch));
	model->setItem(row, ColumnPath, new QStandardItem(source.path));
	model->setItem(row, ColumnFetched, fixedItem());
	filling = false;
}

// The sources as the table shows them. A name filled in from the file is
// no name, and a default source's translated name is saved in English.
std::vector<CommunitySiteSource> PreferencesCommunitySites::tableSources() const
{
	std::vector<CommunitySiteSource> list;
	for (int row = 0; row < model->rowCount(); ++row) {
		const QComboBox *kind = qobject_cast<const QComboBox *>(sources->view()->indexWidget(model->index(row, ColumnKind)));
		const QStandardItem *name = model->item(row, ColumnName);
		list.push_back({
			name->data(NameFromFileRole).toBool() ? QString() : qPrefCommunitySites::saved_name(name->text().trimmed()),
			model->item(row, ColumnUrl)->text().trimmed(),
			model->item(row, ColumnBranch)->text().trimmed(),
			model->item(row, ColumnPath)->text().trimmed(),
			model->item(row, ColumnColour)->data(Qt::UserRole).toString(),
			kind && kind->currentIndex() == 1,
			model->item(row, ColumnShow)->checkState() == Qt::Checked
		});
	}
	return list;
}

// A click on a bin removes its row; a click on a color opens the color
// picker. Nothing is saved until the preferences are, or "Save and fetch
// now" is pressed.
void PreferencesCommunitySites::cellClicked(const QModelIndex &index)
{
	int row = index.row();
	if (index.column() == ColumnRemove) {
		model->removeRow(row);
		updateStatus();
		return;
	}
	if (index.column() != ColumnColour)
		return;
	QStandardItem *item = model->item(row, ColumnColour);
	const QComboBox *kind = qobject_cast<const QComboBox *>(sources->view()->indexWidget(model->index(row, ColumnKind)));
	QColor colour = QColorDialog::getColor(QColor(item->data(Qt::UserRole).toString()), this,
					       tr("Color for %1").arg(model->item(row, ColumnName)->text()));
	if (!colour.isValid())
		return;
	setColour(item, colour.name(), kind && kind->currentIndex() == 1);
}

// The name column fits the names, but no wider than about 20 characters,
// so that the address still shows; the user can drag it wider.
void PreferencesCommunitySites::fitNameColumn()
{
	QTableView *view = sources->view();
	view->resizeColumnToContents(ColumnName);
	int most = view->fontMetrics().horizontalAdvance(QLatin1Char('x')) * 20;
	if (view->columnWidth(ColumnName) > most)
		view->setColumnWidth(ColumnName, most);
}

// Show when each source was last fetched, its short name, any problems with
// it, or that a fetch is running. The cells change here, not by the user.
void PreferencesCommunitySites::updateStatus()
{
	CommunitySiteModel *sitesModel = CommunitySiteModel::instance();
	std::vector<CommunitySiteSource> list = tableSources();
	QStringList problems;
	filling = true;
	for (int row = 0; row < (int)list.size(); ++row) {
		QStandardItem *fetched = model->item(row, ColumnFetched);
		QDateTime last = CommunitySiteModel::lastFetched(list[row]);
		// Just the time for today, just the date before, to keep the column
		// narrow; the tooltip has both.
		if (last.isValid()) {
			QLocale locale;
			fetched->setText(last.date() == QDate::currentDate() ? locale.toString(last.time(), QLocale::ShortFormat)
									     : locale.toString(last.date(), QLocale::ShortFormat));
			fetched->setToolTip(locale.toString(last, QLocale::LongFormat));
		} else {
			fetched->setText(tr("Never"));
			fetched->setToolTip(QString());
		}
		// A source without a name goes by the one its file gives, shown in
		// grey; the user can type another.
		QStandardItem *nameItem = model->item(row, ColumnName);
		if (nameItem->text().trimmed().isEmpty() || nameItem->data(NameFromFileRole).toBool()) {
			QString fromFile = sitesModel->nameFromFile(list[row]);
			nameItem->setText(fromFile);
			nameItem->setData(fromFile.isEmpty() ? QVariant() : QVariant(true), NameFromFileRole);
			nameItem->setData(fromFile.isEmpty() ? QVariant() : QVariant(QColor(Qt::gray)), Qt::ForegroundRole);
			list[row].name = fromFile;
		}
		QString label = list[row].name.isEmpty() ? list[row].url : list[row].name;
		// The short name starts the links to the source's sites, so it comes
		// from its file; without one, or with another's, they can't be linked.
		std::optional<QString> shortName = sitesModel->shortName(list[row]);
		QStandardItem *shortNameItem = model->item(row, ColumnShortName);
		shortNameItem->setText(shortName ? *shortName : QString());
		shortNameItem->setToolTip(tr("Set by the source's file. The links to its sites in your log start with it."));
		if (shortName && !list[row].hints) {
			QString takenBy = sitesModel->shortNameTakenBy(list[row]);
			QString waitingFor = sitesModel->shortNameWaitingFor(list[row]);
			if (shortName->isEmpty())
				problems << tr("%1: its file gives no short name, so its sites can't be used for a dive.").arg(label);
			else if (!waitingFor.isEmpty())
				problems << tr("%1: its sites can be used for a dive once %2, above it in the list, has been fetched.")
						    .arg(label, waitingFor);
			else if (!takenBy.isEmpty())
				problems << tr("%1: %2 already has the short name “%3”, so its sites can't be used for a dive.")
						    .arg(label, takenBy, *shortName);
		}
		QString error = sitesModel->lastError(list[row]);
		if (!error.isEmpty()) {
			fetched->setText(tr("Failed"));
			problems << tr("%1: the last fetch failed (%2). The sites already fetched are still shown.").arg(label, error);
		}
	}
	filling = false;
	fitNameColumn();
	if (sitesModel->fetching())
		status->setText(tr("Fetching…"));
	else
		status->setText(problems.join("\n"));
	// Nothing is fetched while community sites are hidden.
	fetchNow->setEnabled(!sitesModel->fetching() && showSites->isChecked());
}

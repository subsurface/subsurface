// SPDX-License-Identifier: GPL-2.0
#include <QQmlContext>
#include <QQuickItem>
#include <QModelIndex>
#include <QTimer>

#include "mapwidget.h"
#include "core/divesite.h"
#include "core/errorhelper.h"
#include "core/selection.h"
#include "map-widget/qmlmapwidgethelper.h"
#include "qt-models/maplocationmodel.h"
#include "qt-models/divelocationmodel.h"
#include "commands/command.h"
#include "desktop-widgets/communitysitechoice.h"

static const QUrl urlMapWidget = QUrl(QStringLiteral("qrc:/qml/MapWidget.qml"));
static const QUrl urlMapWidgetError = QUrl(QStringLiteral("qrc:/qml/MapWidgetError.qml"));
static bool isReady = false;

#define CHECK_IS_READY_RETURN_VOID() \
	if (!isReady) return

MapWidget *MapWidget::m_instance = nullptr;

MapWidget::MapWidget(QWidget *parent) : QQuickWidget(parent)
{
	m_rootItem = nullptr;
	m_mapHelper = nullptr;
	m_centerTimer = new QTimer(this);
	m_centerTimer->setSingleShot(true);
	m_centerTimer->setInterval(50);
	setResizeMode(QQuickWidget::SizeRootObjectToView);
	connect(this, &QQuickWidget::statusChanged, this, &MapWidget::doneLoading);
	connect(&diveListNotifier, &DiveListNotifier::divesChanged, this, &MapWidget::divesChanged);
	connect(&diveListNotifier, &DiveListNotifier::dataReset, this, &MapWidget::reload);
	connect(&diveListNotifier, &DiveListNotifier::settingsChanged, this, &MapWidget::reload);
	// Previously triggered directly from DiveFilter; now driven via the
	// notifier to keep core code free of desktop-widget dependencies.
	connect(&diveListNotifier, &DiveListNotifier::diveSiteFilterModeChanged, this, &MapWidget::reload);
	connect(&diveListNotifier, &DiveListNotifier::filteredDiveSitesChanged, this, &MapWidget::setSelected);
	setSource(urlMapWidget);
}

// Once the map's QML has loaded, connect to its helper; if it failed, load the
// error page instead.
void MapWidget::doneLoading(QQuickWidget::Status status)
{
	// the default map widget QML failed; load the error QML.
	if (source() == urlMapWidget && status != QQuickWidget::Ready) {
		report_info("%s failed to load with status: %d", qPrintable(urlMapWidget.toString()), static_cast<int>(status));
		setSource(urlMapWidgetError);
		return;
	} else if (source() == urlMapWidgetError) { // the error QML finished loading.
		return;
	}

	isReady = true;
	m_rootItem = qobject_cast<QQuickItem *>(rootObject());
	m_mapHelper = rootObject()->findChild<MapWidgetHelper *>();
	connect(m_mapHelper, &MapWidgetHelper::selectedDivesChanged, this, &MapWidget::selectedDivesChanged);
	connect(m_mapHelper, &MapWidgetHelper::coordinatesChanged, this, &MapWidget::coordinatesChanged);
	connect(m_centerTimer, &QTimer::timeout, m_mapHelper, &MapWidgetHelper::centerOnSelectedDiveSite);
	// AI-generated (Claude): on the desktop, a community site's card can set the selected dives' site.
	m_mapHelper->setProperty("canUseCommunitySites", true);
	connect(m_mapHelper, &MapWidgetHelper::communitySiteChosen, this,
		[this](const QString &ref) { CommunitySiteChoice::useForSelectedDives(this, ref); });
	// And a flag's card can choose one of the user's own sites, or make one.
	// Queued, as this rebuilds the card that the click came from.
	connect(m_mapHelper, &MapWidgetHelper::ownSiteChosen, this,
		[](unsigned int uuid) { CommunitySiteChoice::useSiteForSelectedDives(uuid); }, Qt::QueuedConnection);
	connect(m_mapHelper, &MapWidgetHelper::newSiteWanted, this,
		[this](unsigned int uuid) { CommunitySiteChoice::makeSiteAtSamePlace(this, uuid); }, Qt::QueuedConnection);
	// Or link that site to a community site nearby.
	connect(m_mapHelper, &MapWidgetHelper::linkWanted, this,
		[this](unsigned int uuid, const QString &ref) { CommunitySiteChoice::linkSite(this, uuid, ref); }, Qt::QueuedConnection);
}

void MapWidget::centerOnDiveSite(struct dive_site *ds)
{
	CHECK_IS_READY_RETURN_VOID();
	m_mapHelper->centerOnDiveSite(ds);
}

void MapWidget::centerOnIndex(const QModelIndex& idx)
{
	CHECK_IS_READY_RETURN_VOID();
	dive_site *ds = idx.model()->index(idx.row(), LocationInformationModel::DIVESITE).data().value<dive_site *>();
	if (!ds || !ds->has_gps_location()) {
		if (isVisible())
			m_centerTimer->start();
		else
			m_pendingCenter = true;
	} else {
		m_centerTimer->stop();
		m_pendingCenter = false;
		centerOnDiveSite(ds);
	}
}

void MapWidget::reload()
{
	CHECK_IS_READY_RETURN_VOID();
	m_mapHelper->reloadMapLocations();
	if (isVisible())
		m_centerTimer->start();
	else
		m_pendingCenter = true;
}

bool MapWidget::editMode() const
{
	return isReady && m_mapHelper->editMode();
}

void MapWidget::setSelected(std::vector<dive_site *> divesites)
{
	CHECK_IS_READY_RETURN_VOID();
	m_mapHelper->setSelected(std::move(divesites));
	if (isVisible())
		m_centerTimer->start();
	else
		m_pendingCenter = true;
}

void MapWidget::selectedDivesChanged(const QList<int> &list)
{
	CHECK_IS_READY_RETURN_VOID();
	// We get a list of dive indices, but the selection code wants a list of dives.
	// Therefore, transform them here.
	std::vector<dive *> selection;
	selection.reserve(list.size());
	for (int idx: list) {
		if (idx >= 0 && static_cast<size_t>(idx) < divelog.dives.size())
			selection.push_back(divelog.dives[idx].get());
	}
	setSelection(std::move(selection), current_dive, -1);
}

void MapWidget::coordinatesChanged(struct dive_site *ds, const location_t &location)
{
	Command::editDiveSiteLocation(ds, location);
}

void MapWidget::divesChanged(const QVector<dive *> &, DiveField field)
{
	if (field.divesite)
		reload();
}

void MapWidget::hideEvent(QHideEvent *event)
{
	if (m_centerTimer->isActive()) {
		m_centerTimer->stop();
		m_pendingCenter = true;
	}
	QQuickWidget::hideEvent(event);
}

void MapWidget::showEvent(QShowEvent *event)
{
	QQuickWidget::showEvent(event);
	if (m_pendingCenter) {
		m_pendingCenter = false;
		m_centerTimer->start();
	}
}

// Sadly, for reasons out of our control, we can't use a normal singleton for the
// map widget: In a standard singleton, the object is freed after main() exits.
// However, if there is an animation running (map zooming), the thread is
// terminated when the QApplication object is destroyed, which is before main()
// exits. The thread has a QQmlAnimationTimer that is freed. However, the map widget
// then tries to free the object itself, leading to a crash. Clearly, a bug in
// the QML MapWidget / QtQuick ecosystem.
// To solve this, the mainwindow will destroy the map widget and in the destructor
// the reference is cleared. Sad.
MapWidget::~MapWidget()
{
	m_instance = nullptr;
}

MapWidget *MapWidget::instance()
{
	if (m_instance == nullptr)
		m_instance = new MapWidget();
	return m_instance;
}

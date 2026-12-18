// SPDX-License-Identifier: GPL-2.0
#include "preferencesdialog.h"

#include "abstractpreferenceswidget.h"
#include "preferences_language.h"
#include "preferences_georeference.h"
#include "preferences_defaults.h"
#include "preferences_units.h"
#include "preferences_graph.h"
#include "preferences_network.h"
#include "preferences_cloud.h"
#include "preferences_equipment.h"
#include "preferences_media.h"
#include "preferences_log.h"
#include "preferences_reset.h"

#include "core/qthelper.h"
#include "core/subsurface-qt/divelistnotifier.h"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QListWidget>
#include <QStackedWidget>
#include <QDialogButtonBox>
#include <QAbstractButton>
#include <QGuiApplication>
#include <QScreen>
#include <QScrollArea>
#include <QWindow>

namespace {
// Keep the natural size hint without propagating the page's minimum height
// to the dialog. Each page scrolls only if its own content needs it.
class PreferencesPageScrollArea : public QScrollArea {
public:
	explicit PreferencesPageScrollArea(QWidget *page)
	{
		setFrameShape(QFrame::NoFrame);
		setWidgetResizable(true);
		setWidget(page);
	}

	QSize sizeHint() const override
	{
		return widget()->sizeHint().expandedTo(widget()->minimumSizeHint());
	}
};
}

PreferencesDialog *PreferencesDialog::instance()
{
	static PreferencesDialog *self = new PreferencesDialog();
	return self;
}

static bool abstractpreferenceswidget_lessthan(const AbstractPreferencesWidget *p1, const AbstractPreferencesWidget *p2)
{
	return p1->positionHeight() < p2->positionHeight();
}

PreferencesDialog::PreferencesDialog()
{
	setWindowIcon(QIcon(":subsurface-icon"));
	setWindowTitle(tr("Preferences"));
	pagesList = new QListWidget();
	pagesStack = new QStackedWidget();
	buttonBox = new QDialogButtonBox(
		QDialogButtonBox::Save |
		QDialogButtonBox::Apply |
		QDialogButtonBox::Cancel);

	pagesList->setMinimumWidth(140);
	pagesList->setMaximumWidth(140);

	QHBoxLayout *h = new QHBoxLayout();
	h->addWidget(pagesList);
	h->addWidget(pagesStack);
	QVBoxLayout *v = new QVBoxLayout();
	v->addLayout(h);
	v->addWidget(buttonBox);

	setLayout(v);

	pages.push_back(new PreferencesLanguage);
	pages.push_back(new PreferencesGeoreference);
	pages.push_back(new PreferencesDefaults);
	pages.push_back(new PreferencesUnits);
	pages.push_back(new PreferencesGraph);
	pages.push_back(new PreferencesNetwork);
	pages.push_back(new PreferencesCloud);
	pages.push_back(new PreferencesEquipment);
	pages.push_back(new PreferencesMedia);
	pages.push_back(new PreferencesLog);
	pages.push_back(new PreferencesReset);
	std::sort(pages.begin(), pages.end(), abstractpreferenceswidget_lessthan);

	for (AbstractPreferencesWidget *page: pages) {
		QListWidgetItem *item = new QListWidgetItem(page->icon(), page->name());
		pagesList->addItem(item);
		pagesStack->addWidget(new PreferencesPageScrollArea(page));
		page->refreshSettings();
		connect(page, &AbstractPreferencesWidget::settingsChanged, &diveListNotifier, &DiveListNotifier::settingsChanged);
	}

	connect(pagesList, &QListWidget::currentRowChanged,
		pagesStack, &QStackedWidget::setCurrentIndex);
	connect(buttonBox, &QDialogButtonBox::clicked,
		this, &PreferencesDialog::buttonClicked);

	// AI-generated (Claude)
	// Qt's XCB backend updates its cached frame margins when the window
	// manager reports new extents, but exposes no frame-margins signal.
	connect(&frameMarginsTimer, &QTimer::timeout, this, [this] {
		QWindow *window = windowHandle();
		if (window && window->frameMargins() != fittedMargins)
			fitToScreen(window->screen(), false);
	});
}

PreferencesDialog::~PreferencesDialog()
{
}

void PreferencesDialog::showFor(QWidget *invokingWindow)
{
	if (!isVisible()) {
		QWindow *invoker = invokingWindow->window()->windowHandle();
		QScreen *previousScreen = windowHandle() ? windowHandle()->screen() : nullptr;
		QScreen *screen = invoker ? invoker->screen() : nullptr;
		if (!screen)
			screen = previousScreen ? previousScreen : QGuiApplication::primaryScreen();

		create();
		if (screen) {
			windowHandle()->setScreen(screen);
			fitToScreen(screen, screen != previousScreen);
		}
		fitAfterMapping = true;
		if (QGuiApplication::platformName() == QStringLiteral("xcb"))
			frameMarginsTimer.start(250);
	}
	show();
	raise();
}

QRect PreferencesDialog::fittedFrame(const QRect &workArea, const QPoint &position, const QSize &preferredSize,
				    const QMargins &frameMargins)
{
	QSize frameSize = QRect(QPoint(), preferredSize).marginsAdded(frameMargins).size().boundedTo(workArea.size());
	return QRect(QPoint(qBound(workArea.left(), position.x(), workArea.right() - frameSize.width() + 1),
			    qBound(workArea.top(), position.y(), workArea.bottom() - frameSize.height() + 1)),
		     frameSize);
}

void PreferencesDialog::fitToScreen(QScreen *screen, bool centre)
{
	if (!screen)
		return;

	// Keep the frame inside the screen even if the platform reports a work
	// area extending beyond it (observed on XCB with fractional scaling).
	const QRect workArea = screen->availableGeometry().intersected(screen->geometry());
	if (!workArea.isValid())
		return;

	const QMargins margins = windowHandle()->frameMargins();
	fittedMargins = margins;
	const QSize preferredSize = sizeHint();
	QPoint position = frameGeometry().topLeft();
	if (centre) {
		QRect frame(QPoint(), QRect(QPoint(), preferredSize).marginsAdded(margins).size());
		frame.moveCenter(workArea.center());
		position = frame.topLeft();
	}

	const QRect frame = fittedFrame(workArea, position, preferredSize, margins);
	resize(frame.marginsRemoved(margins).size());
	if (frame.topLeft() != frameGeometry().topLeft())
		move(frame.topLeft());
}

void PreferencesDialog::paintEvent(QPaintEvent *event)
{
	// Some window managers report decoration extents only after mapping.
	// Recheck once after the first paint, outside the paint event itself.
	if (fitAfterMapping) {
		fitAfterMapping = false;
		QTimer::singleShot(0, this, [this] {
			if (isVisible())
				fitToScreen(windowHandle()->screen(), false);
		});
	}
	QDialog::paintEvent(event);
}

void PreferencesDialog::hideEvent(QHideEvent *event)
{
	frameMarginsTimer.stop();
	QDialog::hideEvent(event);
}

void PreferencesDialog::buttonClicked(QAbstractButton* btn)
{
	QDialogButtonBox::ButtonRole role = buttonBox->buttonRole(btn);
	switch(role) {
	case QDialogButtonBox::ApplyRole : applyRequested(false); return;
	case QDialogButtonBox::AcceptRole : applyRequested(true); return;
	case QDialogButtonBox::RejectRole : cancelRequested(); return;
	case QDialogButtonBox::ResetRole : defaultsRequested(); return;
	default: return;
	}
}

void PreferencesDialog::refreshPages()
{
	for (AbstractPreferencesWidget *page: pages)
		page->refreshSettings();
}

void PreferencesDialog::applyRequested(bool closeIt)
{
	for (AbstractPreferencesWidget *page: pages)
		page->syncSettings();
	emit diveListNotifier.settingsChanged();
	if (closeIt)
		accept();
}

void PreferencesDialog::cancelRequested()
{
	refreshPages();
	reject();
}

void PreferencesDialog::defaultsRequested()
{
	prefs = default_prefs;
	refreshPages();
	emit diveListNotifier.settingsChanged();
	accept();
}

// SPDX-License-Identifier: GPL-2.0
#include "desktop-widgets/preferences/preferencesdialog.h"
#include "core/pref.h"
#include "core/settings/qPrefLog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFontInfo>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QProcess>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSettings>
#include <QSignalSpy>
#include <QStackedWidget>
#include <QStandardPaths>
#include <QStyle>
#include <QTemporaryDir>
#include <QTest>
#include <QWheelEvent>
#include <QWindow>

#include <algorithm>

class TestPreferencesDialog : public QObject {
	Q_OBJECT
private slots:
	void initTestCase();
	void init();
	void layout_data();
	void layout();
	void keyboardScrollsToControl();
	void fittedFrame();
	void openAndReopen_data();
	void openAndReopen();
	void reopenOnAnotherScreen();
	void refitAfterLateFrameMargins();
	void applyCancelAndSave();

private:
	QTemporaryDir settings;
};

void TestPreferencesDialog::initTestCase()
{
	QVERIFY(settings.isValid());
	Q_INIT_RESOURCE(subsurface);
	QCoreApplication::setApplicationName("TestPreferencesDialog");
	QCoreApplication::setOrganizationName("TestPreferencesDialog");
	QSettings::setDefaultFormat(QSettings::IniFormat);
	QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
	QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings.path());
}

static void setTestFont(int points)
{
	QFont font(QStringLiteral("Sans"));
	font.setPointSize(points);
	QApplication::setFont(font);
	prefs.divelist_font = font.family().toStdString();
	prefs.font_size = points;
}

void TestPreferencesDialog::init()
{
	prefs = default_prefs;
	setTestFont(11);
}

static QRect rectIn(const QWidget *widget, const QWidget *ancestor)
{
	return QRect(widget->mapTo(ancestor, QPoint()), widget->size());
}

static int pageRow(const QListWidget *list, const QString &name)
{
	for (int row = 0; row < list->count(); ++row) {
		if (list->item(row)->text().trimmed() == name)
			return row;
	}
	return -1;
}

void TestPreferencesDialog::layout_data()
{
	QTest::addColumn<int>("points");
	QTest::addColumn<int>("height");
	for (int font : {9, 11, 14}) {
		QTest::addRow("%dpt-760", font) << font << 760;
		QTest::addRow("%dpt-840", font) << font << 840;
		QTest::addRow("%dpt-roomy", font) << font << 0;
	}
}

void TestPreferencesDialog::layout()
{
	QFETCH(int, points);
	QFETCH(int, height);
	setTestFont(points);
	PreferencesDialog dialog;
	auto *nav = dialog.findChild<QListWidget *>();
	auto *stack = dialog.findChild<QStackedWidget *>();
	auto *footer = dialog.findChild<QDialogButtonBox *>();
	QVERIFY(nav);
	QVERIFY(stack);
	QVERIFY(footer);
	const int clientHeight = height ? height : std::max(1040, dialog.sizeHint().height());
	dialog.resize(1280, clientHeight);
	dialog.show();
	QCOMPARE(dialog.size(), QSize(1280, clientHeight));

	for (const QString &name : {QStringLiteral("Reset"), QStringLiteral("Dive log"),
				    QStringLiteral("Media"), QStringLiteral("Dive log")}) {
		int row = pageRow(nav, name);
		QVERIFY(row >= 0);
		nav->setCurrentRow(row);
		auto *scroll = qobject_cast<QScrollArea *>(stack->currentWidget());
		QVERIFY(scroll);
		QTRY_VERIFY(scroll->viewport()->isVisible());
		QCOMPARE(QFontInfo(scroll->widget()->font()).pointSize(), points);
		QCOMPARE(dialog.size(), QSize(1280, clientHeight));
		QVERIFY(rectIn(scroll, &dialog).bottom() < rectIn(footer, &dialog).top());
		for (auto id : {QDialogButtonBox::Save, QDialogButtonBox::Apply, QDialogButtonBox::Cancel}) {
			QPushButton *button = footer->button(id);
			QVERIFY(button && button->isVisible() && button->isEnabled());
			QVERIFY(dialog.rect().contains(rectIn(button, &dialog)));
		}
		auto *bar = scroll->verticalScrollBar();
		QTRY_COMPARE(bar->maximum(), scroll->widget()->height() - scroll->viewport()->height());
		QTRY_COMPARE(bar->isVisible(), bar->maximum() > 0);
		QTRY_VERIFY(!scroll->horizontalScrollBar()->isVisible());
		if (!height || name != QStringLiteral("Media"))
			QCOMPARE(bar->maximum(), 0);
		if (name != QStringLiteral("Media"))
			continue;
		if (points == 14 && height == 760)
			QVERIFY(bar->maximum() > 0);
		if (bar->maximum() > 0) {
			auto *lastLabel = scroll->widget()->findChild<QLabel *>(QStringLiteral("subtitlesIcd_warningLabel"));
			QVERIFY(lastLabel);
			bar->setValue(0);
			const bool lastLabelClipped = !scroll->viewport()->rect().contains(rectIn(lastLabel, scroll->viewport()));
			if (points == 14 && height == 760)
				QVERIFY(lastLabelClipped);
			if (!lastLabelClipped)
				continue;
			const QPoint pos = scroll->viewport()->rect().center();
			QWheelEvent wheel(pos, scroll->viewport()->mapToGlobal(pos), QPoint(), QPoint(0, -120 * 40),
					  Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
			QApplication::sendEvent(scroll->viewport(), &wheel);
			QTRY_VERIFY(scroll->viewport()->rect().contains(rectIn(lastLabel, scroll->viewport())));
		}
	}
}

void TestPreferencesDialog::keyboardScrollsToControl()
{
	setTestFont(14);
	PreferencesDialog dialog;
	auto *nav = dialog.findChild<QListWidget *>();
	QVERIFY(nav);
	nav->setCurrentRow(pageRow(nav, QStringLiteral("Media")));
	auto *scroll = qobject_cast<QScrollArea *>(dialog.findChild<QStackedWidget *>()->currentWidget());
	QVERIFY(scroll);
	auto *lastEdit = scroll->widget()->findChild<QLineEdit *>(QStringLiteral("subtitlesFormatString"));
	QVERIFY(lastEdit);

	// Media's long list of subtitles fields ends in labels, not tab stops. Use a
	// shorter viewport here to exercise overflow of its last interactive control.
	dialog.resize(1280, 280);
	dialog.show();
	dialog.activateWindow();
	nav->setFocus();
	QTRY_COMPARE(dialog.focusWidget(), nav);
	QVERIFY(!scroll->viewport()->rect().contains(rectIn(lastEdit, scroll->viewport())));
	for (int i = 0; i < 20 && dialog.focusWidget() != lastEdit; ++i)
		QTest::keyClick(dialog.focusWidget(), Qt::Key_Tab);
	QCOMPARE(dialog.focusWidget(), lastEdit);
	QTRY_VERIFY(scroll->viewport()->rect().contains(rectIn(lastEdit, scroll->viewport())));
	QVERIFY(scroll->verticalScrollBar()->value() > 0);
}

void TestPreferencesDialog::fittedFrame()
{
	const QRect workArea(-1300, 90, 1280, 760);
	const QMargins frameMargins(8, 31, 8, 8);
	const QRect constrained = PreferencesDialog::fittedFrame(workArea, QPoint(-150, 40), QSize(1000, 900), frameMargins);
	QCOMPARE(constrained, QRect(-1036, 90, 1016, 760));
	QCOMPARE(constrained.marginsRemoved(frameMargins).size(), QSize(1000, 721));
	QCOMPARE(PreferencesDialog::fittedFrame(workArea, QPoint(-1250, 100), QSize(900, 600), frameMargins),
		 QRect(-1250, 100, 916, 639));
}

void TestPreferencesDialog::openAndReopen_data()
{
	QTest::addColumn<int>("points");
	for (int font : {9, 11, 14})
		QTest::addRow("%dpt", font) << font;
}

void TestPreferencesDialog::openAndReopen()
{
	QFETCH(int, points);
	setTestFont(points);
	QWidget invoker;
	invoker.show();
	PreferencesDialog dialog;
	auto *nav = dialog.findChild<QListWidget *>();
	auto *stack = dialog.findChild<QStackedWidget *>();
	for (int i = 0; i < 2; ++i) {
		dialog.showFor(&invoker);
		QVERIFY(QTest::qWaitForWindowExposed(&dialog));
		QScreen *screen = dialog.windowHandle()->screen();
		QCOMPARE(screen, invoker.windowHandle()->screen());
		const QRect workArea = screen->availableGeometry().intersected(screen->geometry());
		QTRY_VERIFY(!dialog.fitAfterMapping);
		QTRY_COMPARE(dialog.height(), std::min(dialog.sizeHint().height(),
						       workArea.marginsRemoved(dialog.windowHandle()->frameMargins()).height()));
		QTRY_VERIFY(workArea.contains(dialog.frameGeometry()));
		qInfo() << QApplication::platformName() << QApplication::style()->objectName()
			<< QFontInfo(dialog.font()).family() << screen->devicePixelRatio()
			<< "screen" << screen->geometry() << "available" << screen->availableGeometry()
			<< "frame" << dialog.frameGeometry() << "minimum/preferred heights"
			<< dialog.minimumSizeHint().height() << dialog.sizeHint().height();
		for (const QString &name : {QStringLiteral("Dive log"), QStringLiteral("Media"), QStringLiteral("Dive log")}) {
			auto *item = nav->item(pageRow(nav, name));
			QVERIFY(item);
			nav->scrollToItem(item);
			QTest::mouseClick(nav->viewport(), Qt::LeftButton, {}, nav->visualItemRect(item).center());
			auto *scroll = qobject_cast<QScrollArea *>(stack->currentWidget());
			QVERIFY(scroll);
			QCOMPARE(nav->currentItem(), item);
			QTRY_VERIFY(workArea.contains(dialog.frameGeometry()));
			auto *bar = scroll->verticalScrollBar();
			if (name == QStringLiteral("Dive log"))
				QTRY_VERIFY(!bar->isVisible());
			else
				QTRY_COMPARE(bar->isVisible(), bar->maximum() > 0);
			qInfo() << name << "viewport/content height" << scroll->viewport()->height()
				<< scroll->widget()->height() << "vertical scroll range" << bar->maximum();
		}
		dialog.close();
	}
}

// AI-generated (Claude)
void TestPreferencesDialog::reopenOnAnotherScreen()
{
	QWidget invoker;
	invoker.show();
	QVERIFY(QTest::qWaitForWindowExposed(&invoker));
	QScreen *first = invoker.windowHandle()->screen();
	QScreen *second = nullptr;
	for (QScreen *screen : first->virtualSiblings()) {
		if (screen != first && !screen->geometry().intersects(first->geometry())) {
			second = screen;
			break;
		}
	}
	if (!second)
		QSKIP("Requires two non-overlapping screens on the same virtual desktop");

	PreferencesDialog dialog;
	dialog.showFor(&invoker);
	QVERIFY(QTest::qWaitForWindowExposed(&dialog));
	QCOMPARE(dialog.windowHandle()->screen(), first);
	dialog.close();

	invoker.move(second->availableGeometry().center());
	QTRY_COMPARE(invoker.windowHandle()->screen(), second);
	dialog.showFor(&invoker);
	QVERIFY(QTest::qWaitForWindowExposed(&dialog));
	QTRY_COMPARE(dialog.windowHandle()->screen(), second);
	QTRY_VERIFY(second->availableGeometry().intersected(second->geometry()).contains(dialog.frameGeometry()));
}

// AI-generated (Claude)
void TestPreferencesDialog::refitAfterLateFrameMargins()
{
	if (QApplication::platformName() != QStringLiteral("xcb"))
		QSKIP("Requires Qt XCB");
	const QString xprop = QStandardPaths::findExecutable(QStringLiteral("xprop"));
	if (xprop.isEmpty())
		QSKIP("Requires xprop to simulate a late frame extents update");
	QProcess wmSupport;
	wmSupport.start(xprop, {QStringLiteral("-root"), QStringLiteral("_NET_SUPPORTED")});
	QVERIFY(wmSupport.waitForFinished());
	if (!wmSupport.readAllStandardOutput().contains("_NET_FRAME_EXTENTS"))
		QSKIP("Requires a window manager that advertises _NET_FRAME_EXTENTS");

	QWidget invoker;
	invoker.show();
	PreferencesDialog dialog;
	dialog.showFor(&invoker);
	QVERIFY(QTest::qWaitForWindowExposed(&dialog));
	QTRY_VERIFY(!dialog.fitAfterMapping);
	QTest::qWait(300); // Let the initial post-paint fit finish before changing the property.

	QWindow *window = dialog.windowHandle();
	QScreen *screen = window->screen();
	const QRect workArea = screen->availableGeometry().intersected(screen->geometry());
	const int initialHeight = dialog.height();
	const int bottomMargin = qRound((workArea.height() - initialHeight / 2) * window->devicePixelRatio());
	const auto property = QStringLiteral("_NET_FRAME_EXTENTS");
	QSignalSpy heights(window, &QWindow::heightChanged);
	QVERIFY(dialog.frameMarginsTimer.isActive());
	// Change only this test window's reported extents, not the actual decorations.
	QCOMPARE(QProcess::execute(xprop, {QStringLiteral("-id"), QString::number(window->winId()),
					  QStringLiteral("-f"), property, QStringLiteral("32c"),
					  QStringLiteral("-set"), property,
					  QStringLiteral("0, 0, 0, %1").arg(bottomMargin)}), 0);
	const int expectedMargin = qRound(bottomMargin / window->devicePixelRatio());
	QTRY_COMPARE(window->frameMargins().bottom(), expectedMargin);
	const int expectedHeight = workArea.height() - expectedMargin;
	QVERIFY(expectedHeight < initialHeight);
	// The window manager can write its real extents back when the window
	// resizes, so check that the late update caused the expected resize.
	QTRY_VERIFY(heights.contains({expectedHeight}));
	dialog.close();
	QVERIFY(!dialog.frameMarginsTimer.isActive());
}

void TestPreferencesDialog::applyCancelAndSave()
{
	const QString key = QStringLiteral("LogSettings/extraEnvironmentalDefault");
	PreferencesDialog dialog;
	auto *nav = dialog.findChild<QListWidget *>();
	auto *edit = dialog.findChild<QCheckBox *>(QStringLiteral("extraEnvironmentalDefault"));
	auto *footer = dialog.findChild<QDialogButtonBox *>();
	QVERIFY(nav && edit && footer);
	// The installed application can have a populated language list, unlike
	// an uninstalled test build. Keep the current language on Apply and Save.
	auto *language = dialog.findChild<QComboBox *>(QStringLiteral("languageDropdown"));
	QVERIFY(language);
	prefs.locale.language = language->currentText().toStdString();
	nav->setCurrentRow(pageRow(nav, QStringLiteral("Dive log")));
	dialog.resize(1280, 760);
	dialog.show();
	QVERIFY(!edit->isChecked());

	QTest::keyClick(edit, Qt::Key_Space);
	QTest::mouseClick(footer->button(QDialogButtonBox::Apply), Qt::LeftButton);
	QVERIFY(dialog.isVisible());
	QVERIFY(qPrefLog::extraEnvironmentalDefault());
	QVERIFY(QSettings().value(key).toBool());

	QTest::keyClick(edit, Qt::Key_Space);
	QVERIFY(!edit->isChecked());
	QTest::keyClick(footer->button(QDialogButtonBox::Cancel), Qt::Key_Space);
	QVERIFY(!dialog.isVisible());
	QVERIFY(qPrefLog::extraEnvironmentalDefault());
	QVERIFY(QSettings().value(key).toBool());

	dialog.show();
	QVERIFY(edit->isChecked());
	QTest::keyClick(edit, Qt::Key_Space);
	QTest::keyClick(footer->button(QDialogButtonBox::Save), Qt::Key_Space);
	QVERIFY(!dialog.isVisible());
	QVERIFY(!qPrefLog::extraEnvironmentalDefault());
	QVERIFY(!QSettings().value(key, default_prefs.extraEnvironmentalDefault).toBool());
}

QTEST_MAIN(TestPreferencesDialog)
#include "testpreferencesdialog.moc"

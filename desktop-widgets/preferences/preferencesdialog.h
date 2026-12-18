// SPDX-License-Identifier: GPL-2.0
#ifndef PREFERENCES_WIDGET_H
#define PREFERENCES_WIDGET_H

#include <QDialog>
#include <QMargins>
#include <QTimer>

class AbstractPreferencesWidget;
class QListWidget;
class QStackedWidget;
class QDialogButtonBox;
class QAbstractButton;
class QScreen;

class PreferencesDialog : public QDialog {
	Q_OBJECT
public:
	static PreferencesDialog *instance();
	~PreferencesDialog();
	void showFor(QWidget *invokingWindow);
	void refreshPages();
	void defaultsRequested();
private:
	friend class TestPreferencesDialog;

	PreferencesDialog();
	static QRect fittedFrame(const QRect &workArea, const QPoint &position, const QSize &preferredSize,
				 const QMargins &frameMargins);
	void fitToScreen(QScreen *screen, bool centre);
	void paintEvent(QPaintEvent *event) override;
	void hideEvent(QHideEvent *event) override;
	void cancelRequested();
	void applyRequested(bool closeIt);
	void buttonClicked(QAbstractButton *btn);
	QList<AbstractPreferencesWidget*> pages;
	QListWidget *pagesList;
	QStackedWidget *pagesStack;
	QDialogButtonBox *buttonBox;
	bool fitAfterMapping = false;
	QMargins fittedMargins;
	QTimer frameMarginsTimer;
};

#endif

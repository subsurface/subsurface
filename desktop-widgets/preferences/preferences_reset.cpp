// SPDX-License-Identifier: GPL-2.0
#include "preferences_reset.h"
#include "ui_preferences_reset.h"
#include "preferencesdialog.h"
#include "core/metrics.h"

PreferencesReset::PreferencesReset(): AbstractPreferencesWidget(tr("Reset"), QIcon(":preferences-reset-icon"), 11 ), ui(new Ui::PreferencesReset())
{
	ui->setupUi(this);

	int h = 2 * ui->resetWarningIcon->height();
	ui->resetWarningIcon->setPixmap(scaledIcon(":preferences-reset-warning-icon", h));
}

PreferencesReset::~PreferencesReset()
{
	delete ui;
}

void PreferencesReset::on_resetSettings_clicked()
{
	auto dialog = PreferencesDialog::instance();
	dialog->defaultsRequested();
}

void PreferencesReset::refreshSettings()
{
}

void PreferencesReset::syncSettings()
{
}

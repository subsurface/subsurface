// SPDX-License-Identifier: GPL-2.0
/*
 * metrics.h
 *
 * header file for common function to find/compute essential UI metrics
 * (font properties, icon sizes, etc)
 *
 */
#ifndef METRICS_H
#define METRICS_H

#include <QFont>
#include <QFontMetrics>
#include <QPixmap>

QFont defaultModelFont();
QFontMetrics defaultModelFontMetrics();

// Collection of icon/picture sizes and other metrics, resolution independent
struct IconMetrics {
	// icon sizes
	int sz_small; // ex 16px
	int sz_med; // ex 24px
	int sz_big; // ex 32px
	// picture size
	int sz_pic; // ex 128px
	// icon spacing
	int spacing; // ex 2px
	// devicePixelRatio
	IconMetrics();
};

const IconMetrics &defaultIconMetrics();

// AI-generated (Claude): load an image resource scaled to fit into size x size
// device-independent pixels, rendered at the device pixel ratio so that it
// stays sharp on screens with a scale factor (e.g. 150%).
QPixmap scaledIcon(const QString &name, int size);

#endif // METRICS_H

// SPDX-License-Identifier: GPL-2.0
// AI-generated (GPT-6 Sol)
#include "teststatslabelraster.h"
#include "stats/chartitem.h"
#include "stats/statsview.h"
#include "stats/zvalues.h"

#include <QApplication>
#include <QQuickWindow>
#include <QtMath>
#include <QtTest>

class TextRasterProbe : public ChartTextItem {
public:
	using ChartTextItem::ChartTextItem;
	const QImage &image() const { return *img; }
};

void TestStatsLabelRaster::nativePixelsKeepLogicalBounds()
{
	QQuickWindow window;
	StatsView view(window.contentItem());
	StatsView viewWithoutWindow;
	const QFont font = QApplication::font();
	const QString text = QStringLiteral("38.9%");
	auto label = view.createChartItem<TextRasterProbe>(ChartZValue::SeriesLabels, font, text);
	auto logical = viewWithoutWindow.createChartItem<TextRasterProbe>(ChartZValue::SeriesLabels, font, text);
	const QSizeF size = label->getRect().size();
	const QSizeF logicalSize = logical->getRect().size();
	const QSize imageSize = label->image().size();
	const qreal imageDpr = label->image().devicePixelRatio();
	const qreal dpr = window.effectiveDevicePixelRatio();
	view.emergencyShutdown();
	viewWithoutWindow.emergencyShutdown();

	QVERIFY(dpr > 1.0);
	QCOMPARE(size, logicalSize);
	QCOMPARE(imageDpr, dpr);
	QCOMPARE(imageSize, QSize(qCeil(size.width() * dpr), qCeil(size.height() * dpr)));
}

int main(int argc, char **argv)
{
	qputenv("QT_SCALE_FACTOR", "1.25");
	QApplication app(argc, argv);
	TestStatsLabelRaster test;
	return QTest::qExec(&test, argc, argv);
}

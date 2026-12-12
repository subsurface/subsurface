// SPDX-License-Identifier: GPL-2.0
// AI-generated (GPT-6 Sol)
#include "teststatslabelraster.h"
#include "stats/chartitem.h"
#include "stats/statsview.h"
#include "stats/zvalues.h"

#include <QApplication>
#include <QQuickWindow>
#include <QSGImageNode>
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

// AI-generated (GPT-6.2 Sol)
class TextureMappingProbe : public ChartPixmapItem {
public:
	using ChartPixmapItem::ChartPixmapItem;
	void resizeCanvas(QSizeF size, bool text)
	{
		if (text)
			resizeText(size);
		else
			resize(size);
		img->fill(Qt::transparent);
	}
	QRectF sourceRect() const { return node ? node->node->sourceRect() : QRectF(); }
	QRectF destinationRect() const { return node ? node->node->rect() : QRectF(); }
};

// AI-generated (GPT-6.2 Sol)
void TestStatsLabelRaster::textTextureExcludesPadding()
{
	QQuickWindow window;
	window.resize(200, 150);
	window.show();
	const qreal dpr = window.effectiveDevicePixelRatio();
	QVERIFY(dpr > 1.0);

	auto *view = new StatsView(window.contentItem());
	view->setWidth(200);
	view->setHeight(150);
	auto canvas = view->createChartItem<TextureMappingProbe>(ChartZValue::SeriesLabels);
	const QSizeF initialSourceSize(126.25, 46.25);
	const QSizeF initialSize = initialSourceSize / dpr;
	canvas->resizeCanvas(initialSize, true);
	view->update();

	QTRY_COMPARE(canvas->sourceRect(), QRectF(QPointF(), initialSourceSize));
	QCOMPARE(canvas->destinationRect(), QRectF(QPointF(), initialSize));

	const QSizeF newSourceSize(138.75, 51.25);
	const QSizeF newSize = newSourceSize / dpr;
	const QPointF newPos(10, 20);
	canvas->resizeCanvas(newSize, true);
	canvas->setPos(newPos);
	view->update();
	QTRY_COMPARE(canvas->sourceRect(), QRectF(QPointF(), newSourceSize));
	QCOMPARE(canvas->destinationRect(), QRectF(newPos, newSize));

	// A non-text canvas at the same window DPR still maps the full image.
	canvas->resizeCanvas(newSize, false);
	view->update();
	QTRY_VERIFY(canvas->sourceRect().isNull());
	QCOMPARE(canvas->destinationRect(), QRectF(newPos, newSize));
}

int main(int argc, char **argv)
{
	qputenv("QT_SCALE_FACTOR", "1.25");
	qputenv("QSG_RENDER_LOOP", "basic"); // Read the node on the same thread that renders it.
	QApplication app(argc, argv);
	QQuickWindow::setSceneGraphBackend(QStringLiteral("software"));
	TestStatsLabelRaster test;
	return QTest::qExec(&test, argc, argv);
}

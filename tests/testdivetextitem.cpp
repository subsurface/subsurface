// SPDX-License-Identifier: GPL-2.0
// AI-generated (GPT-6 Sol)
#include "testdivetextitem.h"
#include "profile-widget/divetextitem.h"

#include <QPainter>
#include <QStyleOptionGraphicsItem>
#include <QtTest>
#include <QWidget>

static QImage renderLabel(DiveTextItem &item, qreal density, QWidget *viewport, bool legacy = false)
{
	QImage image(QSize(120, 60) * density, QImage::Format_ARGB32_Premultiplied);
	image.setDevicePixelRatio(density);
	image.fill(Qt::transparent);
	QPainter painter(&image);
	painter.translate(40, 15);
	QStyleOptionGraphicsItem option;
	if (legacy)
		item.QGraphicsPixmapItem::paint(&painter, &option, nullptr);
	else
		item.paint(&painter, &option, viewport);
	painter.end();
	return image;
}

void TestDiveTextItem::viewportRasterAndCache()
{
	QWidget viewport;
	DiveTextItem item(1.0, 1.0, Qt::AlignHCenter | Qt::AlignTop, nullptr);
	DiveTextItem fresh(1.0, 1.0, Qt::AlignHCenter | Qt::AlignTop, nullptr);
	const QString text = QStringLiteral("12");
	item.set(text, QBrush(Qt::red));
	fresh.set(text, QBrush(Qt::red));
	const QRectF bounds = item.boundingRect();
	const QPointF offset = item.offset();

	const QImage high = renderLabel(item, 1.25, &viewport);
	const QImage legacy = renderLabel(item, 1.25, nullptr, true);
	QVERIFY(high != legacy);
	QCOMPARE(renderLabel(item, 1.25, nullptr), legacy);
	QCOMPARE(renderLabel(item, 1.0, &viewport), renderLabel(item, 1.0, nullptr, true));
	QCOMPARE(renderLabel(item, 2.0, &viewport), renderLabel(fresh, 2.0, &viewport));
	QCOMPARE(renderLabel(item, 1.25, &viewport), high);
	QCOMPARE(item.boundingRect(), bounds);
	QCOMPARE(item.offset(), offset);

	item.set(text, QBrush(Qt::blue));
	fresh.set(text, QBrush(Qt::blue));
	const QImage recoloured = renderLabel(item, 1.25, &viewport);
	QVERIFY(recoloured != high);
	QCOMPARE(recoloured, renderLabel(fresh, 1.25, &viewport));

	item.set(QString(), QBrush());
	QVERIFY(item.pixmap().isNull());
}

QTEST_MAIN(TestDiveTextItem)

// SPDX-License-Identifier: GPL-2.0
#include "divetextitem.h"
#include "profilewidget2.h"
#include "core/color.h"
#include "core/errorhelper.h"

#include <QBrush>
#include <QApplication>
#include <QPainter>
#include <QPainterPath>
#include <QtMath>
#include <utility>

static const double outlineSize = 3.0;

DiveTextItem::DiveTextItem(double dpr, double scale, int alignFlags, QGraphicsItem *parent) : QGraphicsPixmapItem(parent),
	internalAlignFlags(alignFlags),
	dpr(dpr),
	scale(scale)
{
	setFlag(ItemIgnoresTransformations);
}

static QFont getFont(double dpr, double scale)
{
	QFont fnt(qApp->font());
	double size = fnt.pixelSize();
	if (size > 0) {
		// set in pixels - so the scale factor may not make a difference if it's too close to 1
		size *= scale * dpr;
		fnt.setPixelSize(lrint(size));
	} else {
		size = fnt.pointSizeF();
		size *= scale * dpr;
		fnt.setPointSizeF(size);
	}
	return fnt;
}

static QPixmap rasterise(const QSize &size, qreal density, const QPainterPath &textPath, const QPainterPath &outlinePath, const QBrush &brush)
{
	QPixmap pixmap(qCeil(size.width() * density), qCeil(size.height() * density));
	pixmap.setDevicePixelRatio(density);
	pixmap.fill(Qt::transparent);
	{
		QPainter painter(&pixmap);
		painter.setRenderHints(QPainter::Antialiasing);
		painter.setBrush(QBrush(getColor(TEXT_BACKGROUND)));
		painter.setPen(Qt::NoPen);
		painter.drawPath(outlinePath);
		painter.setBrush(brush);
		painter.setPen(Qt::NoPen);
		painter.drawPath(textPath);
	}
	return pixmap;
}

void DiveTextItem::set(const QString &t, const QBrush &b)
{
	internalText = t;
#if defined(SUBSURFACE_DESKTOP)
	nativePixmap = QPixmap();
#endif
	if (internalText.isEmpty()) {
		setPixmap(QPixmap());
		return;
	}

	QFont fnt = getFont(dpr, scale);

	QPainterPath textPath;
	textPath.addText(0.0, 0.0, fnt, internalText);
	QPainterPathStroker stroker;
	stroker.setWidth(outlineSize * dpr);
	QPainterPath outlinePath = stroker.createStroke(textPath);

	QRectF outlineRect = outlinePath.boundingRect();
	textPath.translate(-outlineRect.topLeft());
	outlinePath.translate(-outlineRect.topLeft());

	setPixmap(rasterise(outlineRect.size().toSize(), 1.0, textPath, outlinePath, b));
#if defined(SUBSURFACE_DESKTOP)
	cachedTextPath = std::move(textPath);
	cachedOutlinePath = std::move(outlinePath);
	brush = b;
#endif

	double yOffset = (internalAlignFlags & Qt::AlignTop) ? 0.0 :
		(internalAlignFlags & Qt::AlignBottom) ? -outlineRect.height() :
		/*(internalAlignFlags & Qt::AlignVCenter  ? */ -outlineRect.height() / 2.0;

	double xOffset = (internalAlignFlags & Qt::AlignLeft) ? -outlineRect.width() :
		(internalAlignFlags & Qt::AlignHCenter) ? -outlineRect.width() / 2.0 :
		/* (internalAlignFlags & Qt::AlignRight) */ 0.0;
	setOffset(xOffset, yOffset);
}

#if defined(SUBSURFACE_DESKTOP)
void DiveTextItem::paint(QPainter *painter, const QStyleOptionGraphicsItem *option, QWidget *widget)
{
	// A scene rendered for printing/export has no viewport widget.
	const qreal density = widget ? painter->device()->devicePixelRatioF() : 1.0;
	const QSize size = pixmap().size();
	if (density > 1.0 && !size.isEmpty() && !isSelected()) {
		if (nativePixmap.isNull() || nativePixmap.devicePixelRatio() != density)
			nativePixmap = rasterise(size, density, cachedTextPath, cachedOutlinePath, brush);
		painter->setRenderHint(QPainter::SmoothPixmapTransform, transformationMode() == Qt::SmoothTransformation);
		// Exclude the padding from rounding up so the item keeps its original bounds.
		painter->drawPixmap(QRectF(offset(), QSizeF(size)), nativePixmap, QRectF(QPointF(), QSizeF(size) * density));
		return;
	}
	QGraphicsPixmapItem::paint(painter, option, widget);
}
#endif

const QString &DiveTextItem::text()
{
	return internalText;
}

double DiveTextItem::fontHeight(double dpr, double scale)
{
	QFont fnt = getFont(dpr, scale);
	QFontMetrics fm(fnt);
	return (double)fm.height();
}

double DiveTextItem::height() const
{
	return fontHeight(dpr, scale) + outlineSize * dpr;
}

std::pair<double, double> DiveTextItem::getLabelSize(double dpr, double scale, const QString &label)
{
	QFont fnt = getFont(dpr, scale);
	double outlineSpace = outlineSize * dpr;
	QFontMetrics fm(fnt);
	/* Round up, because non-integers tend to give abysmal rendering. */
	double width = ceil(fm.size(Qt::TextSingleLine, label).width() + outlineSpace);
	double height = ceil(fm.height() + outlineSpace);
	return std::make_pair(width, height);
}

#include "appicon.h"

#include <QColor>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QPointF>
#include <QRectF>

QIcon makeVoidHostIcon(const QColor &accent, const QColor &accentText)
{
    QIcon icon;
    const int sizes[] = {16, 24, 32, 48, 64, 128, 256};
    for (int size : sizes) {
        QPixmap pixmap(size, size);
        pixmap.fill(Qt::transparent);

        QPainter painter(&pixmap);
        painter.setRenderHint(QPainter::Antialiasing, true);

        const qreal s = size;
        painter.setPen(Qt::NoPen);
        painter.setBrush(accent);
        painter.drawRoundedRect(QRectF(s * 0.06, s * 0.06, s * 0.88, s * 0.88),
                                s * 0.22, s * 0.22);

        const QPen pen(accentText, s * 0.13, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
        painter.setPen(pen);
        painter.setBrush(Qt::NoBrush);
        painter.drawLine(QPointF(s * 0.30, s * 0.31), QPointF(s * 0.50, s * 0.70));
        painter.drawLine(QPointF(s * 0.50, s * 0.70), QPointF(s * 0.70, s * 0.31));

        icon.addPixmap(pixmap);
    }
    return icon;
}


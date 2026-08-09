#include "live-preview-toggle-button.hpp"

#include <QPainter>
#include <QPaintEvent>
#include <QPalette>
#include <QPolygonF>

LivePreviewToggleButton::LivePreviewToggleButton(QWidget *parent) : QToolButton(parent)
{
    setObjectName(QStringLiteral("LiveSourcePreviewQuickToggle"));
    setProperty("liveSourcePreviewQuickToggle", true);
    setCheckable(true);
    setAutoRaise(true);
    setFixedSize(16, 16);
    setFocusPolicy(Qt::NoFocus);
    setCursor(Qt::PointingHandCursor);
    setStyleSheet(QStringLiteral("background: none; border: none; padding: 0px;"));
    syncTooltip();
}

void LivePreviewToggleButton::syncTooltip()
{
    setToolTip(isChecked()
                   ? QStringLiteral("Live Preview: On\nClick to disable for this scene item.")
                   : QStringLiteral("Live Preview: Off\nClick to enable for this scene item."));
    setAccessibleName(QStringLiteral("Live Preview"));
    setAccessibleDescription(toolTip());
}

void LivePreviewToggleButton::paintEvent(QPaintEvent *event)
{
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setRenderHint(QPainter::Antialiasing, true);

    QColor iconColor;
    if (!isEnabled()) {
        iconColor = palette().color(QPalette::Disabled, QPalette::ButtonText);
    } else if (isChecked()) {
        // Match the visual language of OBS's native row controls: enabled
        // actions are bright, while disabled/off actions are subdued.
        iconColor = palette().color(QPalette::Active, QPalette::ButtonText);
    } else {
        iconColor = palette().color(QPalette::Disabled, QPalette::ButtonText);
    }

    if (underMouse() && isEnabled())
        iconColor = palette().color(QPalette::Active, QPalette::ButtonText);

    // Paint on a centred 16x16 virtual canvas. The actual button is sized to
    // match OBS's native Visibility/Lock controls by the row manager, so this
    // keeps the glyph optically aligned even if the theme uses a larger button.
    painter.translate((width() - 16.0) / 2.0, (height() - 16.0) / 2.0);

    QPen pen(iconColor);
    pen.setWidthF(1.35);
    pen.setJoinStyle(Qt::RoundJoin);
    pen.setCapStyle(Qt::RoundCap);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);

    // Small monitor glyph. The play triangle makes it visually distinct from
    // OBS's eye (visibility) control while remaining readable at 16x16.
    const QRectF screenRect(1.75, 2.25, 12.5, 8.5);
    painter.drawRoundedRect(screenRect, 1.25, 1.25);
    painter.drawLine(QPointF(6.0, 12.0), QPointF(10.0, 12.0));
    painter.drawLine(QPointF(8.0, 10.9), QPointF(8.0, 12.0));

    QPolygonF triangle;
    triangle << QPointF(6.4, 4.4) << QPointF(10.5, 6.5) << QPointF(6.4, 8.6);
    painter.setBrush(iconColor);
    painter.setPen(Qt::NoPen);
    painter.drawPolygon(triangle);
}

#include <QPainter>
#include <QPainterPath>
#include <QMouseEvent>
#include <QFontMetrics>
#include <QtGlobal>
#include "FOSD-Classic-QWidgets/controls/switchcontrol.h"

SwitchControl::SwitchControl(QWidget *parent)
    : QWidget(parent), m_bChecked(false),
      m_background(Qt::black), m_checkedColor(0, 150, 136),
      m_disabledColor(190, 190, 190), m_thumbColor(Qt::white),
      m_progress(0.0) {
    setCursor(Qt::PointingHandCursor);
    connect(&m_timer, SIGNAL(timeout()), this, SLOT(onTimeout()));
}

void SwitchControl::paintEvent(QPaintEvent *event) {
    Q_UNUSED(event);

    QPainter painter(this);
    painter.setPen(Qt::NoPen);
    painter.setRenderHint(QPainter::Antialiasing);

    QColor background;
    QColor thumbColor;
    qreal dOpacity;
    if (isEnabled()) {
        if (m_bChecked) {
            background = m_checkedColor;
            thumbColor = m_checkedColor;
            dOpacity = 0.600;
        } else {
            background = m_background;
            thumbColor = m_thumbColor;
            dOpacity = 0.800;
        }
    } else {
        background = m_background;
        dOpacity = 0.260;
        thumbColor = m_disabledColor;
    }

    const qreal h = qMax<qreal>(4.0, height());
    const qreal w = qMax<qreal>(h, width());
    const qreal margin = qMax<qreal>(2.0, h * 0.14);
    const qreal trackHeight = qMax<qreal>(2.0, h - 2.0 * margin);
    const qreal trackRadius = trackHeight / 2.0;

    QPainterPath path;
    painter.setBrush(background);
    painter.setOpacity(dOpacity);
    path.addRoundedRect(QRectF(margin, margin, w - 2.0 * margin, trackHeight), trackRadius,
                        trackRadius);
    painter.drawPath(path.simplified());

    const qreal thumbDiameter = qMax<qreal>(4.0, h - 2.0);
    const qreal thumbRadius = thumbDiameter / 2.0;
    const qreal minCenterX = thumbRadius + 1.0;
    const qreal maxCenterX = qMax(minCenterX, w - thumbRadius - 1.0);
    const qreal centerX = minCenterX + (maxCenterX - minCenterX) * qBound(0.0, m_progress, 1.0);
    const qreal centerY = h / 2.0;

    painter.setBrush(thumbColor);
    painter.setOpacity(1.0);
    painter.drawEllipse(QRectF(centerX - thumbRadius, centerY - thumbRadius, thumbDiameter,
                               thumbDiameter));
}

void SwitchControl::mousePressEvent(QMouseEvent *event) {
    if (isEnabled()) {
        if (event->buttons() & Qt::LeftButton) {
            event->accept();
        } else {
            event->ignore();
        }
    }
}

void SwitchControl::mouseReleaseEvent(QMouseEvent *event) {
    if (isEnabled()) {
        if ((event->type() == QEvent::MouseButtonRelease) &&
            (event->button() == Qt::LeftButton)) {
            event->accept();
            m_bChecked = !m_bChecked;
            emit toggled(m_bChecked);
            m_timer.start(10);
        } else {
            event->ignore();
        }
    }
}

void SwitchControl::resizeEvent(QResizeEvent *event) {
    if (!m_timer.isActive()) {
        m_progress = m_bChecked ? 1.0 : 0.0;
    }
    QWidget::resizeEvent(event);
}

QSize SwitchControl::sizeHint() const {
    return minimumSizeHint();
}

QSize SwitchControl::minimumSizeHint() const {
    const int baseHeight = qMax(16, fontMetrics().height());
    const int margin = qMax(2, baseHeight / 6);
    return QSize(2 * (baseHeight + margin), baseHeight + 2 * margin);
}

void SwitchControl::onTimeout() {
    constexpr qreal step = 0.15;
    if (m_bChecked) {
        m_progress = qMin(1.0, m_progress + step);
        if (m_progress >= 1.0)
            m_timer.stop();
    } else {
        m_progress = qMax(0.0, m_progress - step);
        if (m_progress <= 0.0)
            m_timer.stop();
    }
    update();
}

bool SwitchControl::isToggled() const {
    return m_bChecked;
}

void SwitchControl::setToggle(bool checked) {
    m_bChecked = checked;
    if (!isVisible()) {
        m_timer.stop();
        m_progress = checked ? 1.0 : 0.0;
        update();
        return;
    }
    m_timer.start(10);
}

void SwitchControl::setBackgroundColor(QColor color) {
    m_background = color;
}

void SwitchControl::setCheckedColor(QColor color) {
    m_checkedColor = color;
}

void SwitchControl::setDisbaledColor(QColor color) {
    m_disabledColor = color;
}

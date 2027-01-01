#include "FOSD-Classic-QWidgets/features/connection/views/channlCalibration.h"
#include "FOSD-Classic-QWidgets/common/FormBinding.h"
#include "FOSD-Classic-QWidgets/common/UiResources.h"
#include "ui_channlCalibration.h"
#include <QLabel>
#include <QLineEdit>
namespace fosd {
namespace ui {
namespace classic {
namespace {
constexpr int MaxCalibrationSensors = 30;
} // namespace

ChannelCalibrationView::ChannelCalibrationView(QWidget *parent) : QWidget(parent), m_ui(new Ui::channlCalibration) {
    initializeFosdUiResources();
    m_ui->setupUi(this);

    const QString offsetTip =
        tr("校准波长 = 原始波长 × 波长倍率 + 波长偏置。偏置单位为 nm，可正可负，默认 0。");
    auto *grid = m_ui->layout_ChannelFactors;
    for (int i = 1; i <= 12; ++i) {
        if (auto *offset = findChild<QLineEdit *>(QStringLiteral("edit_Sensor%1Offset").arg(i)))
            offset->setToolTip(offsetTip);
    }
    for (int i = 13; i <= MaxCalibrationSensors; ++i) {
        auto *label = new QLabel(tr("输入 %1").arg(i), m_ui->scrollAreaWidgetContents_Channels);
        label->setObjectName(QStringLiteral("label_Channel%1").arg(i));

        auto *order = new QLineEdit(QString::number(i), m_ui->scrollAreaWidgetContents_Channels);
        order->setObjectName(QStringLiteral("edit_Sensor%1Order").arg(i));

        auto *factor = new QLineEdit(QStringLiteral("1"), m_ui->scrollAreaWidgetContents_Channels);
        factor->setObjectName(QStringLiteral("edit_Sensor%1Para").arg(i));

        auto *offset = new QLineEdit(QStringLiteral("0"), m_ui->scrollAreaWidgetContents_Channels);
        offset->setObjectName(QStringLiteral("edit_Sensor%1Offset").arg(i));
        offset->setToolTip(offsetTip);

        grid->addWidget(label, i, 0);
        grid->addWidget(order, i, 1);
        grid->addWidget(factor, i, 2);
        grid->addWidget(offset, i, 3);
    }

    m_binding = new FormBinding(PanelId::ChannelCalibration, this, this);
}

ChannelCalibrationView::~ChannelCalibrationView() = default;

ViewEvents *ChannelCalibrationView::events() const {
    return m_binding;
}

QVariantMap ChannelCalibrationView::values() const {
    return m_binding->values();
}

void ChannelCalibrationView::applyFields(const QVariantMap &fields) {
    m_binding->applyFields(fields);
}

void ChannelCalibrationView::clearSensitiveFields() {
    m_binding->clearSensitiveFields();
}

void ChannelCalibrationView::showStatus(const QString &message) {
    m_binding->showStatus(message);
}

} // namespace classic
} // namespace ui
} // namespace fosd

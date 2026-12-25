#include "FOSD-Classic-QWidgets/features/visualization/views/docks/disp3dreplaydockpanel.h"
#include "FOSD-Classic-QWidgets/common/FormBinding.h"
#include "FOSD-Classic-QWidgets/common/UiResources.h"
#include "ui_disp3dreplaydockpanel.h"
namespace fosd {
namespace ui {
namespace classic {
ReplayPanelView::ReplayPanelView(QWidget *parent) : QWidget(parent), m_ui(new Ui::Disp3DReplayDockPanel) {
    initializeFosdUiResources();
    m_ui->setupUi(this);
    m_binding = new FormBinding(PanelId::ReplayPanel, this, this);
}

ReplayPanelView::~ReplayPanelView() = default;
ViewEvents *ReplayPanelView::events() const {
    return m_binding;
}

QVariantMap ReplayPanelView::values() const {
    return m_binding->values();
}

void ReplayPanelView::applyFields(const QVariantMap &fields) {
    m_binding->applyFields(fields);
}

void ReplayPanelView::clearSensitiveFields() {
    m_binding->clearSensitiveFields();
}

void ReplayPanelView::showStatus(const QString &message) {
    m_binding->showStatus(message);
}

} // namespace classic
} // namespace ui
} // namespace fosd

#pragma once

#include "FOSD-Classic-QWidgets/features/update/UpdatePreferences.h"

#include <QDialog>

class QListWidget;
class QStackedWidget;
class QLineEdit;
class QSpinBox;
class QCheckBox;

namespace fosd {
namespace ui {
namespace classic {

class SoftwareSettingsDialog final : public QDialog {
    Q_OBJECT
public:
    explicit SoftwareSettingsDialog(QWidget *parent = nullptr);

signals:
    void updateLaunched();

private slots:
    void saveAndClose();
    void checkForUpdates();

private:
    bool eventFilter(QObject *watched, QEvent *event) override;
    void syncTheme();
    UpdatePreferences draftPreferences() const;

    bool m_themeUpdatePending = false;
    QListWidget *m_navigation = nullptr;
    QStackedWidget *m_pages = nullptr;
    QLineEdit *m_manifestUrl = nullptr;
    QSpinBox *m_timeout = nullptr;
    QCheckBox *m_autoCheck = nullptr;
    QCheckBox *m_allowHttp = nullptr;
};

} // namespace classic
} // namespace ui
} // namespace fosd

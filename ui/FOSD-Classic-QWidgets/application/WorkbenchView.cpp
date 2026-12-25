#include "FOSD-Classic-QWidgets/application/WorkbenchView.h"
#include "FOSD-Classic-QWidgets/controls/renderhostwidget.h"
#include <QButtonGroup>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QHeaderView>
#include <QIcon>
#include <QLabel>
#include <QPushButton>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include "FOSD-Classic-QWidgets/common/ViewEvents.h"
#include "FOSD-Classic-QWidgets/features/connection/views/connectwindow.h"
#include "FOSD-Classic-QWidgets/features/connection/views/channlCalibration.h"
#include "FOSD-Classic-QWidgets/features/data/views/dispdata.h"
#include "FOSD-Classic-QWidgets/features/imu/views/ImuAcquisitionView.h"
#include "FOSD-Classic-QWidgets/features/visualization/views/disp3dwindow.h"
#include "FOSD-Classic-QWidgets/features/visualization/views/docks/disp3dinfodockpanel.h"
#include "FOSD-Classic-QWidgets/features/visualization/views/docks/disp3dmodeldockpanel.h"
#include "FOSD-Classic-QWidgets/features/visualization/views/docks/disp3dreplaydockpanel.h"
#include "FOSD-Classic-QWidgets/features/visualization/views/docks/disp3dviewdockpanel.h"
#include "FOSD-Classic-QWidgets/features/visualization/views/keypoints/disp3dkeypointedit.h"
#include "FOSD-Classic-QWidgets/features/visualization/views/keypoints/disp3dkeypointselect.h"
#include "FOSD-Classic-QWidgets/features/update/SoftwareSettingsDialog.h"
#include "FOSD-Classic-QWidgets/controls/switchcontrol.h"
#include <QDesktopServices>
#include <QFileInfo>
#include <QMessageBox>
#include <QTextBrowser>
#include <QUrl>
#include <QTableWidget>
#include <QPalette>
#include <QAction>
#include <QGuiApplication>
#include <QScreen>
#include <QScrollArea>
#include <QCursor>
#include <QTabWidget>
#include <QCoreApplication>

namespace fosd {
namespace ui {
namespace classic {
namespace {
const char *const navigationButtons[] = {"pbtn_JieTiaoYi", "pbtn_3DPlot", "pbtn_Imu"};
QScrollArea *scrollablePanel(QWidget *panel, QWidget *parent) {
    auto *scroll = new QScrollArea(parent);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    panel->setWindowFlags(Qt::Widget);
    scroll->setWidget(panel);
    return scroll;
}

// PanelId → 具体 View 的映射。组装知识只属于组装根，原 common/ViewFactory 已并入此处。
QWidget *createPanelView(PanelId panel, QWidget *parent) {
    switch (panel) {
        case PanelId::Connection:
            return new ConnectionView(parent);
        case PanelId::ChannelCalibration:
            return new ChannelCalibrationView(parent);
        case PanelId::Visualization:
            return new VisualizationView(parent);
        case PanelId::InfoPanel:
            return new InfoPanelView(parent);
        case PanelId::ReplayPanel:
            return new ReplayPanelView(parent);
        case PanelId::ScenePanel:
            return new ScenePanelView(parent);
        case PanelId::ModelPanel:
            return new ModelPanelView(parent);
        case PanelId::KeyPointEdit:
            return new KeyPointEditView(parent);
        case PanelId::KeyPointSelect:
            return new KeyPointSelectView(parent);
        case PanelId::HardwareData:
            return new HardwareDataView(parent);
        case PanelId::Main:
            // 主窗口即 WorkbenchView 自身，调用处直接复用 this，不会走到这里。
            return nullptr;
    }
    return nullptr;
}
} // namespace

WorkbenchView::WorkbenchView(QWidget *parent) : MainWindowView(parent) {
    setWindowTitle(tr("FOSD Monitor"));
    setWindowIcon(QIcon(":/fosd-ui/icons/xidian.ico"));

    // Capture/bind each form before nesting other forms in it. Values are also
    // filtered at runtime by fosdPanelRoot, so sibling fields never leak.
    for (int index = int(PanelId::Main); index <= int(PanelId::HardwareData); ++index) {
        const auto panel = PanelId(index);
        QWidget *widget = panel == PanelId::Main ? this : createPanelView(panel, this);

        if (widget != this) {
            widget->setWindowFlag(Qt::Window, true);
            widget->hide();
        }
        m_panels.insert(index, widget);
    }

    m_pages = findChild<QStackedWidget *>("stackedWidget");
    // Dense acquisition forms can scroll when Windows DPI leaves less room.
    // Keep the 3D workspace sized to its viewport so the render stays visible.
    m_pages->addWidget(scrollablePanel(panelWidget(PanelId::Connection), m_pages));
    auto *visualizationPage = panelWidget(PanelId::Visualization);
    visualizationPage->setWindowFlags(Qt::Widget);
    m_pages->addWidget(visualizationPage);
    m_imuView = new ImuAcquisitionView(m_pages);
    m_pages->addWidget(scrollablePanel(m_imuView, m_pages));
    auto *navigation = new QButtonGroup(this);
    for (const auto &name : navigationButtons) {
        auto *button = findChild<QPushButton *>(name);
        button->setCheckable(true);
        navigation->addButton(button);
    }
    navigation->setExclusive(true);
    selectPage(0);
    const QMap<int, QString> titles{{int(PanelId::ChannelCalibration), tr("通道与系数标定")},
                                    {int(PanelId::KeyPointEdit), tr("关键点编辑")},
                                    {int(PanelId::KeyPointSelect), tr("关键点选择")},
                                    {int(PanelId::HardwareData), tr("硬件数据")}};
    for (auto title = titles.constBegin(); title != titles.constEnd(); ++title)
        panelWidget(PanelId(title.key()))->setWindowTitle(title.value());

    auto *visualization = qobject_cast<QMainWindow *>(
        panelWidget(PanelId::Visualization)); // Visualization 转化为 QMainWindow
    const QVector<PanelId> docks{PanelId::ModelPanel, PanelId::ScenePanel, PanelId::InfoPanel,
                                 PanelId::ReplayPanel};
    const QStringList dockTitles{tr("模型配置"), tr("场景与相机"), tr("模型信息"), tr("数据回放")};
    for (int index = 0; index < docks.size(); ++index) {
        auto *dock = new QDockWidget(dockTitles[index], visualization);
        dock->setObjectName(QStringLiteral("fosdDock%1").arg(index));
        auto *page = panelWidget(docks[index]);
        // All tabified docks share the tallest panel's minimum height.
        if (docks[index] == PanelId::ModelPanel || docks[index] == PanelId::ScenePanel) {
            dock->setWidget(scrollablePanel(page, dock));
        } else {
            page->setWindowFlags(Qt::Widget);
            dock->setWidget(page);
        }
        visualization->addDockWidget(Qt::LeftDockWidgetArea, dock);
        m_docks.insert(int(docks[index]), dock);
    }
    auto *modelDock = m_docks.value(int(PanelId::ModelPanel));
    for (auto panel : docks.mid(1))
        visualization->tabifyDockWidget(modelDock, m_docks.value(int(panel)));
    visualization->setTabPosition(Qt::LeftDockWidgetArea, QTabWidget::North);
    visualization->resizeDocks({modelDock}, {280}, Qt::Horizontal);
    modelDock->raise();

    for (auto *table : findChildren<QTableWidget *>()) {
        table->setEditTriggers(QAbstractItemView::NoEditTriggers);
        table->setSelectionBehavior(QAbstractItemView::SelectRows);
        table->horizontalHeader()->setStretchLastSection(true);
    }
    auto *data = panelWidget(PanelId::HardwareData)->findChild<QTableWidget *>("tableWidget");
    data->setColumnCount(4);
    data->setHorizontalHeaderLabels({tr("IFE 输入"), tr("波长源序号"), tr("校准波长 (nm)"),
                                     tr("标定应变")});

    setModelAvailable(false);
    applyFields({{"switch_Style", true}});
    applyTheme(true);
    initializeWindowGeometry();

    auto *guideButton = findChild<QPushButton *>("pbtn_UserGuide");
    if (guideButton) {
        connect(guideButton, &QPushButton::clicked, this, [this] {
            const QString appDir = QCoreApplication::applicationDirPath();
            const QStringList htmlCandidates{
                appDir + "/docs/user-guide.html",
                appDir + "/docs/解调仪上位机使用指南-V1.0.html",
                appDir + "/../docs/user-guide.html",
                appDir + "/../../../doc/user-guides/解调仪上位机使用指南-V1.0.html",
            };
            QString htmlPath;
            for (const auto &candidate : htmlCandidates) {
                const QFileInfo info(candidate);
                if (info.exists() && info.isFile()) {
                    htmlPath = info.absoluteFilePath();
                    break;
                }
            }
            if (htmlPath.isEmpty()) {
                QMessageBox::information(
                    this, tr("操作指南"),
                    tr("未找到操作指南文件（docs/user-guide.html）。请确认软件安装目录完整。"));
                return;
            }
            const QStringList docxCandidates{
                appDir + "/docs/解调仪上位机使用指南-V1.0.docx",
                appDir + "/../../../doc/user-guides/解调仪上位机使用指南-V1.0.docx",
            };
            QString docxPath;
            for (const auto &candidate : docxCandidates) {
                const QFileInfo info(candidate);
                if (info.exists() && info.isFile()) {
                    docxPath = info.absoluteFilePath();
                    break;
                }
            }
            const auto *themeSwitch = findChild<SwitchControl *>("switch_Style");
            const bool dark = themeSwitch && themeSwitch->isToggled();

            QDialog dialog(this);
            dialog.setObjectName("dialog_UserGuide");
            dialog.setWindowTitle(tr("操作指南 — 解调仪上位机使用指南 V1.0"));
            dialog.resize(940, 700);
            auto *layout = new QVBoxLayout(&dialog);
            auto *toolbar = new QHBoxLayout();
            auto *homeButton = new QPushButton(tr("返回顶部 / 目录"), &dialog);
            auto *openDocxButton = new QPushButton(tr("打开 Word 原文"), &dialog);
            openDocxButton->setVisible(!docxPath.isEmpty());
            auto *closeButton = new QPushButton(tr("关闭"), &dialog);
            toolbar->addWidget(homeButton);
            toolbar->addWidget(openDocxButton);
            toolbar->addStretch(1);
            toolbar->addWidget(closeButton);
            layout->addLayout(toolbar);

            auto *browser = new QTextBrowser(&dialog);
            browser->setObjectName("browser_UserGuide");
            browser->setOpenExternalLinks(true);
            browser->setSearchPaths({QFileInfo(htmlPath).absolutePath()});
            browser->document()->setDefaultStyleSheet(
                dark ? QStringLiteral(
                           "body { background-color: #182231; color: #dbe7f5; }"
                           "h1, h2, h3, h4 { color: #f0f6fc; }"
                           "a { color: #73b7ff; }"
                           "table { border-color: #3d516b; }"
                           "th { background-color: #223044; }"
                           "th, td { border-color: #3d516b; }"
                           ".toc { background-color: #1f2b3d; border-color: #3d516b; }")
                     : QStringLiteral(
                           "body { background-color: #ffffff; color: #1e293b; }"
                           "h1, h2, h3, h4 { color: #0f172a; }"
                           "a { color: #1d4ed8; }"
                           "table { border-color: #cbd5e1; }"
                           "th { background-color: #f1f5f9; }"
                           "th, td { border-color: #cbd5e1; }"
                           ".toc { background-color: #f8fafc; border-color: #cbd5e1; }"));
            browser->setSource(QUrl::fromLocalFile(htmlPath));
            layout->addWidget(browser, 1);

            connect(homeButton, &QPushButton::clicked, browser, &QTextBrowser::home);
            connect(openDocxButton, &QPushButton::clicked, &dialog, [docxPath] {
                QDesktopServices::openUrl(QUrl::fromLocalFile(docxPath));
            });
            connect(closeButton, &QPushButton::clicked, &dialog, &QDialog::accept);
            dialog.exec();
        });
    }

    auto *settingsButton = findChild<QPushButton *>("pbtn_Settings");
    connect(settingsButton, &QPushButton::clicked, this, [this] {
        SoftwareSettingsDialog dialog(this);
        connect(&dialog, &SoftwareSettingsDialog::updateLaunched, qApp, &QCoreApplication::quit);
        dialog.exec();
    });
}

WorkbenchView::~WorkbenchView() = default;

void WorkbenchView::initializeWindowGeometry() {
    // Calculate in logical pixels, using the display under the pointer and
    // excluding taskbars. This is only the initial size, not an aspect lock.
    auto *screen = QGuiApplication::screenAt(QCursor::pos());
    if (!screen)
        screen = QGuiApplication::primaryScreen();
    if (!screen)
        return;
    ensurePolished();
    layout()->activate();
    const QRect available = screen->availableGeometry();
    const QSize minimum = minimumSize().expandedTo(minimumSizeHint());
    const int minimumUnits = qMax((minimum.width() + 15) / 16, (minimum.height() + 8) / 9);
    const int screenUnits = qMin(available.width() / 16, available.height() / 9);
    const int preferredUnits = qMin(int(available.width() * 0.94) / 16,
                                   int(available.height() * 0.94) / 9);
    if (minimumUnits <= screenUnits) {
        const int units = qMax(preferredUnits, minimumUnits);
        resize(16 * units, 9 * units);
    } else {
        // Fit each dimension independently when 16:9 cannot fit the page
        // minimum. Qt still enforces the minimum needed by the controls.
        const QSize preferred(16 * preferredUnits, 9 * preferredUnits);
        resize(preferred.expandedTo(minimum).boundedTo(available.size()));
    }
    move(available.left() + qMax(0, (available.width() - width()) / 2),
         available.top() + qMax(0, (available.height() - height()) / 2));
    if (auto *visualization = qobject_cast<QMainWindow *>(panelWidget(PanelId::Visualization))) {
        if (auto *modelDock = m_docks.value(int(PanelId::ModelPanel))) {
            // Reserve space for the four dock titles, including tab padding.
            int tabsWidth = 0;
            for (auto *dock : m_docks)
                tabsWidth += dock->fontMetrics().horizontalAdvance(dock->windowTitle()) + 16;
            const int dockWidth = qBound(280, qMin(tabsWidth, width() / 3), 360);
            visualization->resizeDocks({modelDock}, {dockWidth}, Qt::Horizontal);
        }
    }
}

void WorkbenchView::setModelAvailable(bool available) {
    renderHost()->setModelAvailable(available);
    auto *hint = panelWidget(PanelId::Visualization)->findChild<QWidget *>("widget_ModelPlaceholder");
    hint->setVisible(!available);
    if (!available)
        hint->raise();
    // Gate parent containers so child-specific states (e.g. gradient top color)
    // continue to follow their own rules while model availability changes.
    for (auto panel : {PanelId::ScenePanel, PanelId::KeyPointEdit, PanelId::KeyPointSelect})
        panelWidget(panel)->setEnabled(available);
    auto *model = panelWidget(PanelId::ModelPanel);
    model->findChild<QWidget *>("widget_ModelControls")->setEnabled(available);
    model->findChild<QPushButton *>("pbtn_ModelClear")->setEnabled(available);
}
IView *WorkbenchView::panelView(PanelId panel) const {
    return dynamic_cast<IView *>(panelWidget(panel));
}

QWidget *WorkbenchView::panelWidget(PanelId panel) const { //
    return m_panels.value(int(panel), nullptr);
}

RenderHostWidget *WorkbenchView::renderHost() const {
    return panelWidget(PanelId::Visualization)->findChild<RenderHostWidget *>("vtk_openGL");
}

void WorkbenchView::selectPage(int index) {
    if (index < 0 || index >= m_pages->count())
        return;
    m_pages->setCurrentIndex(index);
    findChild<QPushButton *>(navigationButtons[index])->setChecked(true);
}

void WorkbenchView::showPanel(PanelId panel) {
    if (m_docks.contains(int(panel))) {
        selectPage(1);
        auto *dock = m_docks.value(int(panel));
        dock->show();
        dock->raise();
    } else if (auto *widget = panelWidget(panel)) {
        widget->show();
        widget->raise();
        widget->activateWindow();
    }
}

void WorkbenchView::closePanel(PanelId panel) {
    if (auto *view = panelView(panel))
        view->clearSensitiveFields();
    if (auto *widget = panelWidget(panel))
        widget->close();
}

void WorkbenchView::windowAction(PanelId panel, WindowAction action) {
    QWidget *widget = panelWidget(panel);
    if (!widget)
        return;
    switch (action) {
        case WindowAction::Minimize:
            widget->showMinimized();
            break;
        case WindowAction::ToggleFullScreen:
            if (widget->isFullScreen())
                widget->showNormal();
            else
                widget->showFullScreen();
            break;
    }
}

void WorkbenchView::applyTheme(bool dark) {
    // Native subcontrols and popup windows must follow the stylesheet as well.
    QPalette colors;
    colors.setColor(QPalette::Window, QColor(dark ? "#171e2b" : "#f1f4f8"));
    colors.setColor(QPalette::WindowText, QColor(dark ? "#e6edf7" : "#243247"));
    colors.setColor(QPalette::Base, QColor(dark ? "#182231" : "#ffffff"));
    colors.setColor(QPalette::AlternateBase, QColor(dark ? "#202a3a" : "#edf1f6"));
    colors.setColor(QPalette::Text, colors.color(QPalette::WindowText));
    colors.setColor(QPalette::Button, QColor(dark ? "#29364a" : "#f6f8fb"));
    colors.setColor(QPalette::ButtonText, colors.color(QPalette::WindowText));
    colors.setColor(QPalette::Highlight, QColor(dark ? "#357cca" : "#2563aa"));
    colors.setColor(QPalette::HighlightedText, Qt::white);
    colors.setColor(QPalette::ToolTipBase, QColor(dark ? "#202a3a" : "#ffffff"));
    colors.setColor(QPalette::ToolTipText, colors.color(QPalette::WindowText));
    for (auto role : {QPalette::WindowText, QPalette::Text, QPalette::ButtonText})
        colors.setColor(QPalette::Disabled, role, QColor(dark ? "#8392a8" : "#7b899c"));
    setPalette(colors);
    const QString mode = dark ? QStringLiteral("dark") : QStringLiteral("light");
    const QMap<QString, QString> toolbarIcons{{"actionModelDock", "cube"}, {"actionInforDock", "info"},
        {"actionViewDock", "scene"}, {"actionReplayDock", "replay"}, {"actionStart", "play"},
        {"actionPause", "pause"}, {"actionStop", "stop"}, {"actionReset", "reset"}};
    for (auto it = toolbarIcons.constBegin(); it != toolbarIcons.constEnd(); ++it)
        panelWidget(PanelId::Visualization)->findChild<QAction *>(it.key())->setIcon(
            QIcon(QString(":/fosd-ui/icons/%1-%2.svg").arg(it.value(), mode)));
    const QString navIcons[] = {QStringLiteral("wave"), QStringLiteral("cube"), QStringLiteral("scene")};
    for (int i = 0; i < m_pages->count(); ++i) {
        const auto &symbol = navIcons[i];
        QIcon icon;
        icon.addFile(QString(":/fosd-ui/icons/%1-%2.svg").arg(symbol, mode), QSize(), QIcon::Normal, QIcon::Off);
        const QString activeMode = symbol == "scene" ? QStringLiteral("dark") : QStringLiteral("active");
        icon.addFile(QString(":/fosd-ui/icons/%1-%2.svg").arg(symbol, activeMode), QSize(), QIcon::Normal, QIcon::On);
        findChild<QPushButton *>(navigationButtons[i])->setIcon(icon);
    }
    QFile style(dark ? ":/fosd-ui/styles/dark.qss" : ":/fosd-ui/styles/light.qss");
    if (style.open(QIODevice::ReadOnly))
        setStyleSheet(QString::fromUtf8(style.readAll()));
    if (auto *connection = qobject_cast<ConnectionView *>(panelWidget(PanelId::Connection)))
        connection->setSpectrumTheme(dark);
    // QSS can overwrite individual roles in QWidget::palette(). Keep the
    // original theme palette available to child windows.
    setProperty("fosdThemePalette", colors);
}

QString WorkbenchView::chooseFile(bool save, const QString &title, const QString &filter) {
    return save ? QFileDialog::getSaveFileName(this, title, QString(), filter)
                : QFileDialog::getOpenFileName(this, title, QString(), filter);
}

QString WorkbenchView::chooseDirectory(const QString &title, const QString &directory) {
    return QFileDialog::getExistingDirectory(this, title, directory);
}
} // namespace classic
} // namespace ui
} // namespace fosd

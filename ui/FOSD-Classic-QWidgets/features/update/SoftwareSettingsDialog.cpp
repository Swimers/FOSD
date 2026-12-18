#include "FOSD-Classic-QWidgets/features/update/SoftwareSettingsDialog.h"

#include "FOSD-Classic-QWidgets/features/update/UpdateCheckDialog.h"
#include "FOSD-Classic-QWidgets/common/UiResources.h"

#include <QCheckBox>
#include <QCoreApplication>
#include <QGuiApplication>
#include <QFormLayout>
#include <QEvent>
#include <QTimer>
#include <QFrame>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPalette>
#include <QPushButton>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>

namespace fosd {
namespace ui {
namespace classic {
namespace {
QFrame *makeCard(QWidget *parent) {
    auto *card = new QFrame(parent);
    card->setObjectName(QStringLiteral("settingsCard"));
    card->setFrameShape(QFrame::NoFrame);
    return card;
}

QWidget *makePageTitle(const QString &title, const QString &subtitle, QWidget *parent) {
    auto *header = new QWidget(parent);
    auto *layout = new QVBoxLayout(header);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(5);
    auto *heading = new QLabel(title, header);
    heading->setProperty("settingsRole", "pageTitle");
    heading->setTextFormat(Qt::PlainText);
    auto *description = new QLabel(subtitle, header);
    description->setProperty("settingsRole", "hint");
    description->setTextFormat(Qt::PlainText);
    description->setWordWrap(true);
    layout->addWidget(heading);
    layout->addWidget(description);
    return header;
}

QLabel *makeSectionTitle(const QString &text, QWidget *parent) {
    auto *label = new QLabel(text, parent);
    label->setProperty("settingsRole", "sectionTitle");
    return label;
}
} // namespace

SoftwareSettingsDialog::SoftwareSettingsDialog(QWidget *parent) : QDialog(parent) {
    initializeFosdUiResources();
    setObjectName(QStringLiteral("softwareSettingsDialog"));
    setWindowTitle(tr("软件设置"));
    setWindowFlag(Qt::WindowContextHelpButtonHint, false);
    setModal(true);
    resize(820, 560);
    setMinimumSize(760, 520);
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->setSpacing(0);
    auto *body = new QHBoxLayout;
    body->setContentsMargins(0, 0, 0, 0);
    body->setSpacing(0);
    m_navigation = new QListWidget(this);
    m_navigation->setObjectName(QStringLiteral("settingsNavigation"));
    m_navigation->setFixedWidth(175);
    for (const QString &name : {tr("常规"), tr("更新"), tr("关于")})
        m_navigation->addItem(name);
    body->addWidget(m_navigation);

    auto *right = new QWidget(this);
    right->setObjectName(QStringLiteral("settingsContent"));
    auto *rightLayout = new QVBoxLayout(right);
    rightLayout->setContentsMargins(28, 24, 28, 18);
    rightLayout->setSpacing(16);
    m_pages = new QStackedWidget(right);
    m_pages->setObjectName(QStringLiteral("settingsPages"));
    rightLayout->addWidget(m_pages, 1);

    auto *generalPage = new QWidget(m_pages);
    auto *generalLayout = new QVBoxLayout(generalPage);
    generalLayout->setContentsMargins(0, 0, 0, 0);
    generalLayout->addWidget(makePageTitle(tr("常规设置"), tr("软件通用选项将在这里逐步提供。"), generalPage));
    auto *generalCard = makeCard(generalPage);
    auto *generalCardLayout = new QVBoxLayout(generalCard);
    generalCardLayout->setContentsMargins(18, 18, 18, 18);
    generalCardLayout->addWidget(makeSectionTitle(tr("界面与行为"), generalCard));
    auto *generalHint = new QLabel(tr("当前主题和工作台行为沿用主窗口设置。后续可在此扩展语言、外观与启动选项。"), generalCard);
    generalHint->setWordWrap(true);
    generalHint->setProperty("settingsRole", "hint");
    generalCardLayout->addWidget(generalHint);
    generalCardLayout->addStretch(1);
    generalLayout->addWidget(generalCard, 1);
    m_pages->addWidget(generalPage);

    auto *updatePage = new QWidget(m_pages);
    auto *updateLayout = new QVBoxLayout(updatePage);
    updateLayout->setContentsMargins(0, 0, 0, 0);
    updateLayout->setSpacing(14);
    updateLayout->addWidget(makePageTitle(tr("软件更新"), tr("通过 GitHub Releases 检查版本并查看发行说明。"), updatePage));
    auto *updateCard = makeCard(updatePage);
    auto *updateCardLayout = new QVBoxLayout(updateCard);
    updateCardLayout->setContentsMargins(18, 16, 18, 18);
    updateCardLayout->setSpacing(12);
    updateCardLayout->addWidget(makeSectionTitle(tr("更新源"), updateCard));
    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->setHorizontalSpacing(16);
    form->setVerticalSpacing(12);
    m_manifestUrl = new QLineEdit(updateCard);
    m_manifestUrl->setObjectName(QStringLiteral("updateManifestUrl"));
    m_manifestUrl->setPlaceholderText(defaultUpdateManifestUrl());
    m_manifestUrl->setClearButtonEnabled(true);
    form->addRow(tr("清单地址"), m_manifestUrl);
    m_timeout = new QSpinBox(updateCard);
    m_timeout->setObjectName(QStringLiteral("updateTimeoutSeconds"));
    m_timeout->setRange(1, 30);
    m_timeout->setMinimumHeight(42);
    m_timeout->setButtonSymbols(QAbstractSpinBox::UpDownArrows);
    m_timeout->setSuffix(tr(" 秒"));
    form->addRow(tr("连接超时"), m_timeout);
    updateCardLayout->addLayout(form);

    m_autoCheck = new QCheckBox(tr("启动软件时自动检查更新"), updateCard);
    m_autoCheck->setObjectName(QStringLiteral("checkUpdatesOnStartup"));
    updateCardLayout->addWidget(m_autoCheck);
    auto *securityHint = new QLabel(tr("仅支持公开 GitHub Releases 的 HTTPS 清单地址。清空地址并保存可恢复默认更新源。"), updateCard);
    securityHint->setWordWrap(true);
    securityHint->setProperty("settingsRole", "smallHint");
    updateCardLayout->addWidget(securityHint);
    auto *checkRow = new QHBoxLayout;
    auto *checkHint = new QLabel(tr("检查结果会显示版本号和发行说明。"), updateCard);
    checkHint->setProperty("settingsRole", "hint");
    checkRow->addWidget(checkHint, 1);
    auto *checkButton = new QPushButton(tr("立即检查"), updateCard);
    checkButton->setObjectName(QStringLiteral("checkUpdatesNowButton"));
    checkRow->addWidget(checkButton);
    updateCardLayout->addLayout(checkRow);
    updateLayout->addWidget(updateCard, 1);
    m_pages->addWidget(updatePage);

    auto *aboutPage = new QWidget(m_pages);
    auto *aboutLayout = new QVBoxLayout(aboutPage);
    aboutLayout->setContentsMargins(0, 0, 0, 0);
    aboutLayout->addWidget(makePageTitle(tr("关于软件"), tr("产品信息与后续扩展入口。"), aboutPage));
    auto *aboutCard = makeCard(aboutPage);
    auto *aboutCardLayout = new QVBoxLayout(aboutCard);
    aboutCardLayout->setContentsMargins(18, 18, 18, 18);
    aboutCardLayout->addWidget(makeSectionTitle(tr("FOSD Monitor"), aboutCard));
    aboutCardLayout->addWidget(new QLabel(tr("版本：%1").arg(QCoreApplication::applicationVersion()), aboutCard));
    aboutCardLayout->addWidget(new QLabel(tr("Windows 桌面工作台"), aboutCard));
    aboutCardLayout->addStretch(1);
    aboutLayout->addWidget(aboutCard, 1);
    m_pages->addWidget(aboutPage);
    body->addWidget(right, 1);
    outer->addLayout(body, 1);

    auto *footer = new QWidget(this);
    footer->setObjectName(QStringLiteral("settingsFooter"));
    auto *footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(18, 10, 18, 10);
    footerLayout->addStretch(1);
    auto *cancel = new QPushButton(tr("取消"), footer);
    cancel->setObjectName(QStringLiteral("cancelSettingsButton"));
    auto *save = new QPushButton(tr("保存并关闭"), footer);
    save->setObjectName(QStringLiteral("saveSettingsButton"));
    footerLayout->addWidget(cancel);
    footerLayout->addWidget(save);
    outer->addWidget(footer);

    const UpdatePreferences saved = loadUpdatePreferences();
    m_manifestUrl->setText(saved.manifestUrl);
    m_timeout->setValue(saved.timeoutSeconds);
    m_autoCheck->setChecked(saved.checkOnStartup);
    m_navigation->setCurrentRow(0);
    connect(m_navigation, &QListWidget::currentRowChanged, m_pages, &QStackedWidget::setCurrentIndex);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(save, &QPushButton::clicked, this, &SoftwareSettingsDialog::saveAndClose);
    connect(checkButton, &QPushButton::clicked, this, &SoftwareSettingsDialog::checkForUpdates);
    syncTheme();
    if (parentWidget())
        parentWidget()->window()->installEventFilter(this);
}

bool SoftwareSettingsDialog::eventFilter(QObject *watched, QEvent *event) {
    const bool themePropertyChanged = event->type() == QEvent::DynamicPropertyChange &&
        static_cast<QDynamicPropertyChangeEvent *>(event)->propertyName() == "fosdThemePalette";
    if (parentWidget() && watched == parentWidget()->window() &&
        (themePropertyChanged || event->type() == QEvent::PaletteChange || event->type() == QEvent::StyleChange) &&
        !m_themeUpdatePending) {
        // Workbench applies its palette and stylesheet together. Read the final
        // palette after both changes, without restyling during event delivery.
        m_themeUpdatePending = true;
        QTimer::singleShot(0, this, [this] {
            m_themeUpdatePending = false;
            syncTheme();
        });
    }
    return QDialog::eventFilter(watched, event);
}

void SoftwareSettingsDialog::syncTheme() {
    const QWidget *host = parentWidget() ? parentWidget()->window() : nullptr;
    const QVariant theme = host ? host->property("fosdThemePalette") : QVariant();
    const QPalette colors = theme.canConvert<QPalette>() ? theme.value<QPalette>()
        : host ? host->palette() : QGuiApplication::palette();
    setProperty("fosdThemePalette", colors);
    const bool dark = colors.color(QPalette::Window).lightness() < 128;
    setPalette(colors);
    QString style = QStringLiteral(
        "QDialog#softwareSettingsDialog { background-color:@window; color:@text; }"
        "QDialog#softwareSettingsDialog QWidget { color:@text; background-color:transparent;"
        " font-family:'Microsoft YaHei UI','Segoe UI',sans-serif; font-size:13px; }"
        "QDialog#softwareSettingsDialog QWidget#settingsContent { background-color:@window; }"
        "QDialog#softwareSettingsDialog QFrame#settingsCard { background-color:@card; border:1px solid @border; border-radius:9px; }"
        "QDialog#softwareSettingsDialog QWidget#settingsFooter { background-color:@card; border-top:1px solid @border; }"
        "QDialog#softwareSettingsDialog QLabel[settingsRole='pageTitle'] { font-size:21px; font-weight:600; }"
        "QDialog#softwareSettingsDialog QLabel[settingsRole='sectionTitle'] { font-size:15px; font-weight:600; }"
        "QDialog#softwareSettingsDialog QLabel[settingsRole='hint'] { color:@muted; }"
        "QDialog#softwareSettingsDialog QLabel[settingsRole='smallHint'] { color:@muted; font-size:12px; }"
        "QDialog#softwareSettingsDialog QListWidget#settingsNavigation { background-color:@alternate; color:@text; border:0; padding:8px; outline:0; }"
        "QDialog#softwareSettingsDialog QListWidget::item { padding:12px 14px; border-radius:6px; color:@text; }"
        "QDialog#softwareSettingsDialog QListWidget::item:selected { background-color:@selected; color:@text; font-weight:600; }"
        "QDialog#softwareSettingsDialog QLineEdit, QDialog#softwareSettingsDialog QSpinBox {"
        " min-height:32px; color:@text; selection-color:#ffffff; selection-background-color:@accent;"
        " border:1px solid @border; border-radius:5px; padding:2px 8px; background-color:@base; }"
        "QDialog#softwareSettingsDialog QLineEdit:focus, QDialog#softwareSettingsDialog QSpinBox:focus { border-color:@accent; }"
        "QDialog#softwareSettingsDialog QSpinBox { padding-right:36px; }"
        "QDialog#softwareSettingsDialog QSpinBox::up-button { subcontrol-origin:border; subcontrol-position:top right;"
        " width:30px; height:20px; background-color:@button; border-left:1px solid @border; border-bottom:1px solid @border; border-top-right-radius:4px; }"
        "QDialog#softwareSettingsDialog QSpinBox::down-button { subcontrol-origin:border; subcontrol-position:bottom right;"
        " width:30px; height:20px; background-color:@button; border-left:1px solid @border; border-bottom-right-radius:4px; }"
        "QDialog#softwareSettingsDialog QSpinBox::up-button:hover, QDialog#softwareSettingsDialog QSpinBox::down-button:hover { background-color:@hover; }"
        "QDialog#softwareSettingsDialog QSpinBox::up-button:pressed, QDialog#softwareSettingsDialog QSpinBox::down-button:pressed { background-color:@selected; }"
        "QDialog#softwareSettingsDialog QSpinBox::up-button:off, QDialog#softwareSettingsDialog QSpinBox::down-button:off,"
        "QDialog#softwareSettingsDialog QSpinBox::up-button:disabled, QDialog#softwareSettingsDialog QSpinBox::down-button:disabled { background-color:@alternate; }"
        "QDialog#softwareSettingsDialog QSpinBox::up-arrow { image:url(:/fosd-ui/icons/chevron-up-@mode.svg); width:12px; height:12px; }"
        "QDialog#softwareSettingsDialog QSpinBox::down-arrow { image:url(:/fosd-ui/icons/chevron-@mode.svg); width:12px; height:12px; }"
        "QDialog#softwareSettingsDialog QSpinBox::up-arrow:off, QDialog#softwareSettingsDialog QSpinBox::down-arrow:off { width:8px; height:8px; }"
        "QDialog#softwareSettingsDialog QCheckBox { spacing:6px; }"
        "QDialog#softwareSettingsDialog QCheckBox::indicator { width:14px; height:14px; border:1px solid @muted; border-radius:3px; background-color:@base; }"
        "QDialog#softwareSettingsDialog QCheckBox::indicator:checked { background-color:@accent; border-color:@accent; image:url(:/fosd-ui/icons/check.svg); }"
        "QDialog#softwareSettingsDialog QPushButton { min-height:34px; color:@text; border:1px solid @border; border-radius:6px; padding:4px 16px; background-color:@button; }"
        "QDialog#softwareSettingsDialog QPushButton:hover { background-color:@hover; }"
        "QDialog#softwareSettingsDialog QPushButton:default { color:@text; background-color:@button; }"
        "QDialog#softwareSettingsDialog QPushButton:disabled { color:@disabled; background-color:@alternate; }"
        "QDialog#softwareSettingsDialog QPushButton#saveSettingsButton { color:#ffffff; background-color:#1769aa; border-color:#1769aa; font-weight:600; }"
        "QDialog#softwareSettingsDialog QPushButton#saveSettingsButton:hover { background-color:#12578f; border-color:#12578f; }"
        "QDialog#softwareSettingsDialog QPushButton#saveSettingsButton:pressed { background-color:#0f4b7b; border-color:#0f4b7b; }"
        "QDialog#softwareSettingsDialog QPushButton#saveSettingsButton:disabled { background-color:@disabled; border-color:@disabled; }");
    style.replace(QStringLiteral("@window"), colors.color(QPalette::Window).name());
    style.replace(QStringLiteral("@text"), colors.color(QPalette::WindowText).name());
    style.replace(QStringLiteral("@base"), colors.color(QPalette::Base).name());
    style.replace(QStringLiteral("@card"), colors.color(QPalette::AlternateBase).name());
    style.replace(QStringLiteral("@alternate"), colors.color(QPalette::AlternateBase).name());
    style.replace(QStringLiteral("@button"), colors.color(QPalette::Button).name());
    style.replace(QStringLiteral("@accent"), colors.color(QPalette::Highlight).name());
    style.replace(QStringLiteral("@disabled"), colors.color(QPalette::Disabled, QPalette::Text).name());
    style.replace(QStringLiteral("@border"), dark ? QStringLiteral("#3a4a61") : QStringLiteral("#cbd6e2"));
    style.replace(QStringLiteral("@muted"), dark ? QStringLiteral("#b1bfd2") : QStringLiteral("#596a7e"));
    style.replace(QStringLiteral("@selected"), dark ? QStringLiteral("#28486b") : QStringLiteral("#d9eaff"));
    style.replace(QStringLiteral("@hover"), dark ? QStringLiteral("#33455f") : QStringLiteral("#edf4fc"));
    style.replace(QStringLiteral("@mode"), dark ? QStringLiteral("dark") : QStringLiteral("light"));
    setStyleSheet(style);
}

UpdatePreferences SoftwareSettingsDialog::draftPreferences() const {
    UpdatePreferences preferences;
    const QString address = m_manifestUrl->text().trimmed();
    if (!address.isEmpty())
        preferences.manifestUrl = address;
    preferences.timeoutSeconds = m_timeout->value();
    preferences.checkOnStartup = m_autoCheck->isChecked();
    return preferences;
}

void SoftwareSettingsDialog::saveAndClose() {
    const UpdatePreferences preferences = draftPreferences();
    if (!isGitHubUpdateManifestUrl(QUrl(preferences.manifestUrl))) {
        m_navigation->setCurrentRow(1);
        m_manifestUrl->setFocus();
        QMessageBox::warning(this, tr("更新源地址无效"),
                             tr("请输入公开 GitHub Releases 的 HTTPS manifest.json 地址，或留空以恢复默认地址。"));
        return;
    }
    saveUpdatePreferences(preferences);
    accept();
}

void SoftwareSettingsDialog::checkForUpdates() {
    const UpdatePreferences preferences = draftPreferences();
    UpdateCheckDialog dialog(preferences, QCoreApplication::applicationVersion(), false, this);
    connect(&dialog, &UpdateCheckDialog::updateLaunched, this, &SoftwareSettingsDialog::updateLaunched);
    dialog.exec();
    if (dialog.updateStarted()) {
        saveUpdatePreferences(preferences);
        accept();
    }
}

} // namespace classic
} // namespace ui
} // namespace fosd

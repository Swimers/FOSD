#include "FOSD-Classic-QWidgets/application/ClassicWorkbench.h"
#include "FOSD-Classic-QWidgets/common/UiResources.h"
#include "FOSD-Classic-QWidgets/features/update/UpdateCheckDialog.h"
#include "FOSD-Classic-QWidgets/features/update/UpdatePreferences.h"
#include <QApplication>
#include <QTimer>
#include <QMessageBox>
#include <QFileDialog>
#include "logging/LoggingControl.h"
#include "logging/interfaces/LogCategories.h"
#include "config/ParameterStore.h"
#include "config/interfaces/CoreParameters.h"
#include <QCoreApplication>
#include <QIcon>
#include <QStyleFactory>
#include <QSurfaceFormat>
#include <QVTKOpenGLNativeWidget.h>
#include <vtkAutoInit.h>
#ifndef FOSD_CLASSIC_VERSION
#define FOSD_CLASSIC_VERSION "3.6.8"
#endif
#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

VTK_MODULE_INIT(vtkRenderingOpenGL2);
VTK_MODULE_INIT(vtkRenderingFreeType);
VTK_MODULE_INIT(vtkInteractionStyle);

#ifdef Q_OS_WIN
namespace {
double queryWindowsDisplayScale() {
    UINT dpiX = 96;
    UINT dpiY = 96;
    POINT cursorPos{};
    HMONITOR monitor = nullptr;
    if (GetCursorPos(&cursorPos))
        monitor = MonitorFromPoint(cursorPos, MONITOR_DEFAULTTONEAREST);
    if (!monitor)
        monitor = MonitorFromWindow(nullptr, MONITOR_DEFAULTTOPRIMARY);

    if (monitor) {
        if (HMODULE shcore = LoadLibraryW(L"Shcore.dll")) {
            using GetDpiForMonitorFn = HRESULT(WINAPI *)(HMONITOR, int, UINT *, UINT *);
            auto getDpiForMonitor =
                reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(shcore, "GetDpiForMonitor"));
            if (getDpiForMonitor &&
                SUCCEEDED(getDpiForMonitor(monitor, 0 /* MDT_EFFECTIVE_DPI */, &dpiX, &dpiY)) &&
                dpiX > 0) {
                FreeLibrary(shcore);
                return static_cast<double>(dpiX) / 96.0;
            }
            FreeLibrary(shcore);
        }
    }

    if (HDC dc = GetDC(nullptr)) {
        const int logPixels = GetDeviceCaps(dc, LOGPIXELSX);
        ReleaseDC(nullptr, dc);
        if (logPixels > 0)
            return static_cast<double>(logPixels) / 96.0;
    }
    return 1.0;
}

void configureHighDpiEnvironment() {
    // Respect explicit user overrides if already configured in the environment.
    if (!qEnvironmentVariableIsEmpty("QT_SCALE_FACTOR") ||
        !qEnvironmentVariableIsEmpty("QT_SCREEN_SCALE_FACTORS")) {
        return;
    }
    // Disable Qt 5.12's integer-rounding auto scaling (125% -> 1x, 150% -> 2x)
    // and apply the exact Windows fractional scale factor while normalizing
    // logical font DPI to 96 so point-sized fonts are never double-scaled.
    qputenv("QT_AUTO_SCREEN_SCALE_FACTOR", "0");
    const double scale = qBound(1.0, queryWindowsDisplayScale(), 3.0);
    if (qAbs(scale - 1.0) >= 0.01) {
        qputenv("QT_SCALE_FACTOR", QByteArray::number(scale, 'f', 4));
    }
    if (qEnvironmentVariableIsEmpty("QT_FONT_DPI")) {
        qputenv("QT_FONT_DPI", "96");
    }
}
} // namespace
#endif

#ifdef FOSD_CLASSIC_RUNTIME_DLL
extern "C" __declspec(dllexport) int FosdRunApplication(int argc, char *argv[]) {
#else
int main(int argc, char *argv[]) {
#endif
#ifdef Q_OS_WIN
    configureHighDpiEnvironment();
#elif QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QCoreApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
#endif
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QCoreApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
    QSurfaceFormat::setDefaultFormat(QVTKOpenGLNativeWidget::defaultFormat());
    QApplication app(argc, argv);
    app.setStyle(QStyleFactory::create(QStringLiteral("Fusion")));
    app.setOrganizationName(QStringLiteral("FOSD"));
    app.setApplicationName(QStringLiteral("FOSD-Classic-QWidgets"));
    app.setApplicationVersion(QStringLiteral(FOSD_CLASSIC_VERSION));

    fosd::logging::LoggingParameters parameters;
    fosd::config::ParameterStore parameterStore;
    QString parameterError;
    parameterStore.initialize(&parameters, &parameterError);

    fosd::logging::LoggingSettings loggingSettings;
    loggingSettings.enabled = parameters.enabled;
    loggingSettings.minLevel = static_cast<fosd::logging::LogLevel>(
        qBound(0, parameters.minLevel, static_cast<int>(fosd::logging::LogLevel::Fatal)));
    loggingSettings.maxFileSizeMb = parameters.maxFileSizeMb;
    loggingSettings.maxFiles = parameters.maxFiles;
    loggingSettings.retentionDays = parameters.retentionDays;
    loggingSettings.enableCrashDump = parameters.enableCrashDump;
    loggingSettings.maxCrashDumps = parameters.maxCrashDumps;
    loggingSettings.categoryRules = parameters.categoryRules;
    fosd::logging::SessionGuard loggingGuard(loggingSettings, app.applicationVersion(),
                                             app.applicationDirPath());
    qCInfo(fosdApp) << "Application startup";
    initializeFosdUiResources();
    app.setWindowIcon(QIcon(QStringLiteral(":/fosd-ui/icons/xidian.ico")));

    const auto preferences = fosd::ui::classic::loadUpdatePreferences();
    if (preferences.checkOnStartup) {
        fosd::ui::classic::UpdateCheckDialog updateDialog(
            preferences, app.applicationVersion(), true);
        if (updateDialog.exec() == QDialog::Accepted && updateDialog.updateStarted())
            return 0;
    }
    ClassicWorkbench view;
    view.show();
    QTimer::singleShot(0, &view, [&view]() {
        auto &logging = fosd::logging::LoggingControl::instance();
        if (!logging.hasPendingCrashMarker()) return;
        const auto summary = logging.readPendingCrashSummary();
        if (QMessageBox::question(&view, QObject::tr("Crash detected"),
                                  QObject::tr("The previous run ended unexpectedly. Export diagnostics now?\n%1").arg(summary)) == QMessageBox::Yes) {
            const auto path = QFileDialog::getSaveFileName(&view, QObject::tr("Export diagnostics"),
                QDir::home().filePath(QStringLiteral("FOSD-Diagnostics-%1.zip").arg(FOSD_CLASSIC_VERSION)),
                QObject::tr("ZIP archives (*.zip)"));
            if (!path.isEmpty()) { fosd::logging::DiagnosticExportOptions options; options.outputPath = path; logging.exportDiagnostics(options); }
        }
        logging.clearPendingCrashMarker();
    });
    return app.exec();
}

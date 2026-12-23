#include "FOSD-Classic-QWidgets/common/PanelPresenter.h"
#include "FOSD-Classic-QWidgets/common/CoordinateText.h"
#include <algorithm>
#include <cmath>
using namespace fosd;
using namespace fosd::visualization;
#include "FOSD-Classic-QWidgets/features/visualization/presenters/VisualizationPresenter.h"
#include "FOSD-Classic-QWidgets/application/IWorkbenchView.h"
#include <QColorDialog>
#include <QFileInfo>
#include <QMap>
#include "ui_sceneColorDialog.h"
namespace fosd {
namespace ui {
namespace classic {
namespace {
using Calculation::ReconstructionMethod;
constexpr std::array<ReconstructionMethod, 6> ReconstructionMethods{{
    ReconstructionMethod::ModelPreview,
    ReconstructionMethod::HyyIfe, ReconstructionMethod::Wing3FbgIfe, ReconstructionMethod::YzxFiveIfe,
    ReconstructionMethod::ImuBSpline, ReconstructionMethod::ImuBSplineSurface}};
constexpr const char *MarkerAxisControls[] = {
    "ckbox_MarkerAxisX", "ckbox_MarkerAxisY", "ckbox_MarkerAxisZ"};
constexpr const char *MarkerAngleControls[] = {
    "spin_MarkerRoll", "spin_MarkerPitch", "spin_MarkerYaw"};
} // namespace

VisualizationPresenter::VisualizationPresenter(PanelId panel, IView *view, IWorkbenchView *host,
                                               QObject *parent)
    : PanelPresenter(panel, view, host, parent) {
}

bool VisualizationPresenter::localAction(const QString &action, const QVariantMap &fields) {
    const QMap<QString, PanelId> targets{{"actionModelDock", PanelId::ModelPanel},
                                         {"actionViewDock", PanelId::ScenePanel},
                                         {"actionInforDock", PanelId::InfoPanel},
                                         {"actionReplayDock", PanelId::ReplayPanel},
                                         {"actionBackData", PanelId::HardwareData}};
    if (targets.contains(action))
        return showPanel(targets[action]);
    return PanelPresenter::localAction(action, fields);
}

bool VisualizationPresenter::prepareAction(const QString &action, QVariantMap &fields) {
    if (m_panel == PanelId::ScenePanel &&
        (action == "pbtn_ModelColor" || action == "pbtn_BackgroundBottomColor" ||
         action == "pbtn_BackgroundTopColor")) {
        QColorDialog dialog(dynamic_cast<QWidget *>(m_view));
        Ui::SceneColorDialog form;
        form.setupUi(&dialog);
        dialog.setCurrentColor(QColor(fields.value(action).toString()));
        if (dialog.exec() != QDialog::Accepted)
            return false;
        fields["color"] = dialog.selectedColor().name();
    }
    return true;
}
bool VisualizationPresenter::handleAction(const QString &action, const QVariantMap &fields,
                                          QString &message, QVariantMap &updates) {
    bool success = true;
    const auto &a = action;
    const auto &f = fields;
    auto &view = *m_model;
    if (m_panel == PanelId::ReplayPanel)
        return a == "pbtn_YzxReplay" && view.toggleYzxReplay(&message);
    if (m_panel == PanelId::Visualization) {
        if (a == "cbox_ReconstructionMethod") {
            const int selected = index(f, a);
            if (selected >= 0 && selected < int(ReconstructionMethods.size())) {
                success = view.setReconstructionMethod(ReconstructionMethods[selected], &message);
                if (success) {
                    const QString loaded = view.loadedModelPath();
                    message = loaded.isEmpty()
                                  ? tr("已选择 %1").arg(text(f, a))
                                  : tr("已选择 %1（模型：%2）")
                                        .arg(text(f, a), QFileInfo(loaded).fileName());
                }
            } else {
                success = false;
                message = tr("请选择有效的解算方法");
            }
            refresh();
            return success;
        }
        if (a == "pbtn_CaptureImuReference")
            return view.captureImuReference(&message);
        if (a != "actionStart" && a != "actionPause" && a != "actionStop" && a != "actionReset")
            return false;
        if (a == "actionReset") {
            view.resetDeformation();
            message = tr("已恢复原始模型");
            return true;
        }
        const auto state = a == "actionStart" ? application::DisplayState::Running
                           : a == "actionPause" ? application::DisplayState::Paused
                                                : application::DisplayState::Stopped;
        success = view.setDisplayState(state, &message);
        if (success) {
            if (view.state().yzxReplaying) {
                message = a == "actionStart" ? tr("已继续五梁回放") : tr("已暂停五梁回放");
                return true;
            }
            message = a == "actionStart" ? tr("已开始实时重构显示")
                      : a == "actionPause" ? tr("已暂停显示，通信、解算和存储继续运行")
                                          : tr("已停止显示更新");
        }
        return success;
    }
    if (m_panel != PanelId::ScenePanel)
        return false;
    if (a == "cbox_KeyPointShape") {
        const int shape = index(f, a);
        return (shape == 0 || shape == 1) &&
               view.setKeyPointShape(shape == 0 ? KeyPointShape::Sphere : KeyPointShape::Cube);
    } else if (a.startsWith("ckbox_MarkerAxis") || a.startsWith("spin_Marker")) {
        return updateMarkerAxes(a, f);
    } else if (a == "hsd_KeyPointRadius" || a == "hsd_SelectionRadius") {
        bool ok = false;
        const int value = f.value(a).toInt(&ok);
        success = ok && value >= 0 && value <= 400;
        if (success) {
            const bool selected = a == "hsd_SelectionRadius";
            auto style = selected ? view.selectionStyle() : view.displayedPointStyle();
            style.radiusMm = std::pow(10.0, value / 100.0 - 2.0);
            success = selected ? view.setSelectionStyle(style) : view.setDisplayedPointStyle(style);
        }
        message = success ? tr("点标记大小已保存") : tr("点标记大小未能保存");
        publishMarkerSizes(); // Also restore the actual value after a failed save.
    } else if (a == "cbox_BackgroundMode" || a == "pbtn_BackgroundBottomColor" ||
        a == "pbtn_BackgroundTopColor" || a == "pbtn_ModelColor") {
        auto background = view.backgroundSettings();
        if (a == "cbox_BackgroundMode") {
            const int mode = index(f, a);
            success = mode == 0 || mode == 1;
            background.gradient = mode == 1;
        } else {
            const QColor color(text(f, "color"));
            success = color.isValid();
            if (success) {
                const std::array<double, 3> rgb{{color.redF(), color.greenF(), color.blueF()}};
                if (a == "pbtn_ModelColor")
                    success = view.setModelColor(rgb);
                else if (a == "pbtn_BackgroundTopColor")
                    background.topColor = rgb;
                else
                    background.bottomColor = rgb;
            }
        }
        if (success && a != "pbtn_ModelColor")
            success = view.setBackgroundSettings(background);
        if (!success)
            message = tr("颜色或背景设置未能保存");
        publishAppearance();
    } else if (a == "cbox_AxisAble")
        view.showAxes(f.value(a).toBool());
    else if (a == "hsd_AxisSize") {
        auto settings = view.axesSettings();
        const double scale = f.value(a).toDouble() / 100.0;
        settings.lengthMm = qMax(0.001, 50000.0 * scale * scale);
        success = view.setAxesSettings(settings);
    } else if (a == "cbox_GridAble") {
        const bool visible = f.value(a).toBool();
        view.showGrid(visible);
        updates = {{"cbox_XOZGrid", visible}, {"cbox_XOYGrid", visible}, {"cbox_ZOYGrid", visible}};
    } else if (a == "cbox_XOZGrid" || a == "cbox_XOYGrid" || a == "cbox_ZOYGrid") {
        const auto plane = a == "cbox_XOZGrid"
                               ? GridPlane::XZ
                               : a == "cbox_XOYGrid" ? GridPlane::XY : GridPlane::YZ;
        success = view.showGrid(plane, f.value(a).toBool());
        const auto settings = view.gridSettings();
        updates["cbox_GridAble"] =
            settings.visible[0] || settings.visible[1] || settings.visible[2];
    } else if (a == "hsd_GridSize") {
        auto settings = view.gridSettings();
        const double scale = f.value(a).toDouble() / 20.0;
        settings.halfExtentMm = qMax(1.0, 3000.0 * scale);
        settings.divisions = qBound(1, qRound(100.0 * scale), 500);
        success = view.setGridSettings(settings);
    } else if (a == "cbox_CareamLockAble")
        view.setCameraLocked(f.value(a).toBool());
    else if (a == "pbtn_SwitchView" || a == "cbox_SelectView") {
        const CameraPreset presets[] = {CameraPreset::Front,  CameraPreset::Right,
                                        CameraPreset::Left,   CameraPreset::Top,
                                        CameraPreset::Bottom, CameraPreset::Back};
        const int selected = index(f, "cbox_SelectView");
        if (selected < 0 || selected >= 6) {
            success = false;
            message = tr("请选择有效视角");
        } else
            view.setCameraPreset(presets[selected]);
    } else
        return false;

    return success;
}
void VisualizationPresenter::bindModel() {
    if (m_panel == PanelId::ReplayPanel)
        return; // State changes drive controls. The shared poll timer updates frame numbers.
    connect(m_model, &application::WorkbenchModel::dataChanged, this,
            &VisualizationPresenter::refresh);
    if (m_panel == PanelId::ScenePanel) {
        connect(m_model, &application::WorkbenchModel::keyPointShapeChanged, this,
                &VisualizationPresenter::publishMarkerControls);
        connect(m_model, &application::WorkbenchModel::keyPointAxesSettingsChanged, this,
                &VisualizationPresenter::publishMarkerControls);
    }
}
void VisualizationPresenter::initialize() {
    if (!m_model)
        return;
    if (m_panel == PanelId::ScenePanel) {
        const auto axes = m_model->axesSettings();
        const auto grid = m_model->gridSettings();
        present(PanelId::ScenePanel,
                {{"cbox_AxisAble", axes.visible},
                 {"hsd_AxisSize", qRound(100 * std::sqrt(axes.lengthMm / 50000.0))},
                 {"cbox_GridAble", grid.visible[0] || grid.visible[1] || grid.visible[2]},
                 {"cbox_XOZGrid", grid.visible[0]},
                 {"cbox_XOYGrid", grid.visible[1]},
                 {"cbox_ZOYGrid", grid.visible[2]},
                 {"hsd_GridSize", qRound(grid.halfExtentMm / 150.0)},
                 {"cbox_CareamLockAble", m_model->cameraSettings().locked}});
        publishAppearance();
        publishMarkerControls();
    }
    refresh();
}
void VisualizationPresenter::refresh() {
    if (!m_model)
        return;
    auto s = m_model->state();
    if (m_panel == PanelId::Visualization) {
        const bool running = s.display == application::DisplayState::Running;
        const bool preview = s.reconstructionMethod == ReconstructionMethod::ModelPreview;
        const bool imu = Calculation::isImuMethod(s.reconstructionMethod);
        const bool direct = s.reconstructionMethod == ReconstructionMethod::ImuBSplineSurface;
        const auto method = std::find(ReconstructionMethods.begin(), ReconstructionMethods.end(),
                                      s.reconstructionMethod);
        const bool imuReady = s.imuConnected && s.imuFrameAvailable && s.imuModelSupported &&
                              (direct || s.imuReferenceReady);
        const bool yzx = s.reconstructionMethod == ReconstructionMethod::YzxFiveIfe;
        QString status;
        if (yzx)
            status = !s.yzxProfileLoaded ? tr("请载入 YZX5.stl 和同名 JSON")
                     : !s.fbgConfigured ? tr("请在无载状态下采集波长并置零")
                     : s.yzxReplaying && !running ? tr("实测回放已暂停")
                     : s.yzxReplaying ? tr("实测回放中 · 覆膜插值")
                     : tr("CH0/2/4/6/8 各 6 点 · 覆膜插值");
        else if (preview)
            status = s.hasModel ? tr("正在预览原始模型") : tr("请手动导入 STL 模型");
        else if (s.configurationPending)
            status = tr("正在应用解算配置…");
        else if (imu && !s.imuConnected)
            status = tr("请在 IMU 采集页启动采集");
        else if (imu && !s.imuFrameAvailable)
            status = tr("等待完整的 8 路 IMU 帧");
        else if (imu && !s.hasModel)
            status = tr("请导入 STL 模型");
        else if (imu && s.modelPending)
            status = tr("正在载入模型…");
        else if (imu && !s.imuModelSupported)
            status = tr("模型超出 IMU 重构域（X 50–850，Y 110–510 mm）");
        else if (direct)
            status = tr("直接曲面已就绪，重构域左下角为零高");
        else if (imu)
            status = s.imuReferenceReady ? tr("IMU 参考帧已设置") : tr("请采集 IMU 参考帧");
        else
            status = s.fbgConfigured ? tr("FBG 标定已设置") : tr("等待 FBG 标定");
        present(
            PanelId::Visualization,
            {{"cbox_ReconstructionMethod",
              QVariantMap{{"index", int(method - ReconstructionMethods.begin())}}},
             {"cbox_ReconstructionMethod.enabled", !s.configurationPending},
             {"pbtn_CaptureImuReference.visible", imu && !direct},
             {"pbtn_CaptureImuReference.enabled",
              imu && !direct && s.imuConnected && s.imuFrameAvailable && !s.configurationPending},
             {"label_ReconstructionStatus", status},
             {"actionStart.enabled", !preview && s.hasModel && !running &&
                                         (!imu || (imuReady && !s.modelPending && !s.configurationPending))},
             {"actionPause.enabled", s.hasModel && running},
             {"actionStop.enabled", s.hasModel && s.display != application::DisplayState::Stopped},
             {"actionReset.enabled", !preview && s.hasModel}});
        selectionChanged(m_model->selectedPoint());
    } else if (m_panel == PanelId::ReplayPanel) {
        const bool yzx = s.reconstructionMethod == ReconstructionMethod::YzxFiveIfe;
        const bool ready = yzx && s.yzxProfileLoaded && s.hasModel && !s.modelPending;
        const bool recording = s.recording != application::RecordingState::Stopped;
        const QString source = ready ? QFileInfo(m_model->loadedModelPath()).completeBaseName() +
                                           QStringLiteral(".replay.json")
                                     : tr("请载入五梁 STL 和同名 JSON");
        const QString status = s.yzxReplaying
            ? (s.display == application::DisplayState::Paused ? tr("已暂停") : tr("回放中"))
            : s.modelPending ? tr("载入中") : !ready ? tr("等待模型")
            : !s.yzxHasFileReference ? tr("回放需要含参考波长的 JSON")
            : recording ? tr("请先停止录制") : tr("待回放");
        present(m_panel, {{"label_ReplayHint.visible", !yzx},
                          {"group_YzxReplay.visible", yzx},
                          {"label_ReplaySource", source},
                          {"label_ReplayStatus", status},
                          {"pbtn_YzxReplay.enabled", s.yzxReplaying || (ready && s.yzxHasFileReference && !recording)},
                          {"pbtn_YzxReplay", s.yzxReplaying ? tr("停止回放") : tr("实测回放")}});
        poll();
    } else if (m_panel == PanelId::InfoPanel) {
        const bool direct = s.reconstructionMethod == ReconstructionMethod::ImuBSplineSurface;
        present(PanelId::InfoPanel,
                {{"lab_NumPoints",
                  QString::number(m_model->originalModel() ? m_model->originalModel()->size() : 0)},
                 {"lab_NumPolys", QString::number(m_model->modelPolygonCount())},
                 {"lab_NumKeyPoints", QString::number(m_model->keyPoints().size())},
                 {"lab_ResultMetric", direct ? tr("曲面高度范围：") : tr("最大位移模：")}});
        poll();
    }
}
void VisualizationPresenter::poll() {
    if (!m_model)
        return;
    if (m_panel == PanelId::ReplayPanel) {
        const int total = m_model->yzxReplayFrameCount();
        const auto result = m_model->displayedResult();
        const auto frame = result ? result->sourceFrame : nullptr;
        const quint64 revision = total && frame && frame->protocolId == QStringLiteral("YZX.Replay")
                                     ? frame->revision : 0;
        if (revision != m_presentedResult) {
            m_presentedResult = revision;
            const QString progress = revision ? tr("%1 / %2 帧").arg((revision - 1) % total + 1).arg(total)
                                              : QString();
            present(m_panel, {{"label_ReplayFrame", progress}});
        }
        return;
    }
    if (m_panel != PanelId::InfoPanel)
        return;
    const auto result = m_model->displayedResult();
    if (!result) {
        m_presentedResult = 0;
        present(PanelId::InfoPanel, {{"lab_MaxDeformation", QStringLiteral("--")}});
        return;
    }
    if (result->revision == m_presentedResult)
        return;
    QString metric = QStringLiteral("--");
    if (result->geometrySource == core::GeometrySource::SurfacePositions) {
        if (!result->deformedModel.isEmpty()) {
            const auto heights = std::minmax_element(
                result->deformedModel.cbegin(), result->deformedModel.cend(),
                [](const QVector<double> &a, const QVector<double> &b) { return a[2] < b[2]; });
            metric = tr("%1 至 %2 mm").arg(QString::number((*heights.first)[2], 'g', 8),
                                          QString::number((*heights.second)[2], 'g', 8));
        }
    } else {
        double maximum = 0.0;
        for (const auto &d : result->displacementMap)
            if (d.size() == 3)
                maximum = qMax(maximum, std::sqrt(d[0] * d[0] + d[1] * d[1] + d[2] * d[2]));
        metric = QString::number(maximum, 'g', 8) + " mm";
    }
    present(PanelId::InfoPanel, {{"lab_MaxDeformation", metric}});
    m_presentedResult = result->revision;
}
void VisualizationPresenter::selectionChanged(const visualization::PickedPointInfo &info) {
    const auto method = m_model->state().reconstructionMethod;
    const bool direct = method == ReconstructionMethod::ImuBSplineSurface;
    present(PanelId::Visualization,
            {{"statusBar_SelectedPoint",
              selectedPointStatus(info.valid ? QString::number(qlonglong(info.pointId)) : QString(),
                                  info.originalPositionMm, info.displayPositionMm, direct,
                                  method != ReconstructionMethod::ModelPreview &&
                                      (!direct || bool(m_model->displayedResult())))}});
    if (info.valid) {
        present(PanelId::KeyPointEdit,
                {{"edit_IDKeyPoint", QString::number(qlonglong(info.pointId))},
                 {"lab_XPosition", QString::number(info.originalPositionMm[0], 'f', 2)},
                 {"lab_YPosition", QString::number(info.originalPositionMm[1], 'f', 2)},
                 {"lab_ZPosition", QString::number(info.originalPositionMm[2], 'f', 2)}});
    } else {
        present(PanelId::KeyPointEdit, {{"lab_XPosition", QString()},
                                        {"lab_YPosition", QString()},
                                        {"lab_ZPosition", QString()}});
    }
}
void VisualizationPresenter::publishMarkerSizes() {
    const auto displayed = m_model->displayedPointStyle();
    const auto selected = m_model->selectionStyle();
    const bool cube = m_model->keyPointShape() == KeyPointShape::Cube;
    const double sizeMultiplier = cube ? 2.0 : 1.0;
    auto position = [](double radius) {
        return qBound(0, qRound((std::log10(radius) + 2.0) * 100.0), 400);
    };
    present(PanelId::ScenePanel,
            {{"hsd_KeyPointRadius", position(displayed.radiusMm)},
             {"label_KeyPointRadius", cube ? tr("默认方块边长") : tr("关键点半径")},
             {"lab_KeyPointRadiusValue", QString::number(sizeMultiplier * displayed.radiusMm, 'g', 3) + " mm"},
             {"hsd_SelectionRadius", position(selected.radiusMm)},
             {"lab_SelectionRadiusValue", QString::number(selected.radiusMm, 'g', 3) + " mm"}});
}

void VisualizationPresenter::publishMarkerControls() {
    const bool cube = m_model->keyPointShape() == KeyPointShape::Cube;
    const auto settings = m_model->keyPointAxesSettings();
    QVariantMap fields{{"cbox_KeyPointShape", QVariantMap{{"index", cube ? 1 : 0}}},
                       {"groupBox_CubeAxes.enabled", cube},
                       {"groupBox_CubeAxes.visible", cube}};
    for (int axis = 0; axis < 3; ++axis) {
        fields[MarkerAxisControls[axis]] = settings.visible[axis];
        fields[MarkerAngleControls[axis]] = std::remainder(settings.initialEulerDegrees[axis], 360.0);
    }
    presentOwn(PanelId::ScenePanel, fields);
    publishMarkerSizes();
}

bool VisualizationPresenter::updateMarkerAxes(const QString &action, const QVariantMap &fields) {
    if (m_model->keyPointShape() != KeyPointShape::Cube)
        return false;
    auto settings = m_model->keyPointAxesSettings();
    for (int axis = 0; axis < 3; ++axis) {
        if (action == MarkerAxisControls[axis]) {
            settings.visible[axis] = fields.value(action).toBool();
            return m_model->setKeyPointAxesSettings(settings);
        }
        if (action == MarkerAngleControls[axis]) {
            settings.initialEulerDegrees[axis] = fields.value(action).toDouble();
            return m_model->setKeyPointAxesSettings(settings);
        }
    }
    return false;
}

void VisualizationPresenter::publishAppearance() {
    const auto background = m_model->backgroundSettings();
    auto colorName = [](const std::array<double, 3> &rgb) {
        return QColor::fromRgbF(rgb[0], rgb[1], rgb[2]).name();
    };
    present(PanelId::ScenePanel,
            {{"pbtn_ModelColor", colorName(m_model->modelColor())},
             {"pbtn_BackgroundBottomColor", colorName(background.bottomColor)},
             {"pbtn_BackgroundTopColor", colorName(background.topColor)},
             {"cbox_BackgroundMode", QVariantMap{{"index", background.gradient ? 1 : 0}}},
             {"pbtn_BackgroundTopColor.enabled", background.gradient},
             {"label_BackgroundTop.enabled", background.gradient}});
}
} // namespace classic
} // namespace ui
} // namespace fosd

#include "WorkbenchModel.h"
#include "protocol/parsers/SerialWavelengthParser.h"
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <cmath>

namespace fosd {
namespace application {
namespace {
QString sidecar(const QString &path, const QString &suffix) {
    const QFileInfo file(path);
    return file.absolutePath() + "/" + file.completeBaseName() + suffix;
}

QJsonDocument readDocument(const QString &path) {
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return QJsonDocument::fromJson(file.readAll());
}

Calculation::Strain parseScan(const QJsonArray &array) {
    Calculation::Strain scan;
    if (array.size() != Calculation::YzxFiveIFE::SensorCount)
        return {};
    for (auto entry : array) {
        const double v = entry.toDouble();
        if (!(v > 0 && v < 1e6))
            return {};
        scan.push_back(v);
    }
    return scan;
}
} // namespace

void WorkbenchModel::loadYzxProfile() {
    using Calculation::YzxFiveIFE;
    const auto profile = readDocument(sidecar(m_loadedModelPath, ".json")).object();
    const auto solver = std::make_shared<YzxFiveIFE>(profile);
    m_yzxFileZero = parseScan(profile["referenceNm"].toArray());
    if (profile["version"].toInt() != 1 || !solver->isValid() ||
        (profile.contains("referenceNm") && m_yzxFileZero.empty()) ||
        !originalModel() || !YzxFiveIFE::matchesMesh(*originalModel(), profile)) {
        notice(tr("五梁模型与同名 JSON 不匹配，请用 prepare.py 生成毫米制覆膜模型"));
        return;
    }
    m_yzx = solver;
    m_yzxZero = m_yzxFileZero;
    if (m_configuration.strainCalibration.originalWavelength.size() != YzxFiveIFE::SensorCount) {
        m_configuration.strainCalibration.originalWavelength = m_yzxFileZero;
        m_configuration.strainCalibration.calibrationFactor = 1.0;
        m_configuration.strainCalibration.A = 1.0;
        m_configuration.strainCalibration.B = 0.0;
        m_configuration.channelCalibration.channelIndices.clear();
        m_configuration.channelCalibration.calibrationFactors.clear();
        m_configuration.channelCalibration.calibrationOffsets.clear();
        for (int i = 0; i < YzxFiveIFE::SensorCount; ++i) {
            m_configuration.channelCalibration.channelIndices.push_back(i);
            m_configuration.channelCalibration.calibrationFactors.push_back(1.0);
            m_configuration.channelCalibration.calibrationOffsets.push_back(0.0);
        }
    }
    m_configurationRevision = m_calculation->setYzxProfile(m_yzx, m_yzxZero);
    visualization::CameraPose pose;
    pose.focalPointMm = {{0., -377., 0.}};
    pose.positionMm = {{-2100., 4623., -4400.}};
    pose.viewUp = {{0., 1., 0.}};
    m_visualization->setCameraPose(pose);
    m_visualization->resetCamera();
    emit stateChanged();
}

bool WorkbenchModel::toggleYzxReplay(QString *message) {
    if (m_yzxTimer.isActive()) {
        stopYzxReplay();
        emit stateChanged();
        *message = tr("五梁回放已停止");
        return true;
    }
    if (m_method != Calculation::ReconstructionMethod::YzxFiveIfe || !m_yzx || m_yzxFileZero.empty() ||
        m_modelPending ||
        m_recording || m_storagePending || m_baselineClock.isValid()) {
        *message = tr("请先载入含参考波长的五梁配置并停止录制或置零");
        return false;
    }
    const auto frames = readDocument(sidecar(m_loadedModelPath, ".replay.json")).array();
    m_yzxFrames.clear();
    for (auto frame : frames) {
        const auto scan = parseScan(frame.toArray());
        if (scan.empty()) {
            *message = tr("回放文件包含无效波长或不完整扫描");
            return false;
        }
        m_yzxFrames.append(scan);
    }
    if (m_yzxFrames.isEmpty()) {
        *message = tr("未找到同名 .replay.json 实测回放数据");
        return false;
    }

    // Disable repository polling before submitting replay snapshots. Limit the
    // queue to one frame even if solving or rendering takes longer than 100 ms.
    m_calculation->setRunning(false);
    m_configurationRevision = m_calculation->setYzxProfile(m_yzx, m_yzxFileZero);
    clearReconstructionResult();
    m_yzxIndex = 0;
    m_yzxBusy = false;
    m_solving = true;
    m_runStartFrameRevision = 0;
    m_yzxTimer.start(100);
    setDisplayState(DisplayState::Running);
    nextYzxFrame();
    *message = tr("五梁实测回放，%1 帧循环，最高 10 帧/秒").arg(m_yzxFrames.size());
    return true;
}

void WorkbenchModel::nextYzxFrame() {
    if (!m_running || m_yzxBusy || !m_yzxTimer.isActive())
        return;
    QByteArray packet;
    const auto &values = m_yzxFrames.at(m_yzxIndex % m_yzxFrames.size());
    for (int i = 0; i < int(values.size()); ++i) {
        packet += "CH" + QByteArray::number(2 * (i / 6)) + "_S" + QByteArray::number(i % 6) + "=" +
                  QByteArray::number(values[i], 'g', 15) + "\n";
    }
    QString error;
    const auto data = protocol::SerialWavelengthParser().parse(packet, &error);
    if (!data) {
        setDisplayState(DisplayState::Stopped);
        notice(error);
        return;
    }
    auto frame = std::make_shared<core::FrameSnapshot>();
    frame->revision = ++m_yzxIndex;
    frame->protocolId = QStringLiteral("YZX.Replay");
    frame->source.address = QStringLiteral("YZX.Replay");
    frame->receivedAtUtc = QDateTime::currentDateTimeUtc();
    frame->data = data;
    m_yzxBusy = true;
    m_calculation->submitFrame(frame);
}

void WorkbenchModel::stopYzxReplay() {
    if (!m_yzxTimer.isActive())
        return;
    m_yzxTimer.stop();
    m_yzxFrames.clear();
    m_solving = false;
    stopDisplayUpdates();
    m_configurationRevision = m_calculation->setYzxProfile(m_yzx, m_yzxZero);
    clearReconstructionResult();
}
} // namespace application
} // namespace fosd

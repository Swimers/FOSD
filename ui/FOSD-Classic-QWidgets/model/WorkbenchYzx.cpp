#include "WorkbenchModel.h"
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>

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
    const auto geometry = originalGeometry();
    const auto profile = readDocument(sidecar(m_loadedModelPath, ".json")).object();
    const auto solver = std::make_shared<YzxFiveIFE>(profile);
    m_yzxFileZero = parseScan(profile["referenceNm"].toArray());
    if (profile["version"].toInt() != 1 || !solver->isValid() ||
        (profile.contains("referenceNm") && m_yzxFileZero.empty()) ||
        !geometry || !YzxFiveIFE::matchesMesh(*geometry, profile)) {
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
} // namespace application
} // namespace fosd

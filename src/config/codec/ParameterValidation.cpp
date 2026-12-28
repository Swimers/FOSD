#include "config/codec/ParameterCodec.h"
#include <QSet>
#include <cmath>

namespace fosd {

bool Calculation::ImuMountingOrder::isSchemeValid(ImuMountingScheme scheme) const {
    const auto &addresses = addressesForScheme(scheme);
    std::array<bool, core::ImuCount> seen{};
    for (const int address : addresses) {
        if (address < core::ImuFirstAddress || address > core::ImuLastAddress ||
            seen[address - core::ImuFirstAddress])
            return false;
        seen[address - core::ImuFirstAddress] = true;
    }
    return true;
}

bool Calculation::ImuMountingOrder::isValid() const {
    return isSchemeValid(ImuMountingScheme::BSpline800x400) &&
           isSchemeValid(ImuMountingScheme::Membrane1000x1000);
}

namespace config {

bool validateCoreSection(const QString &group, const ConfigSection &values, bool ready,
                         QString *error) {
    if (error)
        error->clear();
    bool ok = true;
    // Values/types/finite numbers and fixed array lengths are checked by codec.
    if (group == "communication.serial") {
        ok = values["baudRate"].toInt() > 0 && values["baudRate"].toInt() <= 4000000 &&
             values["dataBits"].toInt() >= 5 && values["dataBits"].toInt() <= 8 &&
             QSet<int>{0, 2, 3, 4, 5}.contains(values["parity"].toInt()) &&
             QSet<int>{1, 2, 3}.contains(values["stopBits"].toInt()) &&
             QSet<int>{0, 1, 2}.contains(values["flowControl"].toInt()) &&
             (!ready || !values["portName"].toString().trimmed().isEmpty());
    } else if (group == "communication.udp") {
        ok = !values["bindAddress"].toString().isEmpty() &&
             (values["defaultPeer.address"].toString().isEmpty() ==
              (values["defaultPeer.port"].toInt() == 0));
    } else if (group == "communication.tcp") {
        ok = QSet<int>{0, 1}.contains(values["role"].toInt()) &&
             !values["listenAddress"].toString().isEmpty() &&
             (values["role"].toInt() != 0 || !values["host"].toString().trimmed().isEmpty()) &&
             (!ready || values["port"].toInt() > 0);
    } else if (group == "calculation") {
        const auto baseline = values["strainCalibration.originalWavelength"].toStringList();
        const auto indices = values["channelCalibration.channelIndices"].toStringList();
        const auto factors = values["channelCalibration.calibrationFactors"].toStringList();
        const auto offsets = values["channelCalibration.calibrationOffsets"].toStringList();
        ok = (values["algorithm"].toInt() == 0) &&
             values["strainCalibration.calibrationFactor"].toDouble() > 0 &&
             indices.size() == factors.size() &&
             (offsets.isEmpty() || offsets.size() == indices.size());
        for (const auto &s : baseline)
            ok = ok && s.toDouble() > 0;
        QSet<int> usedIndices;
        for (int i = 0; i < indices.size(); ++i) {
            const int source = indices[i].toInt();
            ok = ok && source >= 0 && source < baseline.size() &&
                 factors[i].toDouble() > 0 && !usedIndices.contains(source);
            usedIndices.insert(source);
        }
        for (const auto &offset : offsets)
            ok = ok && std::isfinite(offset.toDouble());
        if (ready)
            ok = ok && !baseline.isEmpty() && !indices.isEmpty() &&
                 values["strainCalibration.A"].toDouble() != 0;
    } else if (group == "calculation.imu") {
        Calculation::ImuMountingOrder order;
        ParameterArchive archive;
        if (archive.convert(values.value("sensorAddresses"), order.sensorAddresses) &&
            (!values.contains("membraneSensorAddresses") ||
             archive.convert(values.value("membraneSensorAddresses"), order.membraneSensorAddresses)))
            return validateParameter(order, ready, error);
        ok = false;
    } else if (group == "calculation.models") {
        ok = values.contains("hyyIfe") && values.contains("wing3FbgIfe") &&
             values.contains("imuBSpline") && values.contains("imuBSplineSurface");
    } else if (group == "protocol.imuFilter") {
        const int window = values["movingAverageWindow"].toInt();
        const double alpha = values["lowPassAlpha"].toDouble();
        ok = window >= 1 && window <= 64 && std::isfinite(alpha) && alpha > 0.0 && alpha <= 1.0;
    } else if (group == "storage.interrogator") {
        const int flags = values["fields"].toInt();
        ok = QSet<int>{0, 1}.contains(values["format"].toInt()) &&
             QSet<int>{0, 1}.contains(values["precision"].toInt()) &&
             !(flags & ~storage::SupportedInterrogatorFieldMask) &&
             (!ready || !values["path"].toString().trimmed().isEmpty());
    } else if (group == "storage.imu") {
        const int flags = values["fields"].toInt();
        ok = QSet<int>{0, 1}.contains(values["format"].toInt()) &&
             QSet<int>{0, 1}.contains(values["precision"].toInt()) &&
             !(flags & ~storage::SupportedImuFieldMask) &&
             (!ready || !values["path"].toString().trimmed().isEmpty());
    } else {
        for (auto it = values.constBegin(); it != values.constEnd(); ++it) {
            if (it.key().contains("Color", Qt::CaseInsensitive) || it.key() == "color")
                for (const auto &x : it.value().toStringList())
                    ok = ok && x.toDouble() >= 0 && x.toDouble() <= 1;
        }
        if (group == "visualization.scalar")
            ok = ok && values["minimum"].toDouble() < values["maximum"].toDouble() &&
                 values["field"].toInt() >= 0 && values["field"].toInt() <= 4 &&
                 QSet<int>{0, 1}.contains(values["mappingMode"].toInt()) &&
                 QSet<int>{0, 1}.contains(values["valueMode"].toInt()) &&
                 QSet<int>{0, 1}.contains(values["rangeMode"].toInt()) &&
                 values["hueStart"].toDouble() >= 0 && values["hueStart"].toDouble() <= 1 &&
                 values["hueEnd"].toDouble() >= 0 && values["hueEnd"].toDouble() <= 1;
        if (values.contains("fontSize"))
            ok = ok && values["fontSize"].toInt() >= 1 && values["fontSize"].toInt() <= 256;
        if (values.contains("lengthMm"))
            ok = ok && values["lengthMm"].toDouble() > 0;
        if (group == "visualization.grid")
            ok = ok && values["halfExtentMm"].toDouble() > 0 && values["divisions"].toInt() >= 1 &&
                 values["divisions"].toInt() <= 500 && values["opacity"].toDouble() >= 0 &&
                 values["opacity"].toDouble() <= 1 && values["lineWidth"].toDouble() > 0 &&
                 values["lineWidth"].toDouble() <= 20;
        if (group == "visualization.camera")
            ok = ok && QSet<int>{0, 1}.contains(values["projection"].toInt()) &&
                 values["viewAngleDegrees"].toDouble() >= 1 &&
                 values["viewAngleDegrees"].toDouble() <= 170 &&
                 values["parallelScaleMm"].toDouble() > 0;
        if (group == "visualization.world")
            ok = ok && values["groundHalfExtentMm"].toDouble() > 0 &&
                 values["skyRadiusMm"].toDouble() > 0;
        if (group == "visualization.keyPoint")
            ok = ok && values["radiusMm"].toDouble() > 0 &&
                 values["sphereResolution"].toInt() >= 4 &&
                 values["sphereResolution"].toInt() <= 128;
        if (group == "visualization.picking")
            ok = ok && values["tolerance"].toDouble() > 0 && values["tolerance"].toDouble() <= 1 &&
                 values["clickTolerancePixels"].toInt() >= 0 &&
                 values["clickTolerancePixels"].toInt() <= 100;
    }
    if (!ok && error)
        *error = QStringLiteral("Invalid core parameters in [%1]%2")
                     .arg(group, ready ? " for operation" : "");
    return ok;
}

// Typed entry points share the section rules above.
template <>
bool validateParameter(const communication::SerialConfig &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<communication::SerialConfig>::section(),
                               parameterSection(v), ready, error);
}

template <> bool validateParameter(const communication::UdpConfig &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<communication::UdpConfig>::section(),
                               parameterSection(v), ready, error);
}

template <> bool validateParameter(const communication::TcpConfig &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<communication::TcpConfig>::section(),
                               parameterSection(v), ready, error);
}

template <>
bool validateParameter(const Calculation::CalculationConfiguration &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<Calculation::CalculationConfiguration>::section(),
                               parameterSection(v), ready, error);
}

template <>
bool validateParameter(const Calculation::ImuMountingOrder &v, bool, QString *error) {
    const bool ok = v.isValid();
    if (error)
        *error = ok ? QString() : QStringLiteral("IMU mounting order must contain each address from 80 to 87 exactly once");
    return ok;
}

template <>
bool validateParameter(const Calculation::ReconstructionModelSettings &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<Calculation::ReconstructionModelSettings>::section(),
                               parameterSection(v), ready, error);
}

template <>
bool validateParameter(const protocol::ImuFilterSettings &v, bool, QString *error) {
    const bool ok = v.movingAverageWindow >= 1 && v.movingAverageWindow <= 64 &&
                    std::isfinite(v.lowPassAlpha) && v.lowPassAlpha > 0.0 &&
                    v.lowPassAlpha <= 1.0;
    if (error)
        *error = ok ? QString()
                    : QStringLiteral(
                          "IMU filter requires movingAverageWindow in [1, 64] and lowPassAlpha in (0, 1]");
    return ok;
}

template <>
bool validateParameter(const storage::InterrogatorStorageConfig &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<storage::InterrogatorStorageConfig>::section(),
                               parameterSection(v), ready, error);
}

template <>
bool validateParameter(const storage::ImuStorageConfig &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<storage::ImuStorageConfig>::section(),
                               parameterSection(v), ready, error);
}

template <>
bool validateParameter(const visualization::ScalarColorSettings &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<visualization::ScalarColorSettings>::section(),
                               parameterSection(v), ready, error);
}

template <>
bool validateParameter(const visualization::AxesSettings &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<visualization::AxesSettings>::section(),
                               parameterSection(v), ready, error);
}

template <>
bool validateParameter(const visualization::GridSettings &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<visualization::GridSettings>::section(),
                               parameterSection(v), ready, error);
}

template <>
bool validateParameter(const visualization::BackgroundSettings &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<visualization::BackgroundSettings>::section(),
                               parameterSection(v), ready, error);
}

template <>
bool validateParameter(const visualization::CameraSettings &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<visualization::CameraSettings>::section(),
                               parameterSection(v), ready, error);
}

template <>
bool validateParameter(const visualization::WorldSettings &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<visualization::WorldSettings>::section(),
                               parameterSection(v), ready, error);
}

template <>
bool validateParameter(const visualization::KeyPointStyle &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<visualization::KeyPointStyle>::section(),
                               parameterSection(v), ready, error);
}

template <>
bool validateParameter(const visualization::PickingSettings &v, bool ready, QString *error) {
    return validateCoreSection(ParameterCodec<visualization::PickingSettings>::section(),
                               parameterSection(v), ready, error);
}

template <>
bool validateParameter(const visualization::VisualizationRuntimeSettings &v, bool, QString *error) {
    if (std::isfinite(v.deformationScale) && v.refreshIntervalMs > 0 &&
        v.refreshIntervalMs <= 10000 && v.gpuMinVertexThreshold >= 0 &&
        (v.accelerationMode == QStringLiteral("auto") || v.accelerationMode == QStringLiteral("gpu") ||
         v.accelerationMode == QStringLiteral("cpu")))
        return true;
    if (error)
        *error = "Invalid visualization scale or refresh interval";
    return false;
}

template <>
bool validateParameter(const visualization::SelectionStyleSettings &v, bool ready, QString *error) {
    return validateParameter(static_cast<const visualization::KeyPointStyle &>(v), ready, error);
}

template <> bool validateParameter(const logging::LoggingParameters &v, bool, QString *error) { if(v.minLevel<0||v.minLevel>4||v.maxFileSizeMb<=0||v.maxFiles<=0||v.retentionDays<0||v.maxCrashDumps<0){if(error)*error="Invalid logging settings";return false;} return true; }

} // namespace config
} // namespace fosd

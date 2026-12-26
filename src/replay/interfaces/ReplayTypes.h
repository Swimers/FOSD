#pragma once

#include "core/models/FrameData.h"
#include "core/models/ImuFrame.h"
#include <QDateTime>
#include <QString>
#include <QStringList>
#include <QVector>
#include <array>

namespace fosd {
namespace replay {

enum class ReplaySourceKind { None, Interrogator, Imu };

enum class ReplayMode { Auto, NodeDof, Strain, Wavelength };

enum class PlaybackState { Unloaded, Ready, Playing, Paused };

struct ReplayError {
    QString operation;
    QString message;
    QString path;
};

struct ReplayMeta {
    ReplaySourceKind kind = ReplaySourceKind::None;
    QString schemaId;
    QString sessionId;
    QString path;
    QDateTime startUtc;
    QString algorithmId;
    QStringList wavelengthLabels;
    QVector<quint8> imuAddresses;
    int wavelengthCount = 0;
    int strainCount = 0;
    int dofCount = 0;
    bool hasSource = false;
    bool hasWavelength = false;
    bool hasStrain = false;
    bool hasNodeDof = false;
    bool hasQuaternion = false;
    qint64 frameCount = 0;
    qint64 startTimestampMs = 0;
    qint64 durationMs = 0;

    bool supportsMode(ReplayMode mode) const {
        switch (mode) {
            case ReplayMode::Auto:
                return hasNodeDof || hasStrain || hasWavelength || hasQuaternion;
            case ReplayMode::NodeDof:
                return hasNodeDof;
            case ReplayMode::Strain:
                return hasStrain;
            case ReplayMode::Wavelength:
                return hasWavelength;
        }
        return false;
    }

    ReplayMode resolvedMode(ReplayMode requested, const QString &activeAlgorithmId = {}) const {
        if (kind == ReplaySourceKind::Imu)
            return ReplayMode::Auto;
        if (requested != ReplayMode::Auto)
            return requested;
        if (hasNodeDof && (algorithmId.isEmpty() || activeAlgorithmId.isEmpty() ||
                           algorithmId == activeAlgorithmId))
            return ReplayMode::NodeDof;
        if (hasStrain)
            return ReplayMode::Strain;
        if (hasWavelength)
            return ReplayMode::Wavelength;
        return ReplayMode::NodeDof;
    }
};

struct ReplayFrame {
    qint64 index = -1;
    qint64 timestampMs = 0;
    QString source;
    QVector<double> wavelengths;
    QVector<double> strains;
    QVector<double> nodeDofs;
    core::FrameSnapshotPtr imuFrame;
    QVector<core::ImuQuaternionSample> imuSamples;
    bool valid = false;
};

struct ReplayStatus {
    PlaybackState state = PlaybackState::Unloaded;
    ReplayMeta meta;
    ReplayMode mode = ReplayMode::Auto;
    double speed = 1.0;
    bool loop = false;
    qint64 frameIndex = -1;
    qint64 positionMs = 0;
    QString error;
};

} // namespace replay
} // namespace fosd

Q_DECLARE_METATYPE(fosd::replay::ReplayError)
Q_DECLARE_METATYPE(fosd::replay::ReplayMode)
Q_DECLARE_METATYPE(fosd::replay::PlaybackState)
Q_DECLARE_METATYPE(fosd::replay::ReplayStatus)

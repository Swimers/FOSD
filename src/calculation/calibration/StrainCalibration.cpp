#include "calculation/calibration/StrainCalibration.h"
#include <cmath>

namespace fosd {
namespace Calculation {
StrainCalibration::StrainCalibration(QObject *parent) : QObject(parent) {
    initializeCalibration();
}

void StrainCalibration::initializeCalibration() {
    m_calibrationChannelData = CalibrationChannelData();
    m_calibrationStrainData = CalibrationStrainData();
    m_lastError.clear();
}

void StrainCalibration::setCalibrationChannelData(const CalibrationChannelData &channelData) {
    m_calibrationChannelData = channelData;
}

void StrainCalibration::setCalibrationStrainData(const CalibrationStrainData &strainData) {
    m_calibrationStrainData = strainData;
}

CalibrationChannelData StrainCalibration::getCalibrationChannelData() const {
    return m_calibrationChannelData;
}

CalibrationStrainData StrainCalibration::getCalibrationStrainData() const {
    return m_calibrationStrainData;
}

bool StrainCalibration::checkPara() {
    m_lastError.clear();
    const auto &parameters = m_calibrationStrainData;
    const auto &channels = m_calibrationChannelData;
    if (parameters.originalWavelength.empty() || channels.channelIndices.empty())
        return fail(QStringLiteral("Wavelength references and channel mapping must not be empty"));
    if (channels.channelIndices.size() != channels.calibrationFactors.size())
        return fail(QStringLiteral("Channel indices and calibration factors size mismatch"));
    if (!channels.calibrationOffsets.empty() &&
        channels.channelIndices.size() != channels.calibrationOffsets.size())
        return fail(QStringLiteral("Channel indices and calibration offsets size mismatch"));
    if (!std::isfinite(parameters.A) || parameters.A == 0.0 || !std::isfinite(parameters.B) ||
        !std::isfinite(parameters.calibrationFactor) || parameters.calibrationFactor <= 0.0)
        return fail(QStringLiteral(
            "Calibration requires finite A/B, nonzero A and a positive finite factor"));
    for (double value : parameters.originalWavelength)
        if (!std::isfinite(value) || value <= 0.0)
            return fail(QStringLiteral("Original wavelengths must be positive and finite"));
    std::vector<bool> used(parameters.originalWavelength.size(), false);
    for (size_t index = 0; index < channels.channelIndices.size(); ++index) {
        const int source = channels.channelIndices[index];
        if (source < 0 || static_cast<size_t>(source) >= parameters.originalWavelength.size())
            return fail(QStringLiteral("Channel index is outside the wavelength array"));
        if (used[static_cast<size_t>(source)])
            return fail(QStringLiteral("Channel mapping contains duplicate source indices"));
        used[static_cast<size_t>(source)] = true;
        const double factor = channels.calibrationFactors[index];
        if (!std::isfinite(factor) || factor <= 0.0)
            return fail(QStringLiteral("Channel calibration factors must be positive and finite"));
        if (!channels.calibrationOffsets.empty() &&
            !std::isfinite(channels.calibrationOffsets[index]))
            return fail(QStringLiteral("Channel calibration offsets must be finite"));
    }
    return true;
}

bool StrainCalibration::fail(const QString &message) {
    m_lastError = message;
    emit errorOccurred(message);
    return false;
}

Strain StrainCalibration::applyWavelengthCalibration(const Wavelength &inputWavelength) {
    if (!checkPara())
        return {};
    if (inputWavelength.size() != m_calibrationStrainData.originalWavelength.size()) {
        fail(QStringLiteral("Input and reference wavelength counts must match"));
        return {};
    }
    for (double wavelength : inputWavelength) {
        if (!std::isfinite(wavelength) || wavelength <= 0.0) {
            fail(QStringLiteral("Input wavelengths must be positive and finite"));
            return {};
        }
    }
    Strain corrected = inputWavelength;
    const auto &channels = m_calibrationChannelData;
    for (size_t output = 0; output < channels.channelIndices.size(); ++output) {
        const size_t source = static_cast<size_t>(channels.channelIndices[output]);
        const double factor = channels.calibrationFactors[output];
        const double offset = channels.calibrationOffsets.empty()
                                  ? 0.0 : channels.calibrationOffsets[output];
        corrected[source] = inputWavelength[source] * factor + offset;
        if (!std::isfinite(corrected[source]) || corrected[source] <= 0.0) {
            fail(QStringLiteral("Wavelength calibration produced an invalid wavelength"));
            return {};
        }
    }
    return corrected;
}

Strain StrainCalibration::applyStrainCalibration(const Wavelength &calibratedWavelength) {
    if (!checkPara())
        return {};
    if (calibratedWavelength.size() != m_calibrationStrainData.originalWavelength.size()) {
        fail(QStringLiteral("Calibrated wavelength count does not match the reference"));
        return {};
    }
    Strain strains(calibratedWavelength.size());
    for (size_t i = 0; i < calibratedWavelength.size(); ++i) {
        if (!std::isfinite(calibratedWavelength[i]) || calibratedWavelength[i] <= 0.0) {
            fail(QStringLiteral("Calibrated wavelengths must be positive and finite"));
            return {};
        }
        strains[i] =
            (m_calibrationStrainData.calibrationFactor *
             (calibratedWavelength[i] - m_calibrationStrainData.originalWavelength[i])) /
                m_calibrationStrainData.A +
            m_calibrationStrainData.B;
        if (!std::isfinite(strains[i])) {
            fail(QStringLiteral("Strain calculation overflowed"));
            return {};
        }
    }
    return strains;
}

Strain StrainCalibration::applyCalibration(const Wavelength &inputWavelength) {
    const auto corrected = applyWavelengthCalibration(inputWavelength);
    return corrected.empty() ? Strain{} : applyStrainCalibration(corrected);
}

Strain StrainCalibration::rearrangeCalibration(const Strain &calibratedStrain) {
    if (!checkPara())
        return {};

    if (calibratedStrain.size() != m_calibrationStrainData.originalWavelength.size()) {
        fail(QStringLiteral("Strain and reference wavelength counts must match"));
        return {};
    }
    for (double value : calibratedStrain)
        if (!std::isfinite(value)) {
            fail(QStringLiteral("Strain values must be finite"));
            return {};
        }
    const auto &channels = m_calibrationChannelData;
    Strain rearrangedStrain(channels.channelIndices.size());
    for (size_t i = 0; i < rearrangedStrain.size(); ++i) {
        rearrangedStrain[i] = calibratedStrain[channels.channelIndices[i]];
        if (!std::isfinite(rearrangedStrain[i])) {
            fail(QStringLiteral("Channel calibration overflowed"));
            return {};
        }
    }
    return rearrangedStrain;
}

} // namespace Calculation
} // namespace fosd

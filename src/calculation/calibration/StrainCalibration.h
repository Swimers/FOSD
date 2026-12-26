#ifndef STRAINCALIBRATION_H
#define STRAINCALIBRATION_H

#pragma once
#include "config/interfaces/CoreParameters.h"

#include <vector>
#include <array>
#include <QObject>
#include <QString>

namespace fosd {
namespace Calculation {
using Strain = std::vector<double>;     // 节点自由度数组
using Wavelength = std::vector<double>; // 波长数组

class StrainCalibration final : public QObject {
    Q_OBJECT
public:
    explicit StrainCalibration(QObject *parent = nullptr);
    ~StrainCalibration() = default;

    void initializeCalibration();
    // 设置算法输入到原始波长记录的映射，以及每路波长倍率和 nm 偏置。
    // 参数在 checkPara() 和计算入口校验，不接受非有限偏置。
    void setCalibrationChannelData(const CalibrationChannelData &channelData);
    void setCalibrationStrainData(const CalibrationStrainData &strainData);
    CalibrationChannelData getCalibrationChannelData() const;
    CalibrationStrainData getCalibrationStrainData() const;
    QString lastError() const {
        return m_lastError;
    }

    bool checkPara();

    // Full chain stages. The first result remains in raw record order.
    Strain applyWavelengthCalibration(const Wavelength &inputWavelength);
    Strain applyStrainCalibration(const Wavelength &calibratedWavelength);
    Strain applyCalibration(const Wavelength &inputWavelength);
    Strain rearrangeCalibration(const Strain &calibratedStrain);

signals:
    void errorOccurred(const QString &errorMessage);

private:
    bool fail(const QString &message);
    QString m_lastError;
    CalibrationChannelData m_calibrationChannelData; // 校准通道数据
    CalibrationStrainData m_calibrationStrainData;   // 校准应变数据
};

} // namespace Calculation
} // namespace fosd

#endif

Q_DECLARE_METATYPE(fosd::Calculation::CalibrationStrainData)
Q_DECLARE_METATYPE(fosd::Calculation::CalibrationChannelData)

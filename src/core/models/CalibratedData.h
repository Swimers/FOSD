#pragma once
#include "FrameData.h"

namespace fosd {
namespace core {
struct CalibratedData {
    FrameSnapshotPtr sourceFrame;
    quint64 configurationRevision = 0;
    QVector<double> calibratedWavelengths; // Raw-order wavelengths after per-sensor correction.
    QVector<double> calibratedStrains; // Raw-order strain after the wavelength equation.
    QVector<double> selectedStrains;   // Actual IFE input after channel reordering.
    QVector<int> sourceIndices;        // Selected index -> original record index.
};

using CalibratedDataPtr = std::shared_ptr<const CalibratedData>;

} // namespace core
} // namespace fosd
Q_DECLARE_METATYPE(fosd::core::CalibratedDataPtr)

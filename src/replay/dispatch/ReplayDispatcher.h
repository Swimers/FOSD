#pragma once

#include "calculation/CalculationControl.h"
#include "replay/interfaces/ReplayTypes.h"
#include <functional>

namespace fosd {
namespace replay {

class ReplayDispatcher final {
public:
    using ImuSampleCallback = std::function<void(const core::ImuQuaternionSample &)>;

    explicit ReplayDispatcher(Calculation::CalculationControl *calculation = nullptr);

    void setCalculation(Calculation::CalculationControl *calculation);

    ReplayMode dispatch(const ReplayFrame &frame, const ReplayMeta &meta, ReplayMode requestedMode,
                        quint64 revision, const ImuSampleCallback &imuCallback = {},
                        QString *error = nullptr);

    static core::FrameSnapshotPtr buildSourceSnapshot(const ReplayFrame &frame,
                                                      const ReplayMeta &meta,
                                                      const QString &protocolTag,
                                                      quint64 revision);
    static core::FrameSnapshotPtr buildWavelengthSnapshot(const ReplayFrame &frame,
                                                          const ReplayMeta &meta,
                                                          quint64 revision);

private:
    Calculation::CalculationControl *m_calculation = nullptr;
};

} // namespace replay
} // namespace fosd

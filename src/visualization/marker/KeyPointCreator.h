#pragma once
#include "visualization/interfaces/VisualizationTypes.h"

namespace fosd {
namespace visualization {

// Creates/configures props only. Renderer ownership belongs to the manager.
class KeyPointCreator final {
public:
    static bool validateStyle(const KeyPointStyle &style,
                              QString *error = nullptr); // 检查 KeyPointStyle 有效性

    static KeyPointActors create(vtkIdType id, const std::array<double, 3> &position,
                                 const QString &label, const KeyPointStyle &style,
                                 KeyPointShape shape = KeyPointShape::Sphere,
                                 double cubeSideLengthMm = 0.0);
    static void configure(KeyPointActors &actors, const KeyPointStyle &style,
                          KeyPointShape shape, double cubeSideLengthMm = 0.0);
    static void setOrientation(KeyPointActors &actors, KeyPointShape shape,
                               const KeyPointOrientation &orientation,
                               const KeyPointAxesSettings &axesSettings = {});
    static void configureAxes(KeyPointActors &actors, const KeyPointAxesSettings &settings);
    static void setPosition(KeyPointActors &actors, const std::array<double, 3> &position,
                            const KeyPointStyle &style);
};
} // namespace visualization
} // namespace fosd

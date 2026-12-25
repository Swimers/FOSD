#pragma once
#include <QMetaType>
#include <QVariantMap>

namespace fosd {
namespace ui {
namespace classic {

enum class PanelId {
    Main,
    Connection,
    ChannelCalibration,
    Visualization,
    ModelPanel,
    ScenePanel,
    InfoPanel,
    ReplayPanel,
    KeyPointEdit,
    KeyPointSelect,
    HardwareData,
};

enum class WindowAction { Minimize, ToggleFullScreen };
} // namespace classic
} // namespace ui
} // namespace fosd

Q_DECLARE_METATYPE(fosd::ui::classic::PanelId)

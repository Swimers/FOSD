#pragma once
#include <QString>
#include <QStringList>
#include <array>
#include <cmath>

namespace fosd { 
namespace ui { 
namespace classic {

inline QString selectedPointStatus(const QString &id = QString(),
                                   const std::array<double,3> &original = {},
                                   const std::array<double,3> &display = {},
                                   bool surfaceMode = false, bool hasDisplay = true) {
    const bool valid = !id.isEmpty();
    auto coordinates = [](const std::array<double,3> &p, bool available) {
        QStringList fields;
        for (double value : p) {
            // Suppress rounded negative zero. Large values keep the reserved
            // width using scientific notation with two decimal places.
            const double rounded = std::abs(value) < 0.005 ? 0.0 : value;
            QString text = available ? QString::number(rounded, 'f', 2) : "--";
            if (text.size() > 12)
                text = QString::number(rounded, 'e', 2);
            fields.append(text.rightJustified(12));
        }
        return "(" + fields.join(", ") + ")";
    };
    return QString::fromUtf8("SelectedPoint ID: %1 | 原始位置: %2 | %3: %4 (mm) | %5")
        .arg((valid ? id : QString("--")).rightJustified(20),
             coordinates(original, valid),
             surfaceMode ? QString::fromUtf8("曲面坐标") : QString::fromUtf8("变形位置"),
             coordinates(display, valid && hasDisplay),
             valid ? QString::fromUtf8("已选择") : QString::fromUtf8("未选择"));
}

}
}
}

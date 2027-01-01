#pragma once
#include "visualization/interfaces/VisualizationTypes.h"
#include <QSet>
class vtkRenderer;
class vtkPolyData;
namespace fosd {
namespace visualization {
class KeyPointManager final {
public:
    KeyPointManager();
    ~KeyPointManager();

    void setRenderer(vtkRenderer *renderer);
    // Replacing the model resets all groups; every model vertex initially is a key point.
    void setModel(core::MeshGeometryPtr model, vtkPolyData *displayMesh);

    // Key points are membership data only. Removing a key also removes its displays/selection.
    bool setKeyPoints(const QVector<KeyPointDefinition> &points, QString *error = nullptr);
    QVector<KeyPointDefinition> keyPoints() const {
        return m_keyDefinitions;
    }
    bool contains(vtkIdType id) const {
        return m_keyIds.contains(id);
    }

    bool setDisplayedPoints(const QVector<DisplayedPointDefinition> &points,
                            QString *error = nullptr);
    bool setDisplayedPointOrientation(vtkIdType id, const KeyPointOrientation &orientation,
                                      QString *error = nullptr);
    QVector<DisplayedPointDefinition> displayedPoints() const {
        return m_displayedDefinitions;
    }
    bool visible() const {
        return m_visible;
    }

    bool setStyle(const KeyPointStyle &style, QString *error = nullptr);
    bool setSelectionStyle(const KeyPointStyle &style, QString *error = nullptr);
    // Shape and axes settings apply to displayed points. Interactive selection uses a sphere.
    bool setShape(KeyPointShape shape, QString *error = nullptr);
    KeyPointShape shape() const { return m_shape; }
    bool setAxesSettings(const KeyPointAxesSettings &settings, QString *error = nullptr);
    KeyPointAxesSettings axesSettings() const { return m_axesSettings; }
    KeyPointStyle style() const {
        return m_displayedStyle;
    }
    KeyPointStyle selectionStyle() const {
        return m_selectionStyle;
    }
    void setResult(const core::CalculationResultPtr &result);
    void setDeformationScale(double scale);
    std::array<double, 3> displayPosition(const DisplayedPointDefinition &point) const;
    void updatePositions();
    void setVisible(bool visible);

    bool setSelectedPoint(vtkIdType id);
    void clearSelection();
    void clear();

private:
    void add(const KeyPointActors &actors);
    void remove(const KeyPointActors &actors);
    void updateVisibility();
    void updateAxesVisibility(const KeyPointActors &actors, bool visible);
    std::array<double, 3> position(vtkIdType id) const;
    std::array<double, 3> position(const DisplayedPointDefinition &point) const;
    bool validModelPoint(vtkIdType id) const;

    vtkRenderer *m_renderer = nullptr; // Borrowed; Control outlives this manager.
    vtkPolyData *m_displayMesh = nullptr;
    core::MeshGeometryPtr m_model;
    core::CalculationResultPtr m_result;
    double m_deformationScale = 1.0;
    QVector<KeyPointDefinition> m_keyDefinitions;
    QSet<vtkIdType> m_keyIds;
    QVector<DisplayedPointDefinition> m_displayedDefinitions;

    KeyPointStyle m_displayedStyle;
    KeyPointShape m_shape = KeyPointShape::Sphere;
    KeyPointAxesSettings m_axesSettings;
    QMap<vtkIdType, KeyPointActors> m_displayedActors;

    KeyPointActors m_selectedActors;
    KeyPointStyle m_selectionStyle;
    bool m_visible = true;
};
} // namespace visualization
} // namespace fosd

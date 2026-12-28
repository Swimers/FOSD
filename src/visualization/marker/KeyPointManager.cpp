#include "KeyPointManager.h"
#include "KeyPointCreator.h"
#include <vtkActor.h>
#include <vtkBillboardTextActor3D.h>
#include <vtkCubeSource.h>
#include <vtkPolyData.h>
#include <vtkPropAssembly.h>
#include <vtkProperty.h>
#include <vtkRenderer.h>
#include <vtkSphereSource.h>
#include <QSet>
#include <algorithm>
#include <cmath>
namespace fosd {
namespace visualization {
KeyPointManager::KeyPointManager() {
    // 初始化默认参数
    m_selectionStyle = SelectionStyleSettings();
}

KeyPointManager::~KeyPointManager() {
    clear();
}

void KeyPointManager::add(const KeyPointActors &actors) {
    if (!m_renderer || !actors.marker)
        return;

    m_renderer->AddViewProp(actors.marker);
    m_renderer->AddViewProp(actors.label);
    if (actors.axes && actors.shape == KeyPointShape::Cube)
        m_renderer->AddViewProp(actors.axes);
}

void KeyPointManager::remove(const KeyPointActors &actors) {
    if (!m_renderer || !actors.marker)
        return;
    m_renderer->RemoveViewProp(actors.marker);
    m_renderer->RemoveViewProp(actors.label);
    if (actors.axes)
        m_renderer->RemoveViewProp(actors.axes);
}

void KeyPointManager::setRenderer(vtkRenderer *renderer) {
    if (m_renderer == renderer)
        return;

    for (const auto &actors : m_displayedActors)
        remove(actors);
    remove(m_selectedActors);

    m_renderer = renderer;
    for (const auto &actors : m_displayedActors)
        add(actors);
    add(m_selectedActors);
}

void KeyPointManager::setModel(core::ModelDataPtr model, vtkPolyData *displayMesh) {
    clear();
    m_model = std::move(model);
    m_displayMesh = displayMesh;
    if (m_model && m_displayMesh) {
        m_keyDefinitions.reserve(m_model->size());
        for (auto it = m_model->constBegin(); it != m_model->constEnd(); ++it) {
            const auto id = vtkIdType(it.key());
            if (validModelPoint(id)) {
                KeyPointDefinition point;
                point.pointId = id;
                m_keyDefinitions.append(point);
                m_keyIds.insert(id);
            }
        }
    }
}

std::array<double, 3> KeyPointManager::position(vtkIdType id) const {
    std::array<double, 3> xyz{{0, 0, 0}};
    if (m_result && m_result->gpuDeferredPoints && m_result->compiledModel && m_model && m_model->contains(id)) {
        const auto raw = m_model->value(id);
        const std::vector<double> dofs(m_result->nodeDofs.cbegin(), m_result->nodeDofs.cend());
        std::array<double, 3> value{};
        if (raw.size() == 3 && m_result->compiledModel->evaluatePointByIdMm(
                core::PointId(id), dofs.data(), dofs.size(), value)) {
            if (m_result->geometrySource == core::GeometrySource::SurfacePositions)
                return value;
            return {{raw[0] + m_deformationScale * value[0], raw[1] + m_deformationScale * value[1],
                     raw[2] + m_deformationScale * value[2]}};
        }
    }
    if (m_displayMesh && id >= 0 && id < m_displayMesh->GetNumberOfPoints())
        m_displayMesh->GetPoint(id, xyz.data());
    return xyz;
}

bool KeyPointManager::setKeyPoints(const QVector<KeyPointDefinition> &points, QString *error) {
    if (error)
        error->clear();

    QSet<vtkIdType> ids;
    for (const auto &point : points) {
        if (!validModelPoint(point.pointId) || ids.contains(point.pointId)) {
            if (error)
                *error =
                    QStringLiteral("Key points require unique IDs present in the current model");
            return false;
        }
        ids.insert(point.pointId);
    }
    m_keyDefinitions = points;
    m_keyIds = ids;
    // Reconcile dependent groups only after the new membership has been validated.
    for (int i = m_displayedDefinitions.size() - 1; i >= 0; --i) {
        const auto &point = m_displayedDefinitions[i];
        if (point.source == DisplayedPointSource::Model && !contains(point.pointId)) {
            remove(m_displayedActors.take(point.pointId));
            m_displayedDefinitions.removeAt(i);
        }
    }
    if (m_selectedActors.pointId >= 0 && !contains(m_selectedActors.pointId))
        clearSelection();
    updateVisibility();
    return true;
}

bool KeyPointManager::validModelPoint(vtkIdType id) const {
    return m_model && m_displayMesh && id >= 0 && id < m_displayMesh->GetNumberOfPoints() &&
           m_model->contains(id) && m_model->value(id).size() == 3;
}

std::array<double, 3> KeyPointManager::position(const DisplayedPointDefinition &point) const {
    if (point.source != DisplayedPointSource::External)
        return position(point.pointId);
    if (!m_result)
        return point.positionMm;
    if (m_result->geometrySource == core::GeometrySource::SurfacePositions) {
        const auto deformed = m_result->externalDeformedModel.constFind(point.pointId);
        if (deformed != m_result->externalDeformedModel.constEnd() && deformed->size() == 3 &&
            std::isfinite((*deformed)[0]) && std::isfinite((*deformed)[1]) &&
            std::isfinite((*deformed)[2])) {
            return {{(*deformed)[0], (*deformed)[1], (*deformed)[2]}};
        }
        return point.positionMm;
    }
    const auto delta = m_result->externalDisplacementMap.constFind(point.pointId);
    if (delta != m_result->externalDisplacementMap.constEnd() && delta->size() == 3 &&
        std::isfinite((*delta)[0]) && std::isfinite((*delta)[1]) && std::isfinite((*delta)[2])) {
        return {{point.positionMm[0] + m_deformationScale * (*delta)[0],
                 point.positionMm[1] + m_deformationScale * (*delta)[1],
                 point.positionMm[2] + m_deformationScale * (*delta)[2]}};
    }
    return point.positionMm;
}

void KeyPointManager::setResult(const core::CalculationResultPtr &result) {
    m_result = result;
}

void KeyPointManager::setDeformationScale(double scale) {
    if (std::isfinite(scale))
        m_deformationScale = scale;
}

std::array<double, 3> KeyPointManager::displayPosition(const DisplayedPointDefinition &point) const {
    return position(point);
}

bool KeyPointManager::setDisplayedPoints(const QVector<DisplayedPointDefinition> &points,
                                         QString *error) {
    if (error)
        error->clear();
    QSet<vtkIdType> ids;
    for (const auto &point : points) {
        bool valid = point.pointId >= 0 && !ids.contains(point.pointId);
        if (point.source == DisplayedPointSource::Model)
            valid = valid && validModelPoint(point.pointId) && contains(point.pointId);
        else if (point.source == DisplayedPointSource::External) {
            valid = valid && (!m_model || !m_model->contains(point.pointId));
            for (double coordinate : point.positionMm)
                valid = valid && std::isfinite(coordinate);
        } else
            valid = false;
        if (!valid) {
            if (error)
                *error = QStringLiteral(
                    "Displayed points require unique nonnegative IDs, key-point membership for "
                    "model vertices, and finite external coordinates");
            return false;
        }
        if (!std::isfinite(point.cubeSideLengthMm) || point.cubeSideLengthMm < 0.0 ||
            !point.orientation.isValid()) {
            if (error)
                *error = QStringLiteral("Displayed points require a finite nonnegative cube size and "
                                        "a finite nonzero quaternion");
            return false;
        }
        ids.insert(point.pointId);
    }

    // Reuse surviving actors and labels when definitions change.
    for (auto it = m_displayedActors.begin(); it != m_displayedActors.end();) {
        if (!ids.contains(it.key())) {
            remove(it.value());
            it = m_displayedActors.erase(it);
        } else
            ++it;
    }
    m_displayedDefinitions = points;
    for (const auto &point : points) {
        if (!m_displayedActors.contains(point.pointId)) {
            auto actors = KeyPointCreator::create(point.pointId, position(point), point.label,
                                                  m_displayedStyle, m_shape, point.cubeSideLengthMm);
            m_displayedActors.insert(point.pointId, actors);
            add(actors);
        } else {
            auto &actors = m_displayedActors[point.pointId];
            actors.text =
                point.label.isEmpty() ? QString::number(qlonglong(point.pointId)) : point.label;
            KeyPointCreator::configure(actors, m_displayedStyle, m_shape, point.cubeSideLengthMm);
        }
        KeyPointCreator::setOrientation(m_displayedActors[point.pointId], m_shape, point.orientation,
                                        m_axesSettings);
    }
    updatePositions();
    updateVisibility();
    return true;
}

bool KeyPointManager::setDisplayedPointOrientation(vtkIdType id,
                                                    const KeyPointOrientation &orientation,
                                                    QString *error) {
    if (error)
        error->clear();
    const auto point = std::find_if(m_displayedDefinitions.begin(), m_displayedDefinitions.end(),
                                    [id](const DisplayedPointDefinition &p) { return p.pointId == id; });
    if (point == m_displayedDefinitions.end() || !orientation.isValid()) {
        if (error)
            *error = QStringLiteral("Orientation requires an existing displayed point and "
                                    "a finite nonzero quaternion");
        return false;
    }
    point->orientation = orientation;
    KeyPointCreator::setOrientation(m_displayedActors[id], m_shape, orientation, m_axesSettings);
    return true;
}

bool KeyPointManager::setShape(KeyPointShape shape, QString *error) {
    if (error)
        error->clear();
    if (shape != KeyPointShape::Sphere && shape != KeyPointShape::Cube) {
        if (error)
            *error = QStringLiteral("Unknown key point shape");
        return false;
    }
    if (m_shape == shape)
        return true;
    m_shape = shape;
    for (const auto &point : m_displayedDefinitions) {
        auto &actors = m_displayedActors[point.pointId];
        KeyPointCreator::configure(actors, m_displayedStyle, m_shape, point.cubeSideLengthMm);
        KeyPointCreator::setOrientation(actors, m_shape, point.orientation, m_axesSettings);
    }
    updateVisibility();
    return true;
}

bool KeyPointManager::setAxesSettings(const KeyPointAxesSettings &settings, QString *error) {
    if (error)
        error->clear();
    const auto &angles = settings.initialEulerDegrees;
    if (!std::all_of(angles.begin(), angles.end(), [](double angle) { return std::isfinite(angle); })) {
        if (error)
            *error = QStringLiteral("Key point axes require finite initial Euler angles");
        return false;
    }
    m_axesSettings = settings;
    for (auto &actors : m_displayedActors)
        KeyPointCreator::configureAxes(actors, m_axesSettings);
    return true;
}

bool KeyPointManager::setStyle(const KeyPointStyle &style, QString *error) {
    if (!KeyPointCreator::validateStyle(style, error))
        return false;
    m_displayedStyle = style;
    for (const auto &point : m_displayedDefinitions)
        KeyPointCreator::configure(m_displayedActors[point.pointId], m_displayedStyle,
                                   m_shape, point.cubeSideLengthMm);
    updatePositions();
    updateVisibility();
    return true;
}

bool KeyPointManager::setSelectionStyle(const KeyPointStyle &style, QString *error) {
    if (!KeyPointCreator::validateStyle(style, error))
        return false;
    m_selectionStyle = style;
    KeyPointCreator::configure(m_selectedActors, m_selectionStyle, KeyPointShape::Sphere);
    updatePositions();
    updateVisibility();
    return true;
}

void KeyPointManager::updatePositions() {
    for (const auto &point : m_displayedDefinitions)
        KeyPointCreator::setPosition(m_displayedActors[point.pointId], position(point),
                                     m_displayedStyle);
    if (m_selectedActors.pointId >= 0)
        KeyPointCreator::setPosition(m_selectedActors, position(m_selectedActors.pointId),
                                     m_selectionStyle);
}

void KeyPointManager::updateVisibility() {
    for (auto &actors : m_displayedActors) {
        const bool visible = m_visible;
        actors.marker->SetVisibility(visible);
        actors.label->SetVisibility(visible && m_displayedStyle.labelsVisible);
        updateAxesVisibility(actors, visible);
    }
    if (m_selectedActors.marker) {
        const bool overlapsCube = m_shape == KeyPointShape::Cube && m_visible &&
                                  m_displayedActors.contains(m_selectedActors.pointId);
        // Keep the selected sphere visible without covering the cube and its axes.
        m_selectedActors.marker->GetProperty()->SetRepresentation(overlapsCube ? VTK_WIREFRAME
                                                                               : VTK_SURFACE);
        m_selectedActors.marker->VisibilityOn();
        m_selectedActors.label->SetVisibility(m_selectionStyle.labelsVisible &&
                                              !(overlapsCube && m_displayedStyle.labelsVisible));
    }
}

void KeyPointManager::updateAxesVisibility(const KeyPointActors &actors, bool visible) {
    if (!actors.axes)
        return;
    const bool cube = actors.shape == KeyPointShape::Cube;
    actors.axes->SetVisibility(cube && visible);
    if (!m_renderer)
        return;
    if (cube)
        m_renderer->AddViewProp(actors.axes);
    else
        m_renderer->RemoveViewProp(actors.axes);
}

void KeyPointManager::setVisible(bool visible) {
    m_visible = visible;
    updateVisibility();
}

bool KeyPointManager::setSelectedPoint(vtkIdType id) {
    if (!validModelPoint(id) || !contains(id))
        return false;
    if (id == m_selectedActors.pointId) {
        KeyPointCreator::setPosition(m_selectedActors, position(id), m_selectionStyle);
        return true;
    }
    remove(m_selectedActors);
    m_selectedActors = KeyPointCreator::create(id, position(id), QString(), m_selectionStyle,
                                               KeyPointShape::Sphere);
    add(m_selectedActors);
    updateVisibility();
    return true;
}

void KeyPointManager::clearSelection() {
    remove(m_selectedActors);
    m_selectedActors = KeyPointActors();
    updateVisibility();
}

void KeyPointManager::clear() {
    // 先从渲染器摘除所有标记，再清空内部状态。
    // setModel 与析构都依赖本函数，不能留下指向旧 displayMesh 的残留 actor。
    for (const auto &actors : m_displayedActors)
        remove(actors);
    remove(m_selectedActors);

    m_displayedActors.clear();
    m_keyDefinitions.clear();
    m_keyIds.clear();
    m_displayedDefinitions.clear();
    m_selectedActors = KeyPointActors();
    m_result.reset();
    m_model.reset();
    m_displayMesh = nullptr;
}
} // namespace visualization
} // namespace fosd

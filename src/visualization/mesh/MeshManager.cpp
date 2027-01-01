#include "MeshManager.h"

#include <vtkPolyData.h>
#include <vtkSTLReader.h>
#include <vtkPoints.h>
#include <QFile>
#include <QTemporaryFile>
#include <limits>
namespace fosd {
namespace visualization {
MeshManager::MeshManager() = default;
MeshManager::~MeshManager() = default;

bool MeshManager::loadModel(const QString &path, QString *error) {
    // 读取STL模型
    auto reader = vtkSmartPointer<vtkSTLReader>::New();
    QFile input(path); QTemporaryFile copy;
    if(!input.open(QIODevice::ReadOnly) || !copy.open()) { if(error) *error=QStringLiteral("Cannot open model: %1").arg(path); return false; }
    while(!input.atEnd()) { const auto bytes=input.read(1024*1024); if(bytes.isEmpty() && input.error()!=QFile::NoError) {if(error) *error=input.errorString(); return false;} if(copy.write(bytes)!=bytes.size()) {if(error) *error=copy.errorString(); return false;} }
    copy.flush();
    reader->SetFileName(QFile::encodeName(copy.fileName()).constData());
    reader->Update();
    auto *mesh = reader->GetOutput();
    if (!mesh || !mesh->GetNumberOfPoints() || !mesh->GetNumberOfCells()) {
        if (error)
            *error = QStringLiteral("Cannot read a nonempty STL mesh: %1").arg(path);
        return false;
    }

    auto geometry = std::make_shared<core::MeshGeometry>();
    const auto count = mesh->GetNumberOfPoints();
    if (count > std::numeric_limits<int>::max()) {
        if (error)
            *error = QStringLiteral("Mesh exceeds the supported point count");
        return false;
    }
    geometry->pointIds.resize(int(count));
    geometry->positionsMm.resize(int(count));
    for (int id = 0; id < count; ++id) {
        geometry->pointIds[id] = id;
        mesh->GetPoint(id, geometry->positionsMm[id].data());
    }
    if (!geometry->finalizeInPlace()) {
        if (error)
            *error = QStringLiteral("Invalid mesh coordinates");
        return false;
    }

    m_originalMesh = vtkSmartPointer<vtkPolyData>::New();
    m_originalMesh->DeepCopy(mesh);
    m_originalGeometry = std::move(geometry);
    
    return true;
}

void MeshManager::clear() {
    m_originalMesh = nullptr;
    m_originalGeometry.reset();
}

core::MeshGeometryPtr MeshManager::originalGeometry() const {
    return m_originalGeometry;
}

qint64 MeshManager::polygonCount() const {
    return m_originalMesh ? qint64(m_originalMesh->GetNumberOfPolys()) : 0;
}

const vtkPolyData *MeshManager::originalMesh() const {
    return m_originalMesh;
}

} // namespace visualization
} // namespace fosd

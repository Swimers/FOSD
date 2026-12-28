#pragma once

// Authoritative parameter structures. Moved without changing their defaults;
// original module headers re-export these names for source compatibility.
#include "core/models/ModelData.h"
#include "core/models/ImuFrame.h"
#include <QHostAddress>
#include <QSerialPort>
#include <QFlags>
#include <array>
#include <vector>

namespace fosd {
namespace logging {
struct LoggingParameters { bool enabled=true; int minLevel=1; int maxFileSizeMb=10; int maxFiles=10; int retentionDays=14; bool enableCrashDump=true; int maxCrashDumps=5; QString categoryRules; };
} // namespace logging
namespace communication {
enum class Channel { Serial, Udp, Tcp };

enum class ConnectionState { Closed, Opening, Ready, Listening, Connected };

enum class TcpRole { Client, Server };

struct Endpoint {
    QHostAddress address;
    quint16 port = 0;

    // A peer needs both a concrete address and a nonzero port.
    bool isValid() const {
        return !address.isNull() && port != 0;
    }
};

struct SerialConfig {
    QString portName;
    qint32 baudRate = 115200;
    QSerialPort::DataBits dataBits = QSerialPort::Data8;
    QSerialPort::Parity parity = QSerialPort::NoParity;
    QSerialPort::StopBits stopBits = QSerialPort::OneStop;
    QSerialPort::FlowControl flowControl = QSerialPort::NoFlowControl;
};

struct UdpConfig {
    QHostAddress bindAddress = QHostAddress::AnyIPv4;
    quint16 localPort = 0; // 0 asks the OS for an available port.
    Endpoint defaultPeer;
};

struct TcpConfig {
    TcpRole role = TcpRole::Client;
    QString host = QStringLiteral("127.0.0.1"); // Client address or host name.
    QHostAddress listenAddress = QHostAddress::AnyIPv4;
    quint16 port = 0;
};
} // namespace communication
namespace Calculation {
struct CalibrationStrainData {
    std::vector<double> originalWavelength;
    double calibrationFactor = 0.00075;
    double A = 0.0;
    double B = 0.0;
};

struct CalibrationChannelData {
    std::vector<int> channelIndices;        // 校准通道索引数组
    // Each vector follows the algorithm input order. channelIndices maps that
    // position to a raw wavelength record. Factors and offsets are applied to
    // wavelength before the global strain equation.
    std::vector<double> calibrationFactors; // wavelength scale, positive
    std::vector<double> calibrationOffsets; // wavelength offset in nm
};

enum class CalculationAlgorithm { HYY };

struct CalculationConfiguration {
    CalculationAlgorithm algorithm = CalculationAlgorithm::HYY;
    CalibrationStrainData strainCalibration;   // 校准应变数据
    CalibrationChannelData channelCalibration; // 校准通道数据
};

enum class ImuMountingScheme { BSpline800x400 = 0, Membrane1000x1000 = 1 };

struct ImuMountingOrder {
    // 800x400 mm B-spline scheme: low-Y row (210 mm), then high-Y row (410 mm),
    // from low to high X (150..750 mm) within each row.
    std::array<int, core::ImuCount> sensorAddresses{{0x50, 0x51, 0x52, 0x53,
                                                     0x54, 0x55, 0x56, 0x57}};
    // 1000x1000 mm Lagrange/Q8 membrane scheme: high-Y row (750 mm), then low-Y row (250 mm),
    // from low to high X (125..875 mm) within each row.
    std::array<int, core::ImuCount> membraneSensorAddresses{{0x50, 0x51, 0x52, 0x53,
                                                             0x54, 0x55, 0x56, 0x57}};
    const std::array<int, core::ImuCount> &addressesForScheme(ImuMountingScheme scheme) const {
        return scheme == ImuMountingScheme::Membrane1000x1000 ? membraneSensorAddresses
                                                              : sensorAddresses;
    }
    bool isSchemeValid(ImuMountingScheme scheme) const;
    bool isValid() const;
};

struct ReconstructionModelSettings {
    QString hyyIfe = QStringLiteral("data/Model/LeftWing2_new.stl");
    QString wing3FbgIfe = QStringLiteral("data/Model/LeftWing2_new.stl");
    QString yzxFiveIfe = QStringLiteral("data/Model/YZX5.stl");
    QString imuBSpline = QStringLiteral("data/Model/imu_flat_reference_800x400mm.stl");
    QString imuBSplineSurface = QStringLiteral("data/Model/imu_flat_reference_800x400mm.stl");
    QString imuLagrange1m = QStringLiteral("data/Model/imu_membrane_1000x1000mm.stl");
    QString imuQ81m = QStringLiteral("data/Model/imu_membrane_1000x1000mm.stl");
};
} // namespace Calculation
namespace protocol {
struct ImuFilterSettings {
    bool movingAverageEnabled = true;
    int movingAverageWindow = 5;
    bool lowPassEnabled = true;
    double lowPassAlpha = 0.3;

    bool operator==(const ImuFilterSettings &other) const {
        return movingAverageEnabled == other.movingAverageEnabled &&
               movingAverageWindow == other.movingAverageWindow &&
               lowPassEnabled == other.lowPassEnabled &&
               lowPassAlpha == other.lowPassAlpha;
    }
    bool operator!=(const ImuFilterSettings &other) const {
        return !(*this == other);
    }
};
} // namespace protocol
namespace storage {
enum class StorageFormat { Csv, SQLite };
enum class PrecisionMode { Compact, Full };

// Timestamp (ts_ms relative to session start, start_utc recorded in header/meta)
// is always stored for interrogator records.
enum class InterrogatorField {
    Source = 1,
    Wavelength = 2,
    Strain = 4,
    NodeDof = 8,
};
Q_DECLARE_FLAGS(InterrogatorFields, InterrogatorField)
constexpr int SupportedInterrogatorFieldMask = int(InterrogatorField::Source) |
                                               int(InterrogatorField::Wavelength) |
                                               int(InterrogatorField::Strain) |
                                               int(InterrogatorField::NodeDof);

struct InterrogatorStorageConfig {
    StorageFormat format = StorageFormat::Csv;
    PrecisionMode precision = PrecisionMode::Compact;
    QString path;
    InterrogatorFields fields = InterrogatorField::Wavelength;
};

// Timestamp (ts_utc) is always stored for IMU records.
enum class ImuField {
    Address = 1,
    Quaternion = 2,
};
Q_DECLARE_FLAGS(ImuFields, ImuField)
constexpr int SupportedImuFieldMask = int(ImuField::Address) | int(ImuField::Quaternion);

struct ImuStorageConfig {
    StorageFormat format = StorageFormat::Csv;
    PrecisionMode precision = PrecisionMode::Compact;
    QString path;
    ImuFields fields = ImuFields(ImuField::Address) | ImuField::Quaternion;
};
} // namespace storage
namespace visualization {
struct VisualizationRuntimeSettings {
    double deformationScale = 1.0;
    int refreshIntervalMs = 33;
    QString accelerationMode = QStringLiteral("auto");
    int gpuMinVertexThreshold = 5000;
};

enum class ScalarField { DisplacementX, DisplacementY, DisplacementZ, Magnitude, Custom };

enum class ScalarMappingMode { Normalized, Physical };

enum class ScalarValueMode { Signed, Absolute };

enum class ColorRangeMode { Automatic, Manual };

enum class CameraPreset { Isometric, Front, Back, Left, Right, Top, Bottom };

enum class GridPlane { XZ, XY, YZ };

enum class CameraProjection { Perspective, Parallel };

struct ScalarColorSettings {
    bool enabled = false;
    ScalarField field = ScalarField::Magnitude;
    ScalarMappingMode mappingMode = ScalarMappingMode::Normalized;
    ScalarValueMode valueMode = ScalarValueMode::Signed;
    ColorRangeMode rangeMode = ColorRangeMode::Manual;
    double minimum = 0.0;
    double maximum = 50.0;
    double hueStart = 0.6;
    double hueEnd = 0.1;
};

struct AxesSettings {
    bool visible = false;
    bool labelsVisible = true;
    double lengthMm = 100.0;
    std::array<double, 3> originMm{{0, 0, 0}};
    int fontSize = 10;
};

struct GridSettings {
    std::array<bool, 3> visible{{false, false, false}}; // XZ, XY, YZ.
    double halfExtentMm = 1500.0;
    int divisions = 50; // Intervals from the origin to each edge.
    std::array<double, 3> originMm{{0, 0, 0}};
    std::array<double, 3> color{{0.7, 0.7, 0.7}};
    double opacity = 0.1;
    double lineWidth = 1.0;
};

struct BackgroundSettings {
    bool gradient = false;
    std::array<double, 3> bottomColor{{0, 0, 0}};
    std::array<double, 3> topColor{{0.2, 0.3, 0.5}};
};

struct CameraSettings {
    CameraProjection projection = CameraProjection::Perspective;
    double viewAngleDegrees = 30.0;
    double parallelScaleMm = 1000.0; // Half the visible vertical extent.
    bool locked = false;             // Mouse camera lock; explicit API changes remain allowed.
};

struct WorldSettings {
    bool groundVisible = false;
    bool skyVisible = false;
    double groundHalfExtentMm = 10000.0;
    double groundYmm = -100.0; // Legacy ground lies in XZ (Y is constant).
    double skyRadiusMm = 20000.0;
    std::array<double, 3> centerMm{{0, 0, 0}};
    std::array<double, 3> groundColor{{0.3, 0.6, 0.3}};
    std::array<double, 3> skyColor{{0.6, 0.85, 1.0}};
    QString groundTexturePath; // Empty = solid color; file or Qt resource path.
    QString skyTexturePath;
};

struct KeyPointStyle {
    double radiusMm = 5.0;
    std::array<double, 3> color{{1.0, 0.3, 0.1}};
    std::array<double, 3> labelColor{{1.0, 1.0, 1.0}};
    std::array<double, 3> labelOffsetMm{{0.0, 0.0, 8.0}};
    int fontSize = 14;
    int sphereResolution = 16;
    bool labelsVisible = true;
};

struct PickingSettings {
    bool enabled = true;
    bool onlyKeyPoints =
        false; // Legacy INI field; interactive selection always requires KeyPoints.
    bool clearOnCameraInteraction = false; // 标志位，旋转/平移/缩放相机时，是否自动取消当前选中的点
    double tolerance = 0.009;     // Fraction of render-window diagonal (VTK).
    int clickTolerancePixels = 4; // Device pixels, not Qt logical pixels.
};

struct SelectionStyleSettings : KeyPointStyle {
    SelectionStyleSettings() {
        radiusMm = 7;
        color = {{0.0, 1.0, 1.0}};
        labelColor = {{0.0, 1.0, 1.0}};
    }
};
} // namespace visualization
} // namespace fosd

Q_DECLARE_OPERATORS_FOR_FLAGS(fosd::storage::InterrogatorFields)
Q_DECLARE_OPERATORS_FOR_FLAGS(fosd::storage::ImuFields)

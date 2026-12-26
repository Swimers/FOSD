#include "ParameterTestIsolation.h"
#include "calculation/CalculationControl.h"
#include "calculation/imu/ImuBSplineSurface.h"
#include "calculation/fbg/Wing3FbgIFE.h"
#include "protocol/ProtocolControl.h"
#include "protocol/parsers/MPWavelengthParser.h"
#include "communication/decoders/PacketDecoders.h"
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QJsonArray>
#include <QSignalSpy>
#include <QUdpSocket>
#include <QtEndian>
#include <QtTest>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstring>
#include <limits>
#include <thread>
#include <type_traits>

using namespace fosd;
using namespace fosd::Calculation;
static_assert(std::is_const<core::CalculationResultPtr::element_type>::value,
              "Results must be immutable");
static_assert(std::is_const<core::CalculationRepositoryPtr::element_type>::value,
              "Consumers cannot publish");

namespace {
CalculationConfiguration settings() {
    CalculationConfiguration configuration;
    configuration.strainCalibration.originalWavelength.assign(12, 1000.0);
    configuration.strainCalibration.calibrationFactor = 1.0;
    configuration.strainCalibration.A = 1.0;
    for (int index = 0; index < 12; ++index) {
        configuration.channelCalibration.channelIndices.push_back(index);
        configuration.channelCalibration.calibrationFactors.push_back(1.0);
    }
    return configuration;
}

core::ModelData model() {
    core::ModelData data;
    for (int index = 0; index < 30; ++index)
        data.insert(core::PointId(index * 13), {double(index * 40), 10.0, -20.0});
    data.insert(std::numeric_limits<core::PointId>::max() - 2, {1400.0, 20.0, 30.0});
    return data;
}

core::FrameSnapshotPtr frame(float firstValue = 1001.0f, quint64 revision = 1) {
    core::WavelengthFrame values;
    values.recordCount = 12;
    for (int index = 0; index < 12; ++index) {
        core::WavelengthRecord record;
        record.channel = 1;
        record.sensor = quint8(index + 1);
        record.wavelength = index == 0 ? firstValue : 1000.0f;
        values.records.append(record);
    }
    core::FrameSnapshot snapshot;
    snapshot.protocolId = QStringLiteral("mp.wavelength");
    snapshot.revision = revision;
    snapshot.data = std::make_shared<const core::WavelengthFrame>(std::move(values));
    return std::make_shared<const core::FrameSnapshot>(std::move(snapshot));
}

struct QuadraticHeight {
    double x, y, xx, xy, yy;

    double at(double u, double v) const {
        return x * u + y * v + xx * u * u + xy * u * v + yy * v * v;
    }
};

std::array<double, 4> quaternionFromSlopes(double dzdx, double dzdy) {
    const double nz = 1.0 / std::sqrt(1.0 + dzdx * dzdx + dzdy * dzdy);
    const double w = std::sqrt((1.0 + nz) / 2.0);
    return {{w, dzdy * nz / (2.0 * w), -dzdx * nz / (2.0 * w), 0.0}};
}

core::ImuFrame imuSurface(const QuadraticHeight &height) {
    core::ImuFrame frame;
    for (int i = 0; i < core::ImuCount; ++i) {
        const double x = 0.1 + 0.2 * (i % 4), y = 0.1 + 0.2 * (i / 4);
        auto &sample = frame.samples[i];
        sample.address = quint8(core::ImuFirstAddress + i);
        sample.quaternionWxyz = quaternionFromSlopes(height.x + 2.0 * height.xx * x + height.xy * y,
                                                      height.y + height.xy * x + 2.0 * height.yy * y);
    }
    return frame;
}

core::FrameSnapshotPtr imuSnapshot(const core::ImuFrame &frame, quint64 revision) {
    core::FrameSnapshot snapshot;
    snapshot.protocolId = QStringLiteral("wit-modbus-rtu");
    snapshot.revision = revision;
    snapshot.data = std::make_shared<const core::ImuFrame>(frame);
    return std::make_shared<const core::FrameSnapshot>(std::move(snapshot));
}

struct Trace {
    std::atomic<QThread *> factoryThread{nullptr};
    std::atomic<QThread *> solveThread{nullptr};
    std::atomic<QThread *> inputThread{nullptr};
    std::atomic<int> pointCalls{0};
    std::atomic<int> solveCalls{0};
    std::atomic<bool> destroyedOnWorker{false};
};
class TranslationIFE final : public IFrameIFE {
public:
    explicit TranslationIFE(Trace *trace) : m_trace(trace) {
        m_trace->factoryThread.store(QThread::currentThread());
    }
    ~TranslationIFE() override {
        m_trace->destroyedOnWorker.store(QThread::currentThread() == m_trace->factoryThread.load());
    }
    QString IFEId() const override {
        return QStringLiteral("test.translation");
    }
    NodeDofs calculateDofs(const Strain &strain) const override {
        m_trace->solveThread.store(QThread::currentThread());
        m_trace->solveCalls.fetch_add(1);
        return {strain.at(0)}; // The controller must not impose HYY's layout.
    }
    Displacement calculateDisplacement(const Point3D &point, const NodeDofs &dofs) const override {
        m_trace->pointCalls.fetch_add(1);
        // Fail after earlier points succeeded, to exercise atomic publication.
        if (point.x >= 400.0 && dofs[0] >= 3.0) {
            return {{std::numeric_limits<double>::quiet_NaN(), 0, 0}};
        }
        return {{dofs[0] * 0.001, 0.002, 0.003}};
    }

private:
    Trace *m_trace;
};
std::unique_ptr<IFrameIFE> translationFactory(Trace *trace) {
    return std::unique_ptr<IFrameIFE>(new TranslationIFE(trace));
}

protocol::FrameParsers mpParsers() {
    protocol::FrameParsers parsers;
    parsers.emplace_back(new protocol::MPWavelengthParser);
    return parsers;
}

std::unique_ptr<communication::IPacketDecoder> observedDecoder(Trace *trace,
                                                               communication::Channel channel) {
    trace->inputThread.store(QThread::currentThread());
    return communication::createPacketDecoder(channel);
}

QByteArray wirePacket() {
    QByteArray packet = QByteArray::fromHex("5aa501010c0001000000");
    for (int index = 0; index < 12; ++index) {
        packet.append(char(1));
        packet.append(char(index + 1));
        const float value = index == 0 ? 1001.0f : 1000.0f;
        quint32 bits;
        std::memcpy(&bits, &value, sizeof(bits));
        char bytes[4];
        qToLittleEndian<quint32>(bits, reinterpret_cast<uchar *>(bytes));
        packet.append(bytes, 4);
    }
    return packet;
}

void readResults(core::CalculationRepositoryPtr repository, std::atomic<bool> *stop,
                 std::atomic<bool> *invalid, std::atomic<int> *reads) {
    quint64 previous = 0;
    while (!stop->load()) {
        const auto result = repository->latest();
        if (!result) {
            std::this_thread::yield();
            continue;
        }
        if (result->revision < previous || result->deformedModel.size() != 31 ||
            result->displacementMap.size() != 31 || !result->sourceFrame)
            invalid->store(true);
        previous = result->revision;
        reads->fetch_add(1);
    }
}

class Readers {
public:
    explicit Readers(core::CalculationRepositoryPtr repository) {
        for (int index = 0; index < 3; ++index)
            threads.emplace_back(readResults, repository, &stop, &invalid, &reads);
    }
    ~Readers() {
        stop.store(true);
        for (auto &thread : threads)
            thread.join();
    }
    std::atomic<bool> stop{false}, invalid{false};
    std::atomic<int> reads{0};

private:
    std::vector<std::thread> threads;
};
} // namespace

class CalculationTests : public QObject {
    Q_OBJECT
    ParameterTestIsolation m_parameterIsolation;
private slots:
    void yzxWavelengthOrdering() {
        core::WavelengthFrame frame;
        for (int i = 29; i >= 0; --i) {
            core::WavelengthRecord record;
            record.channel = quint8(i / 6 * 2 + 1);
            record.sensor = quint8(i % 6 + 1);
            record.wavelength = 1550.f + i;
            frame.records.append(record);
        }
        frame.recordCount = 30;
        auto v = YzxFiveIFE::wavelengths(frame);
        QCOMPARE(v.size(), size_t(30));
        QCOMPARE(v.front(), 1550.);
        QCOMPARE(v.back(), 1579.);
        QVERIFY(YzxFiveIFE::directional(v, v) == Strain(30, 0.));
        frame.records[0] = frame.records[1];
        QVERIFY(YzxFiveIFE::wavelengths(frame).empty());
        QVERIFY(YzxFiveIFE::directional(v, Strain(30, 0.)).empty());
        QVERIFY(!YzxFiveIFE(QJsonObject()).isValid());
    }
    void yzxMeasuredScans() {
        if (!qEnvironmentVariableIsSet("YZX_MODEL_ROOT"))
            QSKIP("Run tools/yzx/prepare.py and set YZX_MODEL_ROOT");
        const QString base = qEnvironmentVariable("YZX_MODEL_ROOT") + "/data/Model/YZX5";
        QFile settings(base + ".json"), scans(base + ".replay.json");
        QVERIFY(settings.open(QIODevice::ReadOnly) && scans.open(QIODevice::ReadOnly));
        auto profile = QJsonDocument::fromJson(settings.readAll()).object();
        YzxFiveIFE solver(profile);
        QVERIFY(solver.isValid());
        Strain reference;
        for (auto v : profile["referenceNm"].toArray())
            reference.push_back(v.toDouble());
        auto frames = QJsonDocument::fromJson(scans.readAll()).array();
        QCOMPARE(frames.size(), 417);
        double minimum = 1e9, maximum = -1e9;
        for (auto scan : frames) {
            Strain wavelengths;
            for (auto v : scan.toArray())
                wavelengths.push_back(float(v.toDouble()));
            auto dofs = solver.calculateDofs(YzxFiveIFE::directional(wavelengths, reference));
            QCOMPARE(dofs.size(), size_t(46));
            for (int j = 0; j < 6; ++j) {
                QCOMPARE(dofs[j], 0.);
                QCOMPARE(dofs[30 + j], 0.);
            }
            minimum = std::min(minimum, dofs[13]);
            maximum = std::max(maximum, dofs[13]);
            for (auto marker : profile["markers"].toArray()) {
                auto p = marker.toArray();
                Point3D pos;
                pos.x = p[0].toDouble();
                pos.y = p[1].toDouble();
                pos.z = p[2].toDouble();
                for (double delta : solver.calculateDisplacement(pos, dofs))
                    QVERIFY(std::isfinite(delta));
            }
        }
        QVERIFY(maximum - minimum > 1);
        qInfo() << "YZX measured frames and node 3 UY range (mm)" << frames.size() << minimum
                << maximum;
    }
    void yzxMatlab() {
        if (!qEnvironmentVariableIsSet("YZX_REFERENCE"))
            QSKIP("Set YZX_REFERENCE to the private MATLAB export");
        QFile input(qEnvironmentVariable("YZX_REFERENCE"));
        QVERIFY(input.open(QIODevice::ReadOnly));
        const auto cases = QJsonDocument::fromJson(input.readAll()).object()["cases"].toObject();
        for (const QString &name : {QStringLiteral("exp1"), QStringLiteral("five")}) {
            const auto g = cases[name].toObject();
            YzxFiveIFE solver(g);
            QVERIFY(solver.isValid());
            Strain eps;
            auto flatten = [](QJsonArray rows) {
                Strain out;
                for (auto row : rows)
                    for (auto entry : row.toArray())
                        out.push_back(entry.toDouble());
                return out;
            };
            eps = flatten(g["measurements"].toArray());
            auto expected = flatten(g["nodes"].toArray());
            const auto mid = flatten(g["mid"].toArray());
            expected.insert(expected.end(), mid.begin(), mid.end());
            auto d = solver.calculateDofs(eps);
            QCOMPARE(d.size(), size_t(46));
            QCOMPARE(expected.size(), d.size());
            double maxD = 0., maxLocal = 0.;
            for (size_t j = 0; j < d.size(); ++j)
                maxD = std::max(maxD, std::abs(d[j] - expected[j]));
            for (int i = 0; i < 5; ++i) {
                auto checks = flatten(g["check"].toArray().at(i).toArray());
                QCOMPARE(checks.size(), size_t(30));
                for (int j = 0; j < 5; ++j) {
                    auto v = solver.sampleLocal(i, 225. * j, d);
                    for (int k = 0; k < 6; ++k)
                        maxLocal = std::max(maxLocal, std::abs(v[k] - checks[6 * j + k]));
                }
            }
            qInfo() << name << "max DOF / local sample absolute differences (mm,rad)" << maxD
                    << maxLocal;
            QVERIFY(maxD < 1e-7 && maxLocal < 1e-7);
            // Mirror across the A-B symmetry plane in XZ to match calculateDisplacement.
            constexpr double root = 0.86602540378443864676;
            const double px = 449.445, pz = -897.927;
            Point3D p;
            p.x = 0.5 * px + root * pz;
            p.z = root * px - 0.5 * pz;
            const auto u = solver.calculateDisplacement(p, d);
            const double ux = (0.5 * u[0] + root * u[2]) * 1000.;
            const double uy = u[1] * 1000.;
            const double uz = (root * u[0] - 0.5 * u[2]) * 1000.;
            QVERIFY(std::abs(ux - expected[6]) < 1e-7);
            QVERIFY(std::abs(uy - expected[7]) < 1e-7);
            QVERIFY(std::abs(uz - expected[8]) < 1e-7);
            QVERIFY(solver.calculateDofs(Strain(30)) == NodeDofs(46));
            eps[4] = std::numeric_limits<double>::quiet_NaN();
            QVERIFY(solver.calculateDofs(eps).empty());
            QVERIFY(solver.calculateDofs(Strain(29)).empty());
        }
    }
    void init() {
        m_parameterIsolation.reset();
    }

    void calibrationFormulaAndSelection();
    void calibrationRejectsInvalidInputs();
    void channelOffsetsReachWorkerAndRejectInvalidUpdates();
    void opaqueAlgorithmData();
    void workerTraversesWholeModel();
    void failuresPreservePreviousResult();
    void defaultHyyPipeline();
    void wing3FbgCantileverReconstruction();
    void imuSplineDisplacement();
    void imuSplineSteepNormalAndFairing();
    void imuMountingOrderAppliesToBothModesAndPersists();
    void imuSurfaceFitsSteepNormals();
    void imuControlPublishesDisplacementsAndKeepsBaselineOnFailure();
    void imuControlPublishesDirectSurfaceWithoutReference();
    void imuScriptParityRelativeAndAbsoluteNormals();
    void externalPointsEvaluatedInDisplacementAndSurfaceModes();
    void udpToResultWithoutMainDispatch();
    void concurrentReadersAndShutdown();
};

void CalculationTests::imuSplineDisplacement() {
    auto multiplyQuat = [](const std::array<double, 4> &a, const std::array<double, 4> &b) {
        return std::array<double, 4>{{a[0] * b[0] - a[1] * b[1] - a[2] * b[2] - a[3] * b[3],
                                      a[0] * b[1] + a[1] * b[0] + a[2] * b[3] - a[3] * b[2],
                                      a[0] * b[2] - a[1] * b[3] + a[2] * b[0] + a[3] * b[1],
                                      a[0] * b[3] + a[1] * b[2] - a[2] * b[1] + a[3] * b[0]}};
    };
    auto eulerQuatDeg = [](double rollDeg, double pitchDeg, double yawDeg) {
        constexpr double DegToHalfRad = 3.14159265358979323846 / 360.0;
        const double rx = rollDeg * DegToHalfRad;
        const double ry = pitchDeg * DegToHalfRad;
        const double rz = yawDeg * DegToHalfRad;
        const double cx = std::cos(rx), sx = std::sin(rx);
        const double cy = std::cos(ry), sy = std::sin(ry);
        const double cz = std::cos(rz), sz = std::sin(rz);
        return std::array<double, 4>{{cx * cy * cz + sx * sy * sz,
                                      sx * cy * cz - cx * sy * sz,
                                      cx * sy * cz + sx * cy * sz,
                                      cx * cy * sz - sx * sy * cz}};
    };

    // Each IMU has an arbitrary 3D mounting offset / heading in the unloaded reference frame;
    // the target frame composes R_cur = R_ref * R_deform so R_ref^T * R_cur = R_deform.
    const QuadraticHeight deform{-0.15, 0.25, 0.30, -0.20, 0.12};
    const auto deformFrame = imuSurface(deform);
    const std::array<std::array<double, 3>, core::ImuCount> mountingOffsetsDeg{{
        {{2.5, -1.8, -74.56}}, {{-3.2, 4.1, -12.46}}, {{1.4, -2.7, -2.10}}, {{-4.0, 3.5, 64.38}},
        {{3.1, 2.2, -17.22}}, {{-1.9, -3.4, -18.36}}, {{2.8, 1.5, -11.75}}, {{-2.3, -4.2, -166.35}}
    }};
    core::ImuFrame baseline;
    core::ImuFrame target;
    for (int i = 0; i < core::ImuCount; ++i) {
        const auto qRef = eulerQuatDeg(mountingOffsetsDeg[i][0], mountingOffsetsDeg[i][1],
                                       mountingOffsetsDeg[i][2]);
        baseline.samples[i].address = quint8(core::ImuFirstAddress + i);
        baseline.samples[i].quaternionWxyz = qRef;
        target.samples[i].address = quint8(core::ImuFirstAddress + i);
        target.samples[i].quaternionWxyz = multiplyQuat(qRef, deformFrame.samples[i].quaternionWxyz);
    }

    Strain packed;
    for (auto &sample : target.samples) {
        for (double &q : sample.quaternionWxyz)
            q *= -2.0; // Same orientation, with a different sign and norm.
        packed.insert(packed.end(), sample.quaternionWxyz.begin(), sample.quaternionWxyz.end());
    }
    std::reverse(target.samples.begin(), target.samples.end());

    ImuBSplineIFE imu;
    IFrameIFE &algorithm = imu;
    QVERIFY(algorithm.calculateDofs(packed).empty());
    QVERIFY(imu.setReferenceFrame(baseline));
    const auto dofs = algorithm.calculateDofs(packed);
    QCOMPARE(dofs.size(), size_t(12));
    QVERIFY(imu.calculateFrameDofs(target) == dofs);
    for (double x : {0.0, 0.273, 0.4, 0.617, 0.8}) {
        for (double y : {0.0, 0.134, 0.4}) {
            Point3D point;
            point.x = 50.0 + x * 1000.0;
            point.y = 110.0 + y * 1000.0;
            point.z = 79.0;
            const auto delta = algorithm.calculateDisplacement(point, dofs);
            QCOMPARE(delta[0], 0.0);
            QCOMPARE(delta[1], 0.0);
            QVERIFY(std::abs(delta[2] - deform.at(x, y)) < 1e-9);
        }
    }

    auto invalid = baseline;
    invalid.samples[0] = invalid.samples[1];
    QVERIFY(!imu.setReferenceFrame(invalid));
    const auto zeroDofs = imu.calculateFrameDofs(baseline);
    QCOMPARE(zeroDofs.size(), size_t(12));
    for (double value : zeroDofs)
        QVERIFY(std::abs(value) < 1e-12);
    invalid = baseline;
    invalid.samples[0].quaternionWxyz = {{0, 0, 0, 0}};
    QVERIFY(imu.calculateFrameDofs(invalid).empty());
    Point3D outside;
    outside.x = 49.0;
    outside.y = 110.0;
    QVERIFY(std::isnan(algorithm.calculateDisplacement(outside, dofs)[2]));
}

void CalculationTests::imuSplineSteepNormalAndFairing() {
    const auto flat = imuSurface({0, 0, 0, 0, 0});
    const QuadraticHeight steep{1.5, 0, 4.0, 7.0, 0};
    Point3D point;
    point.x = 700.0;
    point.y = 400.0;

    ImuBSplineIFE::Settings exactSettings;
    exactSettings.lambda = 0.0;
    ImuBSplineIFE imu(exactSettings);
    QVERIFY(imu.setReferenceFrame(flat));
    // Only the last sensor has nz below 0.10. The remaining slopes and the
    // reduced equation still identify the same noiseless quadratic surface.
    const auto steepDofs = imu.calculateFrameDofs(imuSurface(steep));
    QVERIFY(std::abs(imu.calculateDisplacement(point, steepDofs)[2] - steep.at(0.65, 0.29)) < 1e-8);
    QVERIFY(imu.calculateFrameDofs(imuSurface({20.0, 20.0, 0, 0, 0})).empty());

    ImuBSplineIFE::Settings settings;
    settings.lambda = 0.25;
    settings.weights[0] = 0.0;
    ImuBSplineIFE smoothed(settings);
    QVERIFY(smoothed.setReferenceFrame(flat));
    const QuadraticHeight plane{0.25, -0.12, 0, 0, 0};
    auto target = imuSurface(plane);
    target.samples[0].quaternionWxyz = {{0, 0, 0, 0}};
    const auto planeDofs = smoothed.calculateFrameDofs(target);
    QVERIFY(std::abs(smoothed.calculateDisplacement(point, planeDofs)[2] - plane.at(0.65, 0.29)) < 1e-12);
}

void CalculationTests::imuMountingOrderAppliesToBothModesAndPersists() {
    ImuMountingOrder order;
    order.sensorAddresses = {{0x57, 0x51, 0x54, 0x53, 0x52, 0x55, 0x56, 0x50}};
    const QuadraticHeight reference{0.06, -0.05, 0.15, 0.1, 0.08};
    const QuadraticHeight current{-0.08, 0.04, 0.35, 0.2, 0.02};
    const auto mountedFrame = [&order](const QuadraticHeight &height, quint64 revision) {
        auto imu = imuSurface(height);
        for (int position = 0; position < core::ImuCount; ++position)
            imu.samples[position].address = quint8(order.sensorAddresses[position]);
        std::reverse(imu.samples.begin(), imu.samples.end());
        return imuSnapshot(imu, revision);
    };
    const auto baseline = mountedFrame(reference, 2);
    const auto target = mountedFrame(current, 3);
    const core::ModelData mesh{{7, {250.0, 310.0, 20.0}}, {12, {670.0, 420.0, -7.0}}};

    {
        CalculationControl control;
        QSignalSpy configured(&control, &CalculationControl::configurationAccepted);
        QSignalSpy orders(&control, &CalculationControl::imuMountingOrderAccepted);
        QSignalSpy results(&control, &CalculationControl::resultReady);
        QSignalSpy errors(&control, &CalculationControl::errorOccurred);
        control.setModel(mesh);
        const auto initial = imuSnapshot(imuSurface(reference), 1);
        control.setImuReference(initial);
        control.submitFrame(initial);
        QTRY_COMPARE(results.size(), 1);
        const auto previousResult = control.dataModel()->latest();

        auto invalid = order;
        invalid.sensorAddresses[0] = invalid.sensorAddresses[1];
        control.setImuMountingOrder(invalid);
        invalid.sensorAddresses[0] = 0x58;
        control.setImuMountingOrder(invalid);
        QTRY_COMPARE(errors.size(), 2);
        QCOMPARE(qvariant_cast<CalculationError>(errors.last().first()).operation,
                 QStringLiteral("imuMountingOrder"));
        QVERIFY(control.dataModel()->latest() == previousResult);
        QCOMPARE(orders.size(), 0);

        control.setImuMountingOrder(order);
        QTRY_COMPARE(orders.size(), 1);
        QVERIFY(orders.last()[1].toBool());
        QVERIFY(orders.last()[0].toULongLong() > previousResult->configurationRevision);
        QVERIFY(!control.dataModel()->latest());
        control.submitFrame(target);
        QTRY_COMPARE(errors.size(), 3);
        QCOMPARE(results.size(), 1);

        control.setImuReference(baseline);
        QTRY_COMPARE(configured.size(), 2);
        control.setImuMountingOrder(order);
        QTRY_COMPARE(orders.size(), 2);
        QVERIFY(!orders.last()[1].toBool());
        control.submitFrame(target);
        QTRY_COMPARE(results.size(), 2);
        const auto displacement = control.dataModel()->latest();
        QVERIFY(displacement->sourceFrame == target);
        ImuBSplineIFE::Settings expectedSettings;
        expectedSettings.mountingOrder = order;
        ImuBSplineIFE expectedIfe(expectedSettings);
        QVERIFY(expectedIfe.setReferenceFrame(*std::static_pointer_cast<const core::ImuFrame>(baseline->data)));
        const auto expectedDofs = expectedIfe.calculateFrameDofs(*std::static_pointer_cast<const core::ImuFrame>(target->data));
        QVERIFY(std::abs(displacement->displacementMap[7][2] -
                         1000.0 * expectedIfe.calculateDisplacement({250.0, 310.0, 20.0}, expectedDofs)[2]) < 1e-9);
        QVERIFY(std::abs(displacement->displacementMap[12][2] -
                         1000.0 * expectedIfe.calculateDisplacement({670.0, 420.0, -7.0}, expectedDofs)[2]) < 1e-9);

        control.selectReconstructionMethod(ReconstructionMethod::ImuBSplineSurface);
        control.submitFrame(target);
        QTRY_COMPARE(results.size(), 3);
        const auto surface = control.dataModel()->latest();
        QVERIFY(surface->sourceFrame == target);
        ImuBSplineSurface::ControlHeights expectedSurface{};
        QVERIFY(ImuBSplineSurface::fit(*std::static_pointer_cast<const core::ImuFrame>(target->data),
                                       expectedSurface, order));
        QVERIFY(std::abs(surface->deformedModel[12][2] -
                         ImuBSplineSurface::heightMm(670.0, 420.0, expectedSurface)) < 1e-9);
    }

    CalculationControl restarted;
    QSignalSpy results(&restarted, &CalculationControl::resultReady);
    restarted.setModel(mesh);
    restarted.selectReconstructionMethod(ReconstructionMethod::ImuBSplineSurface);
    restarted.submitFrame(target);
    QTRY_COMPARE(results.size(), 1);
    const auto result = restarted.dataModel()->latest();
    ImuBSplineSurface::ControlHeights expectedSurface{};
    QVERIFY(ImuBSplineSurface::fit(*std::static_pointer_cast<const core::ImuFrame>(target->data),
                                   expectedSurface, order));
    QVERIFY(std::abs(result->deformedModel[7][2] -
                     ImuBSplineSurface::heightMm(250.0, 310.0, expectedSurface)) < 1e-9);
}

void CalculationTests::imuSurfaceFitsSteepNormals() {
    const QuadraticHeight shape{1.5, 0, 4.0, 7.0, 0};
    auto frame = imuSurface(shape);
    std::reverse(frame.samples.begin(), frame.samples.end());
    ImuBSplineSurface::ControlHeights heights{};
    QVERIFY(ImuBSplineSurface::fit(frame, heights, {}, 0.0));
    QVERIFY(std::abs(ImuBSplineSurface::heightMm(50.0, 110.0, heights)) < 1e-9);
    QVERIFY(std::abs(ImuBSplineSurface::heightMm(700.0, 400.0, heights) -
                     1000.0 * shape.at(0.65, 0.29)) < 1e-6);
    const auto validHeights = heights;
    frame.samples[0] = frame.samples[1];
    QVERIFY(!ImuBSplineSurface::fit(frame, heights));
    QVERIFY(!ImuBSplineSurface::fit(imuSurface({20.0, 20.0, 0, 0, 0}), heights));
    QVERIFY(heights == validHeights);
}

void CalculationTests::imuControlPublishesDisplacementsAndKeepsBaselineOnFailure() {
    CalculationControl control;
    QSignalSpy configured(&control, &CalculationControl::configurationAccepted);
    QSignalSpy results(&control, &CalculationControl::resultReady);
    QSignalSpy errors(&control, &CalculationControl::errorOccurred);
    QSignalSpy calibrated(&control, &CalculationControl::calibratedReady);

    core::ModelData mesh;
    mesh.insert(7, {250.0, 310.0, 20.0});
    mesh.insert(12, {450.0, 110.0, 40.0});
    const auto baseline = imuSnapshot(imuSurface({0.0, 0, 0, 0, 0}), 1);
    const auto target = imuSnapshot(imuSurface({0.12, -0.04, 0, 0, 0}), 2);
    control.setModel(mesh);
    control.setImuReference(baseline);
    control.submitFrame(target);
    QTRY_COMPARE(results.size(), 1);
    QCOMPARE(configured.size(), 1);
    auto published = control.dataModel()->latest();
    QVERIFY(published->sourceFrame == target);
    QCOMPARE(published->algorithmId, QStringLiteral("IMU.BSpline"));
    QCOMPARE(published->displacementMap[7][0], 0.0);
    QCOMPARE(published->displacementMap[7][1], 0.0);
    QVERIFY(std::abs(published->displacementMap[7][2] - 16.0) < 1e-9);
    QVERIFY(std::abs(published->deformedModel[7][2] - 36.0) < 1e-9);
    QCOMPARE(calibrated.size(), 0);

    const auto invalid = imuSnapshot(core::ImuFrame{}, 3);
    control.setImuReference(invalid);
    control.submitFrame(invalid);
    QTRY_COMPARE(errors.size(), 2);
    QVERIFY(control.dataModel()->latest() == published);
    control.submitFrame(baseline);
    QTRY_COMPARE(results.size(), 2);
    QVERIFY(std::abs(control.dataModel()->latest()->displacementMap[7][2]) < 1e-12);

    control.setConfiguration(settings());
    control.submitFrame(frame());
    QTRY_COMPARE(results.size(), 3);
    QCOMPARE(configured.size(), 2);
    QCOMPARE(control.dataModel()->latest()->algorithmId, QStringLiteral("HYY.IFE"));
}

void CalculationTests::imuControlPublishesDirectSurfaceWithoutReference() {
    CalculationControl control;
    QSignalSpy results(&control, &CalculationControl::resultReady);
    QSignalSpy errors(&control, &CalculationControl::errorOccurred);
    const core::ModelData mesh{{7, {50.0, 110.0, 37.0}}, {42, {250.0, 310.0, -12.0}}};
    const QuadraticHeight shape{0.1, -0.04, 0.2, 0.1, 0.05};
    const auto target = imuSnapshot(imuSurface(shape), 1);
    control.setModel(mesh);
    const auto revision = control.selectReconstructionMethod(ReconstructionMethod::ImuBSplineSurface);
    control.submitFrame(target);
    QTRY_COMPARE(results.size(), 1);
    auto published = control.dataModel()->latest();
    QVERIFY(published->sourceFrame == target);
    QCOMPARE(published->configurationRevision, revision);
    QCOMPARE(published->algorithmId, QStringLiteral("IMU.BSpline.Surface"));
    QCOMPARE(published->geometrySource, core::GeometrySource::SurfacePositions);
    QVERIFY(published->displacementMap.isEmpty());
    QVERIFY(std::abs(published->deformedModel[7][2]) < 1e-9);
    const auto point = published->deformedModel[42];
    QCOMPARE(point[0], 250.0);
    QCOMPARE(point[1], 310.0);
    ImuBSplineSurface::ControlHeights expectedDirect{};
    QVERIFY(ImuBSplineSurface::fit(*std::static_pointer_cast<const core::ImuFrame>(target->data),
                                   expectedDirect));
    QVERIFY(std::abs(point[2] - ImuBSplineSurface::heightMm(250.0, 310.0, expectedDirect)) < 1e-9);

    auto invalidMesh = mesh;
    invalidMesh[42][0] = 851.0;
    control.setModel(invalidMesh);
    control.submitFrame(target);
    QTRY_COMPARE(errors.size(), 1);
    QCOMPARE(control.dataModel()->latest(), published);

    control.setModel(mesh);
    control.setImuReference(target);
    control.submitFrame(target);
    QTRY_COMPARE(results.size(), 2);
    published = control.dataModel()->latest();
    QCOMPARE(published->geometrySource, core::GeometrySource::Displacement);
    QVERIFY(std::abs(published->displacementMap[42][2]) < 1e-12);
    QVERIFY(std::abs(published->deformedModel[42][2] - (-12.0)) < 1e-12);

    control.selectReconstructionMethod(ReconstructionMethod::ImuBSplineSurface);
    control.submitFrame(target);
    QTRY_COMPARE(results.size(), 3);
    QCOMPARE(control.dataModel()->latest()->deformedModel[42], point);
}

void CalculationTests::imuScriptParityRelativeAndAbsoluteNormals() {
    auto frameFromEuler = [](const std::array<std::array<double, 3>, core::ImuCount> &rpyDeg) {
        core::ImuFrame frame;
        constexpr double DegToHalfRad = 3.14159265358979323846 / 360.0;
        for (int i = 0; i < core::ImuCount; ++i) {
            const double rx = rpyDeg[i][0] * DegToHalfRad;
            const double ry = rpyDeg[i][1] * DegToHalfRad;
            const double rz = rpyDeg[i][2] * DegToHalfRad;
            const double cx = std::cos(rx), sx = std::sin(rx);
            const double cy = std::cos(ry), sy = std::sin(ry);
            const double cz = std::cos(rz), sz = std::sin(rz);
            frame.samples[i].address = quint8(core::ImuFirstAddress + i);
            frame.samples[i].quaternionWxyz = {{cx * cy * cz + sx * sy * sz,
                                                sx * cy * cz - cx * sy * sz,
                                                cx * sy * cz + sx * cy * sz,
                                                cx * cy * sz - sx * sy * cz}};
        }
        return frame;
    };

    // 1. Absolute mode (ImuBSplineSurface) strictly matches MATLAB absoluteNormal(..., "bodyToWorld"):
    // n = R * [0; 0; 1]. For uniform pitch = 15 deg and yaw = 90 deg, R = Rz(90) * Ry(15) maps
    // body +z = [0, 0, 1] to world [0, sin(15), cos(15)], giving dz/dx = 0 and dz/dy = -tan(15).
    const std::array<std::array<double, 3>, core::ImuCount> yawedPlaneDeg{{
        {{0.0, 15.0, 90.0}}, {{0.0, 15.0, 90.0}}, {{0.0, 15.0, 90.0}}, {{0.0, 15.0, 90.0}},
        {{0.0, 15.0, 90.0}}, {{0.0, 15.0, 90.0}}, {{0.0, 15.0, 90.0}}, {{0.0, 15.0, 90.0}}
    }};
    ImuBSplineSurface::ControlHeights hAbs{};
    QVERIFY(ImuBSplineSurface::fit(frameFromEuler(yawedPlaneDeg), hAbs));
    const double tan15 = std::tan(15.0 * 3.14159265358979323846 / 180.0);
    QVERIFY(std::abs(ImuBSplineSurface::heightMm(450.0, 110.0, hAbs)) < 1e-9);
    QVERIFY(std::abs(ImuBSplineSurface::heightMm(50.0, 310.0, hAbs) - (-200.0 * tan15)) < 1e-9);

    // 2. Relative mode (ImuBSplineIFE) strictly matches MATLAB relativeNormal(qRef, qCur, "bodyToWorld"):
    // R_rel = R0^T * R1 cancels arbitrary per-sensor Yaws (including IMU-4 +64.38 deg, IMU-8 -166.35 deg)
    // so relative heights match the zero-Yaw absolute paper B-spline to machine precision.
    const std::array<std::array<double, 3>, core::ImuCount> flatWithYaw{{
        {{0.0, 0.0, -74.56}}, {{0.0, 0.0, -12.46}}, {{0.0, 0.0, -2.10}}, {{0.0, 0.0, 64.38}},
        {{0.0, 0.0, -17.22}}, {{0.0, 0.0, -18.36}}, {{0.0, 0.0, -11.75}}, {{0.0, 0.0, -166.35}}
    }};
    const std::array<std::array<double, 3>, core::ImuCount> archWithYaw{{
        {{-0.48, -0.18, -74.56}}, {{-2.00, -22.73, -12.46}}, {{-2.10, 26.77, -2.10}}, {{0.04, 2.53, 64.38}},
        {{-0.26, -0.82, -17.22}}, {{-0.63, -21.21, -18.36}}, {{-1.75, 25.22, -11.75}}, {{-0.10, -0.64, -166.35}}
    }};
    auto archZeroYaw = archWithYaw;
    for (auto &angles : archZeroYaw)
        angles[2] = 0.0;

    ImuBSplineIFE ife;
    QVERIFY(ife.setReferenceFrame(frameFromEuler(flatWithYaw)));
    const auto relArchDofs = ife.calculateFrameDofs(frameFromEuler(archWithYaw));
    QCOMPARE(relArchDofs.size(), size_t(12));
    ImuBSplineSurface::ControlHeights absZeroArch{};
    QVERIFY(ImuBSplineSurface::fit(frameFromEuler(archZeroYaw), absZeroArch));
    for (double xm : {50.0, 150.0, 350.0, 450.0, 550.0, 750.0, 850.0}) {
        for (double ym : {110.0, 210.0, 410.0, 510.0}) {
            const double relZmm = 1000.0 * ife.calculateDisplacement({xm, ym, 0.0}, relArchDofs)[2];
            const double absZmm = ImuBSplineSurface::heightMm(xm, ym, absZeroArch);
            QVERIFY(std::abs(relZmm - absZmm) < 1e-9);
        }
    }

    // 3. Left-side upward bend (IMU-4 & IMU-8 pitched -15 deg with large/opposite Yaws):
    // R0^T * R1 eliminates the Yaws and lifts the left side smoothly upward.
    auto leftLift = flatWithYaw;
    leftLift[3][1] = -15.0; // IMU-4
    leftLift[7][1] = -15.0; // IMU-8
    const auto liftDofs = ife.calculateFrameDofs(frameFromEuler(leftLift));
    QVERIFY(!liftDofs.empty());
    const double liftImu1 = 1000.0 * ife.calculateDisplacement({150.0, 210.0, 0.0}, liftDofs)[2];
    const double liftImu4 = 1000.0 * ife.calculateDisplacement({750.0, 210.0, 0.0}, liftDofs)[2];
    const double liftImu8 = 1000.0 * ife.calculateDisplacement({750.0, 410.0, 0.0}, liftDofs)[2];
    const double liftLeftEdge = 1000.0 * ife.calculateDisplacement({850.0, 410.0, 0.0}, liftDofs)[2];
    QVERIFY(liftImu4 > liftImu1 + 20.0);
    QVERIFY(liftImu8 > liftImu1 + 20.0);
    QVERIFY(liftLeftEdge > liftImu8 + 20.0);

    // 4. Fairing parity between ImuBSplineIFE and ImuBSplineSurface for lambda > 0.
    ImuBSplineIFE::Settings fairSettings;
    fairSettings.lambda = 0.25;
    ImuBSplineIFE fairIfe(fairSettings);
    QVERIFY(fairIfe.setReferenceFrame(frameFromEuler(flatWithYaw)));
    const auto fairRelDofs = fairIfe.calculateFrameDofs(frameFromEuler(archWithYaw));
    ImuBSplineSurface::ControlHeights fairAbs{};
    QVERIFY(ImuBSplineSurface::fit(frameFromEuler(archZeroYaw), fairAbs, {}, 0.25));
    for (int i = 0; i < 12; ++i)
        QVERIFY(std::abs(1000.0 * fairRelDofs[size_t(i)] - fairAbs[size_t(i)]) < 1e-9);
}

void CalculationTests::externalPointsEvaluatedInDisplacementAndSurfaceModes() {
    CalculationControl control;
    QSignalSpy results(&control, &CalculationControl::resultReady);
    QSignalSpy errors(&control, &CalculationControl::errorOccurred);
    const core::ModelData mesh{{7, {50.0, 110.0, 0.0}}, {42, {250.0, 310.0, 0.0}}};
    const core::PointMap external{{5000, {150.0, 210.0, 5.0}}, {5001, {2000.0, 3000.0, 0.0}}};
    const QuadraticHeight baselineShape{0.0, 0.0, 0.0, 0.0, 0.0};
    const QuadraticHeight currentShape{0.1, -0.04, 0.2, 0.1, 0.05};
    const auto baseline = imuSnapshot(imuSurface(baselineShape), 1);
    const auto target = imuSnapshot(imuSurface(currentShape), 2);

    control.setModel(mesh);
    control.setExternalPoints(external);

    // 1. Direct surface mode evaluates in-domain external point and skips out-of-domain point.
    control.selectReconstructionMethod(ReconstructionMethod::ImuBSplineSurface);
    control.submitFrame(target);
    QTRY_COMPARE(results.size(), 1);
    auto published = control.dataModel()->latest();
    QCOMPARE(published->deformedModel.size(), mesh.size());
    QVERIFY(published->externalDisplacementMap.isEmpty());
    QVERIFY(published->externalDeformedModel.contains(5000));
    QVERIFY(!published->externalDeformedModel.contains(5001));
    const double expectedSurfaceZ = ImuBSplineSurface::heightMm(
        150.0, 210.0, [&] {
            ImuBSplineSurface::ControlHeights h{};
            ImuBSplineSurface::fit(*std::static_pointer_cast<const core::ImuFrame>(target->data), h);
            return h;
        }());
    QCOMPARE(published->externalDeformedModel[5000][0], 150.0);
    QCOMPARE(published->externalDeformedModel[5000][1], 210.0);
    QVERIFY(std::abs(published->externalDeformedModel[5000][2] - expectedSurfaceZ) < 1e-9);

    // 2. Relative displacement mode evaluates external displacement + deformed coordinates.
    control.setImuReference(baseline);
    control.submitFrame(target);
    QTRY_COMPARE(results.size(), 2);
    published = control.dataModel()->latest();
    QCOMPARE(published->displacementMap.size(), mesh.size());
    QVERIFY(published->externalDisplacementMap.contains(5000));
    QVERIFY(published->externalDeformedModel.contains(5000));
    QVERIFY(!published->externalDisplacementMap.contains(5001));
    QCOMPARE(published->externalDisplacementMap[5000][0], 0.0);
    QCOMPARE(published->externalDisplacementMap[5000][1], 0.0);
    QVERIFY(std::abs(published->externalDisplacementMap[5000][2] - expectedSurfaceZ) < 1e-9);
    QVERIFY(std::abs(published->externalDeformedModel[5000][2] - (5.0 + expectedSurfaceZ)) < 1e-9);
    QCOMPARE(errors.size(), 0);
}

void CalculationTests::calibrationFormulaAndSelection() {
    QObject owner;
    auto *calibration = new StrainCalibration(&owner);
    QCOMPARE(calibration->parent(), &owner);
    CalibrationStrainData parameters;
    parameters.originalWavelength = {1000.0, 2000.0, 3000.0};
    parameters.calibrationFactor = 2.0;
    parameters.A = 4.0;
    parameters.B = 3.0;
    CalibrationChannelData channels;
    channels.channelIndices = {2, 0};
    channels.calibrationFactors = {2.0, 3.0};
    calibration->setCalibrationStrainData(parameters);
    calibration->setCalibrationChannelData(channels);
    QVERIFY(calibration->checkPara());
    const auto strains = calibration->applyCalibration({1002, 2004, 3006});
    QVERIFY(strains == Strain({1006, 5, 1509}));
    QVERIFY(calibration->rearrangeCalibration(strains) == Strain({1509, 1006}));
    channels.calibrationOffsets = {1.5, -0.25};
    calibration->setCalibrationChannelData(channels);
    QVERIFY(calibration->checkPara());
    QVERIFY(calibration->getCalibrationChannelData().calibrationOffsets == Strain({1.5, -0.25}));
    const auto offsetStrains = calibration->applyCalibration({1002, 2004, 3006});
    QVERIFY(offsetStrains == Strain({1005.875, 5, 1509.75}));
    QVERIFY(calibration->rearrangeCalibration(offsetStrains) == Strain({1509.75, 1005.875}));
    channels.calibrationOffsets = {0, 0};
    calibration->setCalibrationChannelData(channels);
    QVERIFY(calibration->rearrangeCalibration(strains) == Strain({1509, 1006}));
    calibration->initializeCalibration();
    QVERIFY(!calibration->checkPara());
    QCOMPARE(calibration->getCalibrationStrainData().calibrationFactor, 0.00075);
    QCOMPARE(calibration->getCalibrationStrainData().A, 0.0);
    QVERIFY(calibration->getCalibrationChannelData().calibrationOffsets.empty());
}

void CalculationTests::calibrationRejectsInvalidInputs() {
    StrainCalibration calibration;
    QSignalSpy errors(&calibration, &StrainCalibration::errorOccurred);
    QVERIFY(!calibration.checkPara());
    auto config = settings();
    calibration.setCalibrationStrainData(config.strainCalibration);
    calibration.setCalibrationChannelData(config.channelCalibration);
    QVERIFY(calibration.applyCalibration({1001}).empty());
    QVERIFY(calibration.rearrangeCalibration({1}).empty());
    Wavelength values(12, 1000);
    values[0] = std::numeric_limits<double>::quiet_NaN();
    QVERIFY(calibration.applyCalibration(values).empty());
    values[0] = std::numeric_limits<double>::infinity();
    QVERIFY(calibration.applyCalibration(values).empty());
    for (int index : {-1, 12}) {
        auto bad = config.channelCalibration;
        bad.channelIndices[0] = index;
        calibration.setCalibrationChannelData(bad);
        QVERIFY(!calibration.checkPara());
    }
    auto mismatched = config.channelCalibration;
    mismatched.calibrationOffsets = {0.5};
    calibration.setCalibrationChannelData(mismatched);
    QVERIFY(!calibration.checkPara());
    QVERIFY(calibration.rearrangeCalibration(Strain(12, 1.0)).empty());
    for (double offset :
         {std::numeric_limits<double>::infinity(), -std::numeric_limits<double>::infinity(),
          std::numeric_limits<double>::quiet_NaN()}) {
        auto invalid = config.channelCalibration;
        invalid.calibrationOffsets.assign(12, 0.0);
        invalid.calibrationOffsets[0] = offset;
        calibration.setCalibrationChannelData(invalid);
        QVERIFY(!calibration.checkPara());
    }
    auto overflow = config.channelCalibration;
    overflow.calibrationOffsets.assign(12, 0.0);
    overflow.calibrationOffsets[0] = std::numeric_limits<double>::max();
    calibration.setCalibrationChannelData(overflow);
    QVERIFY(calibration.checkPara());
    Wavelength large(12, 1000.0);
    large[0] = std::numeric_limits<double>::max();
    QVERIFY(calibration.applyCalibration(large).empty());
    QVERIFY(calibration.lastError().contains("invalid wavelength"));
    calibration.setCalibrationChannelData(config.channelCalibration);
    for (double value :
         {0.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()}) {
        auto bad = config.strainCalibration;
        bad.A = value;
        calibration.setCalibrationStrainData(bad);
        QVERIFY(!calibration.checkPara());
    }
    auto bad = config.strainCalibration;
    bad.originalWavelength[0] = -1;
    calibration.setCalibrationStrainData(bad);
    QVERIFY(!calibration.checkPara());
    QVERIFY(!errors.isEmpty());
}

void CalculationTests::channelOffsetsReachWorkerAndRejectInvalidUpdates() {
    Trace trace;
    CalculationControl control(core::FrameRepositoryPtr(), nullptr,
                               std::bind(translationFactory, &trace));
    QSignalSpy configured(&control, &CalculationControl::configurationAccepted);
    QSignalSpy hardware(&control, &CalculationControl::calibratedReady);
    QSignalSpy results(&control, &CalculationControl::resultReady);
    QSignalSpy errors(&control, &CalculationControl::errorOccurred);
    auto configuration = settings();
    configuration.channelCalibration.channelIndices = {0, 2, 1};
    configuration.channelCalibration.calibrationFactors = {1, 1, 1};
    configuration.channelCalibration.calibrationOffsets = {-0.5, 0.25, 0.0};
    control.setConfiguration(configuration);
    control.setModel(model());
    QTRY_COMPARE(configured.count(), 1);
    control.submitFrame(frame());
    QTRY_COMPARE(results.count(), 1);
    QCOMPARE(hardware.count(), 1);
    const auto calibrated = qvariant_cast<core::CalibratedDataPtr>(hardware[0][0]);
    QVERIFY(calibrated);
    QCOMPARE(calibrated->calibratedWavelengths[0], 1000.5);
    QCOMPARE(calibrated->calibratedStrains[0], 0.5);
    QVERIFY(calibrated->selectedStrains == QVector<double>({0.5, 0.25, 0.0}));
    QVERIFY(control.dataModel()->latest()->strains == calibrated->selectedStrains);
    QCOMPARE(control.dataModel()->latest()->nodeDofs[0], 0.5);
    QCOMPARE(control.dataModel()->latest()->displacementMap.value(0)[0], 0.5);

    configuration.channelCalibration.calibrationOffsets = {0.0};
    control.setConfiguration(configuration);
    QTRY_COMPARE(errors.count(), 1);
    const auto error = qvariant_cast<CalculationError>(errors[0][0]);
    QCOMPARE(error.operation, QString("configuration"));
    QVERIFY(error.message.contains("offsets"));
    QCOMPARE(configured.count(), 1);
    control.submitFrame(frame(1001.0f, 2));
    QTRY_COMPARE(results.count(), 2);
    QCOMPARE(control.dataModel()->latest()->configurationRevision, quint64(1));
    QCOMPARE(control.dataModel()->latest()->nodeDofs[0], 0.5);
}

void CalculationTests::opaqueAlgorithmData() {
    Trace trace;
    CalculationControl control(core::FrameRepositoryPtr(), nullptr,
                               std::bind(translationFactory, &trace));
    QSignalSpy configured(&control, &CalculationControl::configurationAccepted);
    QSignalSpy results(&control, &CalculationControl::resultReady);
    QSignalSpy errors(&control, &CalculationControl::errorOccurred);
    auto configuration = settings();
    configuration.channelCalibration.channelIndices = {0, 2, 1};
    configuration.channelCalibration.calibrationFactors = {1, 1, 1};
    control.setConfiguration(configuration);
    control.setModel(model());
    QTRY_COMPARE(configured.count(), 1);
    QCOMPARE(trace.solveCalls.load(), 0); // Configuration does not trial-run the algorithm.
    QCOMPARE(trace.pointCalls.load(), 0);
    control.submitFrame(frame());
    QTRY_COMPARE(results.count(), 1);
    const auto result = control.dataModel()->latest();
    QCOMPARE(result->strains.size(), 3);
    QCOMPARE(result->nodeDofs.size(), 1); // Opaque algorithm-specific intermediate data.
    QCOMPARE(result->deformedModel.value(0)[0], 1.0);
    QCOMPARE(trace.solveCalls.load(), 1);
    QCOMPARE(errors.count(), 0);
}

void CalculationTests::workerTraversesWholeModel() {
    Trace trace;
    CalculationControl control(core::FrameRepositoryPtr(), nullptr,
                               std::bind(translationFactory, &trace));
    QSignalSpy accepted(&control, &CalculationControl::modelAccepted);
    QSignalSpy results(&control, &CalculationControl::resultReady);
    QSignalSpy errors(&control, &CalculationControl::errorOccurred);
    auto geometry = model();
    const auto original = geometry;
    control.setConfiguration(settings());
    control.setRawPointMap(geometry);
    geometry.clear(); // Detaches: queued geometry must remain valid.
    QTRY_COMPARE(accepted.count(), 1);
    const int previousCalls = trace.pointCalls.load();
    QCOMPARE(previousCalls, 0); // Model validation must not invoke interpolation.
    QCOMPARE(trace.solveCalls.load(), 0);

    const auto source = frame();
    control.submitFrame(source);
    QTRY_COMPARE(results.count(), 1);
    QCOMPARE(trace.pointCalls.load() - previousCalls, original.size());
    QCOMPARE(trace.solveCalls.load(), 1);

    QVERIFY(trace.factoryThread.load() != QThread::currentThread());
    QCOMPARE(trace.factoryThread.load(), trace.solveThread.load());
    const auto result = control.dataModel()->latest();
    QCOMPARE(result->displacementMap.size(), original.size());
    QVERIFY(result->sourceFrame == source);
    for (auto point = original.constBegin(); point != original.constEnd(); ++point) {
        QVERIFY(result->displacementMap.value(point.key()) == QVector<double>({1, 2, 3}));
        const auto updated = result->deformedModel.value(point.key());
        QCOMPARE(updated[0], point.value()[0] + 1);
        QCOMPARE(updated[1], point.value()[1] + 2);
        QCOMPARE(updated[2], point.value()[2] + 3);
    }
    control.submitFrame(frame(1002, 2));
    QTRY_COMPARE(results.count(), 2);
    QCOMPARE(control.dataModel()->latest()->deformedModel.value(0)[0], 2.0);
    QCOMPARE(result->deformedModel.value(0)[0], 1.0);
    QCOMPARE(errors.count(), 0);
}

void CalculationTests::failuresPreservePreviousResult() {
    Trace trace;
    CalculationControl control(core::FrameRepositoryPtr(), nullptr,
                               std::bind(translationFactory, &trace));
    QSignalSpy results(&control, &CalculationControl::resultReady);
    QSignalSpy errors(&control, &CalculationControl::errorOccurred);
    control.submitFrame(frame());
    QTRY_COMPARE(errors.count(), 1);
    control.setConfiguration(settings());
    control.setModel(model());
    control.submitFrame(frame());
    QTRY_COMPARE(results.count(), 1);
    const auto previous = control.dataModel()->latest();
    control.submitFrame(frame(1003, 3)); // Fails partway through traversal.
    control.submitFrame(frame(std::numeric_limits<float>::quiet_NaN(), 4));
    control.submitFrame(core::FrameSnapshotPtr());
    auto invalidModel = model();
    invalidModel[0] = {1, 2};
    control.setRawPointMap(invalidModel);
    auto invalidSettings = settings();
    invalidSettings.strainCalibration.A = 0;
    control.setConfiguration(invalidSettings);
    QTRY_COMPARE(errors.count(), 6);
    QVERIFY(control.dataModel()->latest() == previous);
    control.submitFrame(frame(1002, 5));
    QTRY_COMPARE(results.count(), 2);
    QCOMPARE(control.dataModel()->latest()->modelRevision, quint64(1));
    QCOMPARE(control.dataModel()->latest()->configurationRevision, quint64(1));
}

void CalculationTests::defaultHyyPipeline() {
    CalculationControl control;
    QSignalSpy results(&control, &CalculationControl::resultReady);
    QSignalSpy errors(&control, &CalculationControl::errorOccurred);
    auto geometry = model();
    control.setConfiguration(settings());
    control.setModel(geometry);
    control.submitFrame(frame(1000));
    QTRY_COMPARE(results.count(), 1);
    QVERIFY(control.dataModel()->latest()->deformedModel == geometry);
    control.submitFrame(frame(1001, 2));
    QTRY_COMPARE(results.count(), 2);
    const auto result = control.dataModel()->latest();
    QCOMPARE(result->displacementMap.size(), geometry.size());
    for (const auto &point : result->deformedModel)
        for (double value : point)
            QVERIFY(std::isfinite(value));
    // Geometry admission is based on the public coordinate contract, not an
    // algorithm's internal element/domain assumptions.
    geometry[0] = {1401, 0, 0};
    control.setModel(geometry);
    control.submitFrame(frame(1001, 3));
    QTRY_COMPARE(results.count(), 3);
    QCOMPARE(control.dataModel()->latest()->modelRevision, quint64(2));
    QCOMPARE(errors.count(), 0);
}

void CalculationTests::wing3FbgCantileverReconstruction() {
    Wing3FbgIFE wing;
    QVERIFY(wing.isValid());
    QCOMPARE(wing.IFEId(), QStringLiteral("FBG.Wing3"));
    QCOMPARE(wing.settings().wingLengthMm, 1600.0);
    QCOMPARE(wing.settings().sensorPositionsMm[0], 480.0);
    QCOMPARE(wing.settings().sensorPositionsMm[1], 800.0);
    QCOMPARE(wing.settings().sensorPositionsMm[2], 1120.0);
    QCOMPARE(wing.settings().neutralDistanceMm[0], -32.0);

    // Strictly 3 channels only.
    QVERIFY(wing.calculateDofs({}).empty());
    QVERIFY(wing.calculateDofs({1e-4, 1e-4}).empty());
    QVERIFY(wing.calculateDofs({1e-4, 1e-4, 1e-4, 1e-4}).empty());
    QVERIFY(wing.calculateDofs(Strain(12, 1e-4)).empty());
    QVERIFY(wing.calculateDofs({1e-4, std::numeric_limits<double>::quiet_NaN(), 1e-4}).empty());

    // Exact Euler-Bernoulli cantilever tip-load: w''(x) = k0 * (1 - x / L), lower surface zf = -0.032 m.
    const double L = 1.6;
    const double k0 = 0.01;
    const double zf = -0.032;
    const Strain tipLoadStrain{
        -zf * k0 * (1.0 - 0.48 / L),
        -zf * k0 * (1.0 - 0.80 / L),
        -zf * k0 * (1.0 - 1.12 / L),
    };
    const auto dofs = wing.calculateDofs(tipLoadStrain);
    QCOMPARE(dofs.size(), size_t(Wing3FbgIFE::DofCount));
    for (double xMm : {0.0, 320.0, 480.0, 800.0, 1120.0, 1280.0, 1600.0}) {
        const double xM = xMm / 1000.0;
        const double exactW = k0 * (0.5 * xM * xM - (xM * xM * xM) / (6.0 * L));
        const double exactSlope = k0 * (xM - 0.5 * xM * xM / L);
        for (double zMm : {-32.0, 0.0, 32.0}) {
            const auto disp = wing.calculateDisplacement({xMm, 50.0, zMm}, dofs);
            QVERIFY(std::abs(disp[0] - (-(zMm / 1000.0) * exactSlope)) < 1e-12);
            QCOMPARE(disp[1], 0.0);
            QVERIFY(std::abs(disp[2] - exactW) < 1e-12);
        }
    }
    const auto outOfSpan = wing.calculateDisplacement({1601.0, 0.0, 0.0}, dofs);
    QCOMPARE(outOfSpan[0], 0.0);
    QCOMPARE(outOfSpan[1], 0.0);
    QCOMPARE(outOfSpan[2], 0.0);

    // Uniform distributed lift: w''(x) = k0 * (1 - x / L)^2 => exact tip w(L) = k0 * L^2 / 4.
    const Strain uniformLiftStrain{
        -zf * k0 * 0.7 * 0.7,
        -zf * k0 * 0.5 * 0.5,
        -zf * k0 * 0.3 * 0.3,
    };
    const auto uniformDofs = wing.calculateDofs(uniformLiftStrain);
    const double exactUniformTipW = 0.25 * k0 * L * L;
    const double reconUniformTipW = wing.calculateDisplacement({1600.0, 0.0, 0.0}, uniformDofs)[2];
    QVERIFY(std::abs(reconUniformTipW - exactUniformTipW) / exactUniformTipW < 0.04);

    // Constant curvature mode (enforceZeroTipMoment = false) reproduces w(x) = 0.5 * k0 * x^2 exactly.
    Wing3FbgIFE::Settings freeTipSettings;
    freeTipSettings.enforceZeroTipMoment = false;
    Wing3FbgIFE freeTipWing(freeTipSettings);
    const auto constDofs = freeTipWing.calculateDofs({-zf * k0, -zf * k0, -zf * k0});
    const double tipW = freeTipWing.calculateDisplacement({1600.0, 0.0, 0.0}, constDofs)[2];
    QVERIFY(std::abs(tipW - 0.5 * k0 * L * L) < 1e-12);

    // End-to-end CalculationControl integration with 3-channel wavelength frame.
    CalculationControl control;
    QSignalSpy configured(&control, &CalculationControl::configurationAccepted);
    QSignalSpy results(&control, &CalculationControl::resultReady);
    QSignalSpy errors(&control, &CalculationControl::errorOccurred);
    CalculationConfiguration config;
    config.strainCalibration.originalWavelength = {1550.0, 1555.0, 1560.0};
    config.strainCalibration.calibrationFactor = 0.00075;
    config.strainCalibration.A = 1.0;
    config.strainCalibration.B = 0.0;
    config.channelCalibration.channelIndices = {0, 1, 2};
    config.channelCalibration.calibrationFactors = {1.0, 1.0, 1.0};
    const core::ModelData wingMesh{{1, {0.0, 0.0, 0.0}}, {2, {1600.0, 0.0, 0.0}}};
    control.selectReconstructionMethod(ReconstructionMethod::Wing3FbgIfe);
    control.setConfiguration(config);
    control.setModel(wingMesh);
    QTRY_COMPARE(configured.count(), 1);

    core::WavelengthFrame wl;
    wl.recordCount = 3;
    for (int i = 0; i < 3; ++i) {
        core::WavelengthRecord rec;
        rec.channel = 1;
        rec.sensor = quint8(i + 1);
        rec.wavelength = float(config.strainCalibration.originalWavelength[size_t(i)] +
                               tipLoadStrain[size_t(i)] / config.strainCalibration.calibrationFactor);
        wl.records.append(rec);
    }
    core::FrameSnapshot snap;
    snap.protocolId = QStringLiteral("mp.wavelength");
    snap.revision = 1;
    snap.data = std::make_shared<const core::WavelengthFrame>(std::move(wl));
    control.submitFrame(std::make_shared<const core::FrameSnapshot>(std::move(snap)));
    QTRY_COMPARE(results.count(), 1);
    const auto published = control.dataModel()->latest();
    QCOMPARE(published->algorithmId, QStringLiteral("FBG.Wing3"));
    QCOMPARE(published->displacementMap[1][2], 0.0);
    const double expectedTipMm = 1000.0 * k0 * L * L / 3.0;
    QVERIFY(std::abs(published->displacementMap[2][2] - expectedTipMm) < 1e-2);
    QCOMPARE(errors.count(), 0);
}

void CalculationTests::udpToResultWithoutMainDispatch() {
    Trace trace;
    protocol::ProtocolControl protocol(nullptr, mpParsers,
                                       std::bind(observedDecoder, &trace, std::placeholders::_1));
    CalculationControl control(protocol.dataModel(), nullptr,
                               std::bind(translationFactory, &trace));
    QSignalSpy models(&control, &CalculationControl::modelAccepted);
    QSignalSpy states(&protocol.communication(), &communication::ConnectControl::stateChanged);
    control.setConfiguration(settings());
    control.setModel(model());
    QTRY_COMPARE(models.count(), 1);
    QUdpSocket probe;
    QVERIFY(probe.bind(QHostAddress(QHostAddress::LocalHost), quint16(0)));
    const quint16 port = probe.localPort();
    probe.close();
    communication::UdpConfig config;
    config.bindAddress = QHostAddress::LocalHost;
    config.localPort = port;
    protocol.communication().openUdp(config);
    QTRY_VERIFY(!states.isEmpty());
    QUdpSocket peer;
    const auto packet = wirePacket();
    QCOMPARE(peer.writeDatagram(packet, QHostAddress::LocalHost, port), qint64(packet.size()));
    QElapsedTimer deadline;
    deadline.start();
    while (!control.dataModel()->latest() && deadline.elapsed() < 3000)
        QThread::msleep(1); // No UI events: all three processing stages must run independently.
    const auto result = control.dataModel()->latest();
    QVERIFY(result);
    QCOMPARE(result->sourceFrame->source.port, peer.localPort());
    QCOMPARE(result->strains[0], 1.0);
    QCOMPARE(result->deformedModel.value(0)[0], 1.0);
    QVERIFY(trace.solveThread.load() != QThread::currentThread());
    QVERIFY(trace.solveThread.load() != trace.inputThread.load());
    QTest::qWait(35);
    QVERIFY(control.dataModel()->latest() ==
            result); // Do not solve an unchanged snapshot repeatedly.
    auto geometry = model();
    geometry[0][0] = 20;
    // Importers/editors may submit via a queued Qt connection as well.
    QVERIFY(QMetaObject::invokeMethod(&control, "setRawPointMap", Qt::QueuedConnection,
                                      Q_ARG(fosd::core::PointMap, geometry)));
    QTRY_COMPARE(control.dataModel()->latest()->modelRevision, quint64(2));
    QCOMPARE(control.dataModel()->latest()->deformedModel.value(0)[0], 21.0);
    QVERIFY(control.dataModel()->latest()->sourceFrame == result->sourceFrame);
    auto configuration = settings();
    configuration.strainCalibration.A = 2;
    control.setConfiguration(configuration);
    QTRY_COMPARE(control.dataModel()->latest()->configurationRevision, quint64(2));
    QCOMPARE(control.dataModel()->latest()->deformedModel.value(0)[0], 20.5);
}

void CalculationTests::concurrentReadersAndShutdown() {
    core::CalculationRepositoryPtr repository;
    core::CalculationResultPtr first;
    Trace trace;
    {
        CalculationControl control(core::FrameRepositoryPtr(), nullptr,
                                   std::bind(translationFactory, &trace));
        repository = control.dataModel();
        Readers readers(repository);
        QSignalSpy results(&control, &CalculationControl::resultReady);
        control.setConfiguration(settings());
        control.setModel(model());
        control.submitFrame(frame());
        QTRY_COMPARE(results.count(), 1);
        first = repository->latest();
        for (quint64 index = 2; index <= 40; ++index)
            control.submitFrame(frame(1001, index));
        QTRY_COMPARE(results.count(), 40);
        QTRY_VERIFY(readers.reads.load() > 0);
        QVERIFY(!readers.invalid.load());
    }
    QVERIFY(trace.destroyedOnWorker.load());
    QCOMPARE(repository->latest()->revision, quint64(40));
    QCOMPARE(first->revision, quint64(1));
    for (int index = 0; index < 5; ++index) {
        CalculationControl control;
        control.setConfiguration(settings());
        control.setModel(model());
    }
}

QTEST_GUILESS_MAIN(CalculationTests)
#include "calculation_tests.moc"

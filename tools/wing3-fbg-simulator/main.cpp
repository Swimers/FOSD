#include "calculation/CalculationControl.h"
#include "calculation/fbg/Wing3FbgIFE.h"
#include "core/models/DeformationResultAccessor.h"
#include "protocol/ProtocolControl.h"
#include <QCommandLineParser>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QHostAddress>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QTextStream>
#include <QThread>
#include <QTimer>
#include <QUdpSocket>
#include <QtEndian>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <stdexcept>

using namespace fosd;

namespace {

constexpr double Pi = 3.14159265358979323846;
constexpr double WingLengthM = 1.6;
constexpr std::array<double, 3> SensorPositionsM{{0.48, 0.80, 1.12}};
constexpr double LowerSurfaceZfM = -0.032;
constexpr std::array<double, 3> DefaultBaselineNm{{1550.0, 1555.0, 1560.0}};

void require(bool ok, const QString &message) {
    if (!ok)
        throw std::runtime_error(message.toStdString());
}

quint32 floatBits(float value) {
    quint32 bits = 0;
    std::memcpy(&bits, &value, sizeof(bits));
    return bits;
}

enum class WireProtocol { Mp, Jcs };
enum class LoadMode { Zero, Tip, Uniform, Sine };

struct SimParams {
    WireProtocol protocol = WireProtocol::Mp;
    LoadMode mode = LoadMode::Sine;
    double tipMm = 50.0;
    double frequencyHz = 0.5;
    double calibrationFactor = 0.00075;
    double factorA = 1.0;
    double factorB = 0.0;
    double noiseMicroStrain = 0.0;
    std::array<double, 3> baselineNm = DefaultBaselineNm;
};

struct FrameSample {
    std::array<double, 3> strain{};
    std::array<double, 3> wavelengthNm{};
    double targetTipMm = 0.0;
};

FrameSample synthesizeSample(const SimParams &params, quint32 sequence, double elapsedSec,
                             quint64 holdZeroFrames, quint64 sentIndex) {
    FrameSample out;
    const bool zeroed = (params.mode == LoadMode::Zero) || (sentIndex < holdZeroFrames);
    double tipMm = 0.0;
    if (!zeroed) {
        if (params.mode == LoadMode::Sine)
            tipMm = params.tipMm * std::sin(2.0 * Pi * params.frequencyHz * elapsedSec);
        else
            tipMm = params.tipMm;
    }
    out.targetTipMm = tipMm;
    const double tipM = tipMm / 1000.0;

    for (int i = 0; i < 3; ++i) {
        const double u = SensorPositionsM[size_t(i)] / WingLengthM;
        double curvature = 0.0;
        if (!zeroed) {
            if (params.mode == LoadMode::Uniform) {
                // Uniform lift: w''(x) = (4 * w_tip / L^2) * (1 - x/L)^2.
                curvature = (4.0 * tipM / (WingLengthM * WingLengthM)) * (1.0 - u) * (1.0 - u);
            } else {
                // Cantilever tip load: w''(x) = (3 * w_tip / L^2) * (1 - x/L).
                curvature = (3.0 * tipM / (WingLengthM * WingLengthM)) * (1.0 - u);
            }
        }
        // Deterministic lightweight pseudo-noise if requested.
        const double noise =
            params.noiseMicroStrain > 0.0
                ? (params.noiseMicroStrain * 1e-6) *
                      std::sin(double(sequence) * 1.7 + double(i) * 2.3)
                : 0.0;
        const double strain = -LowerSurfaceZfM * curvature + noise;
        out.strain[size_t(i)] = strain;
        const double deltaLambda =
            ((strain - params.factorB) * params.factorA) / params.calibrationFactor;
        out.wavelengthNm[size_t(i)] = params.baselineNm[size_t(i)] + deltaLambda;
    }
    return out;
}

QByteArray encodeMp(quint32 sequence, const std::array<double, 3> &wavelengths) {
    QByteArray bytes(10 + 3 * 6, '\0');
    auto *data = reinterpret_cast<uchar *>(bytes.data());
    qToLittleEndian<quint16>(0xa55a, data);
    data[2] = 1; // version
    data[3] = 1; // dataType
    qToLittleEndian<quint16>(3, data + 4);
    qToLittleEndian<quint32>(sequence, data + 6);
    for (int i = 0; i < 3; ++i) {
        data[10 + i * 6] = 1; // single channel CH1
        data[11 + i * 6] = quint8(i + 1);
        qToLittleEndian<quint32>(floatBits(float(wavelengths[size_t(i)])), data + 12 + i * 6);
    }
    return bytes;
}

QByteArray encodeMpSensors(quint32 sequence, const QVector<float> &wavelengths) {
    QByteArray bytes(10 + wavelengths.size() * 6, '\0');
    auto *data = reinterpret_cast<uchar *>(bytes.data());
    qToLittleEndian<quint16>(0xa55a, data);
    data[2] = 1;
    data[3] = 1;
    qToLittleEndian<quint16>(quint16(wavelengths.size()), data + 4);
    qToLittleEndian<quint32>(sequence, data + 6);
    for (int i = 0; i < wavelengths.size(); ++i) {
        data[10 + i * 6] = 1;
        data[11 + i * 6] = quint8(i + 1);
        qToLittleEndian<quint32>(floatBits(wavelengths[i]), data + 12 + i * 6);
    }
    return bytes;
}

QByteArray encodeJcs(const std::array<double, 3> &wavelengths) {
    QByteArray bytes(24 + 3 * 4, '\0');
    auto *data = reinterpret_cast<uchar *>(bytes.data());
    data[0] = 0xfa;
    data[1] = 0xfb;
    data[2] = 0xfa;
    data[3] = 0xfb;
    data[4] = 3;  // channel 1 has 3 FBG sensors
    data[20] = 3; // total sensor count
    for (int i = 0; i < 3; ++i) {
        qToLittleEndian<quint32>(floatBits(float(wavelengths[size_t(i)])), data + 24 + i * 4);
    }
    return bytes;
}

QByteArray encodePacket(WireProtocol protocol, quint32 sequence,
                        const std::array<double, 3> &wavelengths) {
    return protocol == WireProtocol::Jcs ? encodeJcs(wavelengths) : encodeMp(sequence, wavelengths);
}

bool waitUntil(const std::function<bool()> &ready, int timeoutMs = 4000) {
    QElapsedTimer clock;
    clock.start();
    while (!ready() && clock.elapsed() < timeoutMs) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
        QThread::msleep(1);
    }
    return ready();
}

struct ConfigIsolation {
    QTemporaryDir directory;
    bool hadOverride = qEnvironmentVariableIsSet("FOSD_CONFIG_FILE");
    QByteArray previous = qgetenv("FOSD_CONFIG_FILE");
    ConfigIsolation() {
        require(directory.isValid(), "Cannot create isolated configuration directory");
        qputenv("FOSD_CONFIG_FILE", directory.filePath("parameters.ini").toUtf8());
    }
    ~ConfigIsolation() {
        if (hadOverride)
            qputenv("FOSD_CONFIG_FILE", previous);
        else
            qunsetenv("FOSD_CONFIG_FILE");
    }
};

quint16 reserveFreeUdpPort() {
    QUdpSocket probe;
    require(probe.bind(QHostAddress(QHostAddress::LocalHost), quint16(0)), probe.errorString());
    const quint16 port = probe.localPort();
    probe.close();
    return port;
}

int selfTest() {
    ConfigIsolation isolated;
    QTextStream out(stdout);

    // Production full chain: ConnectControl -> PacketDecoder -> ProtocolControl -> CalculationControl.
    protocol::ProtocolControl protocol;
    Calculation::CalculationControl calculation(protocol.dataModel());
    auto &transport = protocol.communication();

    bool udpReady = false;
    bool tcpListening = false;
    bool configAccepted = false;
    bool modelAccepted = false;
    int resultCount = 0;
    int calcErrorCount = 0;
    QString lastCalcError;
    QString transportError;
    core::CalculationResultPtr latestResult;

    QObject::connect(&transport, &communication::ConnectControl::stateChanged,
                     [&](communication::Channel ch, communication::ConnectionState st) {
                         if (ch == communication::Channel::Udp)
                             udpReady = (st == communication::ConnectionState::Ready);
                         if (ch == communication::Channel::Tcp)
                             tcpListening = (st == communication::ConnectionState::Listening ||
                                             st == communication::ConnectionState::Connected);
                     });
    QObject::connect(&transport, &communication::ConnectControl::errorOccurred,
                     [&](const communication::CommunicationError &err) { transportError = err.message; });
    QObject::connect(&calculation, &Calculation::CalculationControl::configurationAccepted,
                     [&](quint64) { configAccepted = true; });
    QObject::connect(&calculation, &Calculation::CalculationControl::modelAccepted,
                     [&](quint64) { modelAccepted = true; });
    QObject::connect(&calculation, &Calculation::CalculationControl::resultReady,
                     [&](const core::CalculationResultPtr &res) {
                         latestResult = res;
                         ++resultCount;
                     });
    QObject::connect(&calculation, &Calculation::CalculationControl::errorOccurred,
                     [&](const Calculation::CalculationError &err) {
                         lastCalcError = err.operation + ": " + err.message;
                         ++calcErrorCount;
                     });

    // Configure 3-channel wing model and calibration.
    const auto wingMesh = core::MeshGeometry::fromPoints({
        {1, {0.0, 0.0, 0.0}},
        {2, {800.0, 0.0, 0.0}},
        {3, {1600.0, 0.0, 0.0}},
        {4, {1600.0, 0.0, 32.0}},
        {5, {1600.0, 0.0, -32.0}},
    });
    Calculation::CalculationConfiguration cfg;
    cfg.strainCalibration.originalWavelength.assign(DefaultBaselineNm.begin(),
                                                    DefaultBaselineNm.end());
    cfg.strainCalibration.calibrationFactor = 0.00075;
    cfg.strainCalibration.A = 1.0;
    cfg.strainCalibration.B = 0.0;
    cfg.channelCalibration.channelIndices = {0, 1, 2};
    cfg.channelCalibration.calibrationFactors = {1.0, 1.0, 1.0};

    calculation.selectReconstructionMethod(Calculation::ReconstructionMethod::Wing3FbgIfe);
    calculation.setConfiguration(cfg);
    calculation.setModel(wingMesh);
    require(waitUntil([&] { return configAccepted && modelAccepted; }),
            "Timed out waiting for CalculationControl configuration/model acceptance");

    // 1. UDP + MP protocol full-pipeline test.
    const quint16 udpPort = reserveFreeUdpPort();
    communication::UdpConfig udpCfg;
    udpCfg.bindAddress = QHostAddress::LocalHost;
    udpCfg.localPort = udpPort;
    transport.openUdp(udpCfg);
    require(waitUntil([&] { return udpReady || !transportError.isEmpty(); }) && udpReady,
            "Failed to open loopback UDP receiver: " + transportError);

    QUdpSocket udpSender;
    require(udpSender.bind(QHostAddress(QHostAddress::LocalHost), quint16(0)),
            udpSender.errorString());
    auto sendUdpAndWait = [&](const QByteArray &bytes) {
        const int before = resultCount;
        require(udpSender.writeDatagram(bytes, QHostAddress::LocalHost, udpPort) == bytes.size(),
                udpSender.errorString());
        require(waitUntil([&] { return resultCount > before; }),
                "Timed out waiting for UDP calculation result (" + lastCalcError + ")");
        require(bool(latestResult) && latestResult->algorithmId == QStringLiteral("FBG.Wing3"),
                "Unexpected algorithmId in result");
    };

    const auto displacementMm = [&](core::PointId id) {
        std::array<double, 3> value{};
        require(latestResult && core::DeformationResultAccessor::displacementById(*latestResult, id, value),
                QStringLiteral("Missing displacement for wing point %1").arg(id));
        return value;
    };

    // 1a. Unloaded zero baseline frame.
    SimParams zeroParams;
    zeroParams.mode = LoadMode::Zero;
    const auto zeroSample = synthesizeSample(zeroParams, 1, 0.0, 0, 0);
    sendUdpAndWait(encodeMp(1, zeroSample.wavelengthNm));
    require(std::abs(displacementMm(1)[2]) < 1e-6 &&
                std::abs(displacementMm(3)[2]) < 1e-6,
            "Zero baseline did not yield zero deflection");

    // 1b. Static tip load (50 mm): exact Euler-Bernoulli cantilever deflection & skin axial shift.
    SimParams tipParams;
    tipParams.mode = LoadMode::Tip;
    tipParams.tipMm = 50.0;
    const auto tipSample = synthesizeSample(tipParams, 2, 0.0, 0, 0);
    sendUdpAndWait(encodeMp(2, tipSample.wavelengthNm));
    const double rootZ = displacementMm(1)[2];
    const double midZ = displacementMm(2)[2];
    const double tipZ = displacementMm(3)[2];
    const double topSkinX = displacementMm(4)[0];
    const double botSkinX = displacementMm(5)[0];
    const double exactMidZ = 50.0 * (5.0 / 16.0);                 // 15.625 mm
    const double exactTipSlope = (3.0 * 0.05) / (2.0 * WingLengthM); // rad
    const double exactTopSkinX = -32.0 * exactTipSlope;           // -1.500000 mm
    require(std::abs(rootZ) < 1e-6, "Fixed root deflection must be zero");
    require(std::abs(midZ - exactMidZ) < 0.02, "Mid-span tip-load deflection mismatch");
    require(std::abs(tipZ - 50.0) < 0.02, "Tip deflection mismatch");
    require(std::abs(topSkinX - exactTopSkinX) < 0.01 &&
                std::abs(botSkinX + exactTopSkinX) < 0.01,
            "Upper/lower skin axial displacement mismatch");
    out << "PASS UDP+MP tip load: midZ=" << midZ << "mm (exact " << exactMidZ
        << "mm), tipZ=" << tipZ << "mm (exact 50mm), skinX=" << topSkinX << "/" << botSkinX
        << "mm\n";

    // 1c. Dynamic sinusoidal sweep (10 frames).
    SimParams sineParams;
    sineParams.mode = LoadMode::Sine;
    sineParams.tipMm = 40.0;
    sineParams.frequencyHz = 1.0;
    for (int step = 1; step <= 10; ++step) {
        const double t = step * 0.05;
        const auto s = synthesizeSample(sineParams, quint32(10 + step), t, 0, quint64(step));
        sendUdpAndWait(encodeMp(quint32(10 + step), s.wavelengthNm));
        require(std::abs(displacementMm(3)[2] - s.targetTipMm) < 0.03,
                QString("Sine frame %1 tip deflection mismatch").arg(step));
    }
    out << "PASS UDP+MP sinusoidal sweep (10 frames, tip error < 0.03 mm)\n";

    // 2. UDP + JCS protocol with uniform distributed lift (40 mm target tip deflection).
    SimParams uniformParams;
    uniformParams.protocol = WireProtocol::Jcs;
    uniformParams.mode = LoadMode::Uniform;
    uniformParams.tipMm = 40.0;
    const auto uniformSample = synthesizeSample(uniformParams, 30, 0.0, 0, 0);
    sendUdpAndWait(encodeJcs(uniformSample.wavelengthNm));
    const double jcsTipZ = displacementMm(3)[2];
    require(std::abs(jcsTipZ - 40.0) / 40.0 < 0.04, "UDP+JCS uniform lift error exceeded 4%");
    out << "PASS UDP+JCS uniform lift: tipZ=" << jcsTipZ << "mm (exact 40mm, err="
        << (std::abs(jcsTipZ - 40.0) / 40.0 * 100.0) << "%)\n";

    // 3. Fault injection: wrong sensor count (4 sensors) must fail gracefully & preserve previous result.
    const auto preserved = calculation.dataModel()->latest();
    const int errorsBefore = calcErrorCount;
    const auto bad4 = encodeMpSensors(40, {1550.1f, 1555.1f, 1560.1f, 1565.1f});
    require(udpSender.writeDatagram(bad4, QHostAddress::LocalHost, udpPort) == bad4.size(),
            udpSender.errorString());
    require(waitUntil([&] { return calcErrorCount > errorsBefore; }),
            "Expected calibration error for mismatched 4-sensor frame");
    require(calculation.dataModel()->latest() == preserved,
            "Invalid 4-sensor frame replaced previous valid result");
    out << "PASS fault injection: mismatched 4-sensor frame rejected and valid result preserved\n";

    // 4. TCP + MP full-pipeline test.
    transport.close(communication::Channel::Udp);
    QTcpServer tcpProbe;
    require(tcpProbe.listen(QHostAddress::LocalHost, 0), tcpProbe.errorString());
    const quint16 tcpPort = tcpProbe.serverPort();
    tcpProbe.close();
    communication::TcpConfig tcpCfg;
    tcpCfg.role = communication::TcpRole::Server;
    tcpCfg.listenAddress = QHostAddress::LocalHost;
    tcpCfg.port = tcpPort;
    transport.openTcp(tcpCfg);
    require(waitUntil([&] { return tcpListening || !transportError.isEmpty(); }) && tcpListening,
            "Failed to open loopback TCP server: " + transportError);

    QTcpSocket tcpSender;
    tcpSender.connectToHost(QHostAddress::LocalHost, tcpPort);
    require(tcpSender.waitForConnected(3000), "TCP client failed to connect: " + tcpSender.errorString());
    const int beforeTcp = resultCount;
    const auto tcpBytes = encodeMp(50, tipSample.wavelengthNm);
    require(tcpSender.write(tcpBytes) == tcpBytes.size() && tcpSender.waitForBytesWritten(3000),
            "TCP client write failed");
    require(waitUntil([&] { return resultCount > beforeTcp; }),
            "Timed out waiting for TCP calculation result");
    const double tcpTipZ = displacementMm(3)[2];
    require(std::abs(tcpTipZ - 50.0) < 0.02, "TCP+MP tip deflection mismatch");
    tcpSender.disconnectFromHost();
    out << "PASS TCP+MP tip load: tipZ=" << tcpTipZ << "mm (exact 50mm)\n";

    out << "RESULT PASS: Wing3FbgIFE full pipeline verified (UDP+MP, UDP+JCS, TCP+MP, fault-rejection)\n";
    return 0;
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName("Wing3FbgSimulator");

    QCommandLineParser cli;
    cli.setApplicationDescription(
        "Simulate a 1-channel, 3-FBG cantilever wing interrogator (L=1600mm, root=0, "
        "sensors at 480/800/1120mm on lower skin z=-32mm) for testing Wing3FbgIFE and the full pipeline.");
    cli.addHelpOption();
    cli.addOption({"self-test",
                   "Verify full production pipeline (UDP/TCP -> decoder -> parser -> "
                   "StrainCalibration -> Wing3FbgIFE) using isolated loopback sockets."});
    cli.addOption({"transport", "Transport mode: udp or tcp.", "transport", "udp"});
    cli.addOption({"protocol", "Wire protocol: mp or jcs.", "protocol", "mp"});
    cli.addOption({"host", "Destination IPv4 host.", "host", "127.0.0.1"});
    cli.addOption({"port", "Destination port.", "port", "9000"});
    cli.addOption({"mode", "Load profile: zero, tip, uniform, or sine.", "mode", "sine"});
    cli.addOption({"tip-mm", "Target wing-tip vertical deflection in mm.", "mm", "50.0"});
    cli.addOption({"freq", "Oscillation frequency in Hz (for sine mode).", "hz", "0.5"});
    cli.addOption({"cal-factor", "FBG strain calibrationFactor (matches core-defaults.ini).", "k",
                   "0.00075"});
    cli.addOption({"noise-ue", "Optional deterministic microstrain ripple amplitude.", "ue", "0.0"});
    cli.addOption({"hold-zero", "Send N unloaded baseline frames before applying load.", "frames",
                   "0"});
    cli.addOption({"count", "Total frames to send (0 = run until Ctrl+C).", "count", "0"});
    cli.addOption({"interval", "Send interval in milliseconds (minimum 1).", "ms", "20"});
    cli.addOption({"sequence", "Initial uint32 frame sequence (MP protocol).", "seq", "1"});
    cli.process(app);

    try {
        if (cli.isSet("self-test"))
            return selfTest();

        auto integer = [&](const QString &name, quint64 min, quint64 max) {
            bool ok = false;
            const auto value = cli.value(name).toULongLong(&ok);
            require(ok && value >= min && value <= max, "Invalid --" + name);
            return value;
        };
        auto real = [&](const QString &name, double min, double max) {
            bool ok = false;
            const double value = cli.value(name).toDouble(&ok);
            require(ok && std::isfinite(value) && value >= min && value <= max, "Invalid --" + name);
            return value;
        };

        const QString transportName = cli.value("transport").toLower();
        require(transportName == "udp" || transportName == "tcp", "--transport must be udp or tcp");
        const bool useTcp = (transportName == "tcp");

        const QString protoName = cli.value("protocol").toLower();
        require(protoName == "mp" || protoName == "jcs", "--protocol must be mp or jcs");

        const QString modeName = cli.value("mode").toLower();
        LoadMode mode = LoadMode::Sine;
        if (modeName == "zero")
            mode = LoadMode::Zero;
        else if (modeName == "tip")
            mode = LoadMode::Tip;
        else if (modeName == "uniform")
            mode = LoadMode::Uniform;
        else if (modeName == "sine")
            mode = LoadMode::Sine;
        else
            require(false, "--mode must be zero, tip, uniform, or sine");

        QHostAddress host;
        require(host.setAddress(cli.value("host")), "Invalid --host IPv4 address");
        const quint16 port = quint16(integer("port", 1, 65535));
        const quint64 count = integer("count", 0, 0xffffffff);
        const quint64 holdZero = integer("hold-zero", 0, 0xffffffff);
        const int interval = int(integer("interval", 1, 3600000));
        quint32 sequence = quint32(integer("sequence", 0, 0xffffffff));

        SimParams params;
        params.protocol = (protoName == "jcs") ? WireProtocol::Jcs : WireProtocol::Mp;
        params.mode = mode;
        params.tipMm = real("tip-mm", -500.0, 500.0);
        params.frequencyHz = real("freq", 0.001, 50.0);
        params.calibrationFactor = real("cal-factor", 1e-6, 100.0);
        params.noiseMicroStrain = real("noise-ue", 0.0, 1000.0);

        QUdpSocket udpSocket;
        QTcpSocket tcpSocket;
        if (useTcp) {
            tcpSocket.connectToHost(host, port);
            require(tcpSocket.waitForConnected(5000),
                    "Cannot connect TCP to " + host.toString() + ":" + QString::number(port) +
                        " (" + tcpSocket.errorString() + ")");
        } else {
            require(udpSocket.bind(QHostAddress(QHostAddress::AnyIPv4), quint16(0)),
                    udpSocket.errorString());
        }

        QTextStream out(stdout);
        out << "Wing3FbgSimulator -> " << transportName.toUpper() << " " << host.toString() << ":"
            << port << " | protocol=" << protoName.toUpper() << " | mode=" << modeName
            << " | tip=" << params.tipMm << "mm | interval=" << interval
            << "ms | hold-zero=" << holdZero << "\n";
        out << "Baseline wavelengths (CH1 FBG1..3 @ 480/800/1120 mm, z=-32 mm): "
            << params.baselineNm[0] << ", " << params.baselineNm[1] << ", " << params.baselineNm[2]
            << " nm (calFactor=" << params.calibrationFactor << ")\n";
        out.flush();

        quint64 sent = 0;
        QElapsedTimer clock;
        clock.start();
        QTimer timer;
        QObject::connect(&timer, &QTimer::timeout, &app, [&] {
            const double elapsedSec = double(clock.elapsed()) / 1000.0;
            const auto s = synthesizeSample(params, sequence, elapsedSec, holdZero, sent);
            const auto bytes = encodePacket(params.protocol, sequence, s.wavelengthNm);
            bool ok = false;
            if (useTcp) {
                ok = (tcpSocket.state() == QAbstractSocket::ConnectedState &&
                      tcpSocket.write(bytes) == bytes.size());
                tcpSocket.flush();
            } else {
                ok = (udpSocket.writeDatagram(bytes, host, port) == bytes.size());
            }
            if (!ok) {
                QTextStream(stderr)
                    << "SEND FAILED: " << (useTcp ? tcpSocket.errorString() : udpSocket.errorString())
                    << "\n";
                app.exit(1);
                return;
            }
            ++sent;
            if (sent == 1 || sent % 25 == 0 || (count && sent == count)) {
                out << "sent=" << sent << " seq=" << sequence << " targetTip=" << s.targetTipMm
                    << "mm | lambda=[" << QString::number(s.wavelengthNm[0], 'f', 4) << ", "
                    << QString::number(s.wavelengthNm[1], 'f', 4) << ", "
                    << QString::number(s.wavelengthNm[2], 'f', 4) << "] nm\n";
                out.flush();
            }
            ++sequence;
            if (count && sent >= count)
                app.quit();
        });
        timer.start(interval);
        return app.exec();
    } catch (const std::exception &error) {
        QTextStream(stderr) << "FAIL: " << error.what() << "\n";
        return 1;
    }
}

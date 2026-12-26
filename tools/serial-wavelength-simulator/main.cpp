#include "communication/decoders/PacketDecoders.h"
#include "protocol/parsers/SerialWavelengthParser.h"

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QTextStream>
#include <QTimer>

#include <cmath>
#include <exception>
#include <stdexcept>

using namespace fosd;

namespace {

const double InitialWavelengths[] = {
    1541.140015, 1544.299927, 1546.646118, 1549.860840, 1552.131348};
const double Amplitudes[] = {0.11, 0.05, 0.08, 0.015, 0.18};
const double Phases[] = {0.25, 0.60, 0.90, 1.30, 4.70};
const double PhaseStep = 0.08;

void require(bool condition, const QString &message) {
    if (!condition)
        throw std::runtime_error(message.toStdString());
}

quint64 optionInteger(const QCommandLineParser &cli, const QString &name,
                      quint64 minimum, quint64 maximum) {
    bool ok = false;
    const quint64 value = cli.value(name).toULongLong(&ok, 10);
    require(ok && value >= minimum && value <= maximum,
            QStringLiteral("Invalid value for --%1").arg(name));
    return value;
}

double wavelength(int channel, int sensor, quint64 cycle) {
    const int modelSensor = sensor % 5;
    const int group = sensor / 5;
    const double initial = (sensor < 5)
                               ? InitialWavelengths[modelSensor]
                               : InitialWavelengths[modelSensor] + group * 15.0;
    const double amplitude = (sensor < 5) ? Amplitudes[modelSensor] : 0.05;
    const double phase = (sensor < 5) ? Phases[modelSensor] : 0.25;
    const double offset = initial - amplitude * std::cos(phase);
    return offset + amplitude * std::cos(double(cycle) * PhaseStep + phase) +
           double(channel) * 0.01;
}

QByteArray makeCycle(int channels, int sensors, quint64 cycle) {
    QByteArray bytes;
    for (int channel = 0; channel < channels; ++channel) {
        for (int sensor = 0; sensor < sensors; ++sensor) {
            // Match printf("CH%d_S%d=%f\n", channel, sensor, wavelength) exactly:
            // 0-based indices and six fixed decimal places, one record per line.
            bytes += "CH";
            bytes += QByteArray::number(channel);
            bytes += "_S";
            bytes += QByteArray::number(sensor);
            bytes += '=';
            bytes += QByteArray::number(wavelength(channel, sensor, cycle), 'f', 6);
            bytes += '\n';
        }
    }
    return bytes;
}

int selfTest() {
    const int channels = 1;
    const int sensors = 5;
    const QByteArray firstCycle = makeCycle(channels, sensors, 0);
    const QByteArray expectedFirstCycle =
        "CH0_S0=1541.140015\n"
        "CH0_S1=1544.299927\n"
        "CH0_S2=1546.646118\n"
        "CH0_S3=1549.860840\n"
        "CH0_S4=1552.131348\n";
    require(firstCycle == expectedFirstCycle,
            QStringLiteral("Generated text does not match the expected printf-style fixture"));

    communication::SerialPacketDecoder decoder;
    protocol::SerialWavelengthParser parser;
    QVector<std::shared_ptr<const core::WavelengthFrame>> frames;

    // The production serial decoder waits for repeated complete key sequences
    // before locking onto a sweep. Feed six cycles just as a live port would.
    for (quint64 cycle = 0; cycle < 6; ++cycle) {
        const auto packets = decoder.feed(makeCycle(channels, sensors, cycle), {});
        for (const auto &packet : packets) {
            QString error;
            const auto data = parser.parse(packet, &error);
            require(bool(data), QStringLiteral("Could not parse simulated serial data: %1").arg(error));
            const auto frame = std::dynamic_pointer_cast<const core::WavelengthFrame>(data);
            require(bool(frame), QStringLiteral("Parser result is not a wavelength frame"));
            frames.append(frame);
        }
    }

    require(frames.size() == 3, QStringLiteral("Unexpected decoded frame count: %1").arg(frames.size()));
    for (const auto &frame : frames) {
        require(frame->records.size() == channels * sensors,
                QStringLiteral("Unexpected record count: %1").arg(frame->records.size()));
        require(frame->recordCount == channels * sensors,
                QStringLiteral("Incorrect frame record count field"));
        for (int sensor = 0; sensor < sensors; ++sensor) {
            const auto &record = frame->records.at(sensor);
            require(record.channel == 1 && record.sensor == sensor + 1,
                    QStringLiteral("Incorrect channel/sensor index mapping"));
            require(std::isfinite(record.wavelength) && record.wavelength > 0.0f,
                    QStringLiteral("Invalid wavelength value"));
        }
    }
    require(frames.first()->records.at(0).wavelength != frames.last()->records.at(0).wavelength,
            QStringLiteral("Wavelength did not change across cycles"));

    QTextStream(stdout) << "RESULT PASS: production serial decoder/parser accepted 3 frames, "
                        << "each with 5 ordered sensors\n";
    return 0;
}

void printPorts() {
    QTextStream out(stdout);
    const auto ports = QSerialPortInfo::availablePorts();
    if (ports.isEmpty()) {
        out << "No serial ports found.\n";
        return;
    }
    for (const auto &port : ports)
        out << port.portName() << "\t" << port.description() << "\n";
}

int runSender(const QCommandLineParser &cli, QCoreApplication &app) {
    const QString portName = cli.value("port").trimmed();
    require(!portName.isEmpty(), QStringLiteral("Specify a serial port with --port"));

    const quint64 count = optionInteger(cli, "count", 0, quint64(-1));
    const int interval = int(optionInteger(cli, "interval", 1, 3600000));
    const int channels = int(optionInteger(cli, "channels", 1, 255));
    const int sensors = int(optionInteger(cli, "sensors", 1, 255));
    const int baudRate = int(optionInteger(cli, "baud", 50, 4000000));
    const QByteArray firstCycle = makeCycle(channels, sensors, 0);
    const qint64 minimumIntervalMs =
        (qint64(firstCycle.size()) * 10 * 1000 + baudRate - 1) / baudRate;
    require(interval >= minimumIntervalMs,
            QStringLiteral("Interval is too short for this payload at the selected baud rate; use at least %1 ms")
                .arg(minimumIntervalMs));

    QSerialPort port;
    port.setPortName(portName);
    require(port.setBaudRate(baudRate), port.errorString());
    require(port.setDataBits(QSerialPort::Data8), port.errorString());
    require(port.setParity(QSerialPort::NoParity), port.errorString());
    require(port.setStopBits(QSerialPort::OneStop), port.errorString());
    require(port.setFlowControl(QSerialPort::NoFlowControl), port.errorString());
    require(port.open(QIODevice::WriteOnly),
            QStringLiteral("Could not open serial port %1: %2").arg(portName, port.errorString()));

    QTextStream out(stdout);
    out << "Sending CHn_Si=<wavelength> over " << portName << "\n"
        << "Settings: " << baudRate << " baud, 8N1; " << channels << " channels x "
        << sensors << " sensors; " << interval << " ms per cycle. Press Ctrl+C to stop.\n";
    out.flush();

    QTimer timer;
    quint64 sent = 0;
    bool failed = false;
    QObject::connect(&port, &QSerialPort::errorOccurred, &app,
                     [&](QSerialPort::SerialPortError error) {
                         if (error == QSerialPort::NoError || failed)
                             return;
                         failed = true;
                         QTextStream(stderr) << "Serial port error: " << port.errorString() << "\n";
                         app.exit(1);
                     });
    QObject::connect(&timer, &QTimer::timeout, &app, [&] {
        const QByteArray cycle = makeCycle(channels, sensors, sent);
        if (port.write(cycle) != cycle.size()) {
            QTextStream(stderr) << "Serial write failed: " << port.errorString() << "\n";
            failed = true;
            timer.stop();
            app.exit(1);
            return;
        }
        ++sent;
        if (sent == 1 || sent % 50 == 0 || (count && sent == count)) {
            out << "Sent cycle " << sent << "\n";
            out.flush();
        }
        if (count && sent >= count) {
            timer.stop();
            while (port.bytesToWrite() > 0) {
                if (!port.waitForBytesWritten(1000) && port.bytesToWrite() > 0) {
                    QTextStream(stderr) << "Timed out writing the final serial cycle.\n";
                    failed = true;
                    app.exit(1);
                    return;
                }
            }
            app.quit();
        }
    });
    timer.start(interval);
    const int result = app.exec();
    port.close();
    return failed ? 1 : result;
}

} // namespace

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("SerialWavelengthSimulator"));

    QCommandLineParser cli;
    cli.setApplicationDescription(QStringLiteral("Send FOSD CHn_Si wavelength text over a serial port."));
    cli.addHelpOption();
    cli.addOption({"self-test", "Run the production serial decoder/parser self-test."});
    cli.addOption({"list-ports", "List available serial ports."});
    cli.addOption({"port", "Port to write, for example COM10.", "port"});
    cli.addOption({"baud", "Baud rate.", "baud", "115200"});
    cli.addOption({"channels", "Number of channels (1..255).", "channels", "1"});
    cli.addOption({"sensors", "Sensors per channel (1..255).", "sensors", "5"});
    cli.addOption({"interval", "Time between complete sweeps in milliseconds.", "ms", "100"});
    cli.addOption({"count", "Number of sweeps; 0 sends continuously.", "count", "0"});
    cli.process(app);

    try {
        if (cli.isSet("list-ports")) {
            printPorts();
            return 0;
        }
        if (cli.isSet("self-test"))
            return selfTest();
        return runSender(cli, app);
    } catch (const std::exception &error) {
        QTextStream(stderr) << "FAIL: " << error.what() << "\n";
        return 1;
    }
}

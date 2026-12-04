#include "ImuPoller.h"
#include "ModbusRtu.h"
#include <utility>

namespace fosd {
namespace protocol {
namespace detail {
namespace {
constexpr quint16 FirstQuaternionRegister = 0x0051;
constexpr quint16 QuaternionRegisterCount = 4;
}

ImuPoller::ImuPoller(QObject *parent) : QObject(parent), m_timer(this) {
    m_timer.setSingleShot(true);
    m_timer.setTimerType(Qt::PreciseTimer);
    connect(&m_timer, &QTimer::timeout, this, &ImuPoller::onTimer);
}

void ImuPoller::start(int baudRate, int replyTimeoutMs) {
    stop();
    if (baudRate <= 0 || replyTimeoutMs <= 0)
        return;
    // At 8N1 each character takes 10 bit periods. Round the 3.5-character
    // RTU gap up to whole milliseconds and allow at least 2 ms at high rates.
    m_gapMs = qMax(2, int((35000LL + baudRate - 1) / baudRate));
    m_replyTimeoutMs = replyTimeoutMs;
    m_timer.start(m_gapMs);
}

void ImuPoller::stop() {
    m_timer.stop();
    m_buffer.clear();
    m_round = core::ImuFrame{};
    m_address = core::ImuFirstAddress;
    m_validSamples = 0;
    m_waitingForReply = false;
}

void ImuPoller::receive(const QByteArray &bytes) {
    if (!m_waitingForReply)
        return;

    m_buffer.append(bytes);
    modbusRtu::HoldingRegisterReply reply;
    if (!modbusRtu::takeHoldingRegisterReply(m_buffer, m_address, QuaternionRegisterCount, reply))
        return;

    const quint8 address = m_address;
    QString error;
    if (reply.exception) {
        error = tr("Modbus exception 0x%1").arg(reply.exceptionCode, 2, 16, QLatin1Char('0'));
    } else {
        auto &sample = m_round.samples[address - core::ImuFirstAddress];
        bool nonzero = false;
        for (int i = 0; i < QuaternionRegisterCount; ++i) {
            const int raw = reply.registers[i];
            const int signedValue = raw < 0x8000 ? raw : raw - 0x10000;
            sample.quaternionWxyz[i] = signedValue / 32768.0;
            nonzero = nonzero || signedValue != 0;
        }
        if (nonzero) {
            sample.address = address;
            sample.receivedAtUtc = QDateTime::currentDateTimeUtc();
            ++m_validSamples;
            emit sampleReady(sample);
        } else {
            error = tr("Quaternion registers are all zero");
        }
    }
    finishRequest();
    if (!error.isEmpty())
        emit pollError(address, error);
}

void ImuPoller::onTimer() {
    if (m_waitingForReply) {
        const quint8 address = m_address;
        finishRequest();
        emit pollError(address, tr("Quaternion reply timed out"));
        return;
    }

    m_waitingForReply = true;
    m_timer.start(m_replyTimeoutMs);
    emit requestReady(modbusRtu::readHoldingRegisters(m_address, FirstQuaternionRegister,
                                                     QuaternionRegisterCount));
}

void ImuPoller::finishRequest() {
    m_waitingForReply = false;
    m_buffer.clear();
    m_timer.start(m_gapMs);
    if (m_address != core::ImuLastAddress) {
        ++m_address;
        return;
    }

    m_address = core::ImuFirstAddress;
    const bool complete = m_validSamples == core::ImuCount;
    m_validSamples = 0;
    core::ImuFrame frame = std::move(m_round);
    m_round = core::ImuFrame{};
    if (complete) {
        frame.sequence = ++m_sequence;
        emit frameReady(frame);
    }
}

} // namespace detail
} // namespace protocol
} // namespace fosd

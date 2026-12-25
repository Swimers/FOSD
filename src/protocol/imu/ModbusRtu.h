#pragma once

#include <QByteArray>
#include <QVector>

namespace fosd {
namespace protocol {
namespace modbusRtu {

// Encodes the RTU envelope for future register operations. The IMU acquisition
// session currently issues only read requests.
QByteArray encodeRequest(quint8 address, quint8 function, const QByteArray &payload);
QByteArray readHoldingRegisters(quint8 address, quint16 firstRegister, quint16 registerCount);
QByteArray writeSingleRegister(quint8 address, quint16 registerAddress, quint16 value);

struct HoldingRegisterReply {
    bool exception = false;
    quint8 exceptionCode = 0;
    QVector<quint16> registers;
};

// A read reply contains no register address. Decode against the single request
// in flight, retaining an incomplete candidate and discarding unrelated bytes.
bool takeHoldingRegisterReply(QByteArray &buffer, quint8 address, quint16 registerCount,
                              HoldingRegisterReply &reply);
bool takeWriteRegisterReply(QByteArray &buffer, quint8 address, quint16 registerAddress,
                            quint16 value, bool &exception, quint8 &exceptionCode);

} // namespace modbusRtu
} // namespace protocol
} // namespace fosd

#include "ModbusRtu.h"

namespace fosd {
namespace protocol {
namespace modbusRtu {
namespace {

constexpr quint8 ReadHoldingRegisters = 0x03;
constexpr quint8 ReadException = ReadHoldingRegisters | 0x80;
constexpr quint8 WriteSingleRegister = 0x06;

quint16 crc16(const QByteArray &bytes, int size) {
    quint16 crc = 0xffff;
    for (int i = 0; i < size; ++i) {
        crc ^= quint8(bytes.at(i));
        for (int bit = 0; bit < 8; ++bit)
            crc = (crc & 1) ? (crc >> 1) ^ 0xa001 : crc >> 1;
    }
    return crc;
}

void appendRegister(QByteArray &bytes, quint16 value) {
    bytes.append(char(value >> 8));
    bytes.append(char(value & 0xff));
}

bool validAddress(quint8 address) {
    return address >= 1 && address <= 247;
}

bool validRegisterCount(quint16 registerCount) {
    return registerCount >= 1 && registerCount <= 125;
}

} // namespace

QByteArray encodeRequest(quint8 address, quint8 function, const QByteArray &payload) {
    if (!validAddress(address) || function == 0 || function >= 0x80 || payload.size() > 252)
        return {};
    QByteArray bytes;
    bytes.reserve(payload.size() + 4);
    bytes.append(char(address));
    bytes.append(char(function));
    bytes.append(payload);
    const quint16 crc = crc16(bytes, bytes.size());
    bytes.append(char(crc & 0xff));
    bytes.append(char(crc >> 8));
    return bytes;
}

QByteArray readHoldingRegisters(quint8 address, quint16 firstRegister, quint16 registerCount) {
    if (!validRegisterCount(registerCount) || quint32(firstRegister) + registerCount > 0x10000)
        return {};
    QByteArray payload;
    appendRegister(payload, firstRegister);
    appendRegister(payload, registerCount);
    return encodeRequest(address, ReadHoldingRegisters, payload);
}

QByteArray writeSingleRegister(quint8 address, quint16 registerAddress, quint16 value) {
    QByteArray payload;
    appendRegister(payload, registerAddress);
    appendRegister(payload, value);
    return encodeRequest(address, WriteSingleRegister, payload);
}

bool takeHoldingRegisterReply(QByteArray &buffer, quint8 address, quint16 registerCount,
                              HoldingRegisterReply &reply) {
    if (!validAddress(address) || !validRegisterCount(registerCount))
        return false;

    int offset = 0;
    const int byteCount = 2 * registerCount;
    while ((offset = buffer.indexOf(char(address), offset)) >= 0) {
        const int remaining = buffer.size() - offset;
        if (remaining < 3)
            break;
        const quint8 function = quint8(buffer.at(offset + 1));
        const bool exception = function == ReadException;
        if (!exception &&
            (function != ReadHoldingRegisters || quint8(buffer.at(offset + 2)) != byteCount)) {
            ++offset;
            continue;
        }

        const int size = exception ? 5 : byteCount + 5;
        if (remaining < size)
            break;
        const QByteArray candidate = buffer.mid(offset, size);
        const quint16 wireCrc = quint8(candidate.at(size - 2)) |
                                (quint16(quint8(candidate.at(size - 1))) << 8);
        if (crc16(candidate, size - 2) != wireCrc) {
            ++offset;
            continue;
        }

        reply = HoldingRegisterReply{};
        reply.exception = exception;
        if (exception) {
            reply.exceptionCode = quint8(candidate.at(2));
        } else {
            reply.registers.reserve(registerCount);
            for (int i = 3; i < size - 2; i += 2)
                reply.registers.append((quint16(quint8(candidate.at(i))) << 8) |
                                       quint8(candidate.at(i + 1)));
        }
        buffer.remove(0, offset + size);
        return true;
    }

    if (offset < 0)
        buffer.clear();
    else
        buffer.remove(0, offset);
    return false;
}

bool takeWriteRegisterReply(QByteArray &buffer, quint8 address, quint16 registerAddress,
                            quint16 value, bool &exception, quint8 &exceptionCode) {
    exception = false;
    exceptionCode = 0;
    for (int offset = 0; offset + 5 <= buffer.size(); ++offset) {
        if (quint8(buffer.at(offset)) != address)
            continue;
        const quint8 function = quint8(buffer.at(offset + 1));
        const int size = function == (WriteSingleRegister | 0x80) ? 5 : 8;
        if (offset + size > buffer.size())
            break;
        const QByteArray candidate = buffer.mid(offset, size);
        if (crc16(candidate, size - 2) !=
            (quint16(quint8(candidate.at(size - 2))) |
             (quint16(quint8(candidate.at(size - 1))) << 8)))
            continue;
        if (function == (WriteSingleRegister | 0x80)) {
            exception = true;
            exceptionCode = quint8(candidate.at(2));
        } else if (function != WriteSingleRegister ||
                   quint8(candidate.at(2)) != quint8(registerAddress >> 8) ||
                   quint8(candidate.at(3)) != quint8(registerAddress) ||
                   quint8(candidate.at(4)) != quint8(value >> 8) ||
                   quint8(candidate.at(5)) != quint8(value)) {
            continue;
        }
        buffer.remove(0, offset + size);
        return true;
    }
    if (buffer.size() > 32)
        buffer.remove(0, buffer.size() - 32);
    return false;
}

} // namespace modbusRtu
} // namespace protocol
} // namespace fosd

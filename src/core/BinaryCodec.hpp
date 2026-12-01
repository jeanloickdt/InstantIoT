#pragma once
/**
 * ============================================================
 *  BinaryCodec.hpp — the binary frame codec (protocol 2.0, PROTOCOL-2.0.md)
 * ============================================================
 *
 * Protocol:
 *   AA | VER | LEN(2B LE) | DEV_COUNT | [DEV_LEN|DEV]×N
 *      | WID_LEN | WID | TYPE | EVENT | PAYLOAD | CRC8
 *
 * No sequence number — all supported transports
 * (TCP/WebSocket/BT RFCOMM/BT BLE/Serial) guarantee reliable
 * ordering without duplication. An application-level SEQ
 * would bring no robustness and caused drops after
 * app or device restart (desynchronized counters).
 *
 * In 2.0 the EVENT slot carries a signal's type tag (SIGNAL_TAG_*), and
 * 0 in a heartbeat.
 *
 * CRC-8/SMBUS poly=0x07
 * Strings: uint8 LEN + bytes
 * Floats : IEEE 754 little-endian
 *
 * Copyright (c) 2025 InstantIoT — MIT License
 * ============================================================
 */

#include <Arduino.h>
#include <string.h>
#include "../InstantIoTConfig.h"

namespace iiot {

// ============================================================
//  TYPE CODES — the 1.x widget types are gone: 2.0 only sends these two
// ============================================================

// Service frame: periodic heartbeat emitted by the device in
// TCP Server mode. The server receives → does not dispatch to apps,
// simply resets its soTimeout. Format: WID_LEN=0, TYPE=0xFE, EVENT=0,
// empty payload.
static const uint8_t TYPE_HEARTBEAT         = 0xFE;

// InstantIoT 2.0 — the value path.
static const uint8_t TYPE_SIGNAL            = 0x20;

// The value's type, carried in the EVENT slot of a signal frame.
static const uint8_t SIGNAL_TAG_BOOL        = 0x01;
static const uint8_t SIGNAL_TAG_INT         = 0x02;
static const uint8_t SIGNAL_TAG_FLOAT       = 0x03;
static const uint8_t SIGNAL_TAG_STRING      = 0x04;

/**
 * The tag's high bit: this value is a RESTORE, not a live write.
 *
 * The board reconnects and the server sends back its last value. The frame
 * is otherwise identical to what a finger just wrote — without this mark,
 * an `ISimpleButton(I5)` would fire at boot, with nobody having pressed.
 *
 * A state is restored, a gesture is not replayed. That whole difference
 * is what this bit carries.
 */
static const uint8_t SIGNAL_TAG_RESTORE     = 0x80;

// ============================================================
//  CRC-8/SMBUS poly=0x07
// ============================================================

static uint8_t crc8(const uint8_t* data, size_t len) {
    uint8_t crc = 0;
    for (size_t i = 0; i < len; i++) {
        crc ^= data[i];
        for (uint8_t b = 0; b < 8; b++) {
            crc = (crc & 0x80) ? (crc << 1) ^ 0x07 : crc << 1;
        }
    }
    return crc;
}

// ============================================================
//  PRIMITIVES — little-endian
// ============================================================

static void writeU16LE(uint8_t* buf, uint16_t val) {
    buf[0] = val & 0xFF;
    buf[1] = (val >> 8) & 0xFF;
}

static uint16_t readU16LE(const uint8_t* buf) {
    return (uint16_t)buf[0] | ((uint16_t)buf[1] << 8);
}

static void writeFloatLE(uint8_t* buf, float val) {
    uint32_t bits; memcpy(&bits, &val, 4);
    buf[0] = bits & 0xFF;
    buf[1] = (bits >> 8)  & 0xFF;
    buf[2] = (bits >> 16) & 0xFF;
    buf[3] = (bits >> 24) & 0xFF;
}

// ============================================================
//  BINARYCODEC
// ============================================================

class BinaryCodec {

    char _deviceId[32];

public:

    BinaryCodec() {
        _deviceId[0] = '\0';
    }

    // ============================================================
    //  ENCODE — HEARTBEAT
    // ============================================================

    /**
     * The heartbeat: nine bytes, always the same.
     *
     *   AA | 01 | LEN=4 | DEV_COUNT=0 | WID_LEN=0 | FE | EVENT=0 | CRC
     *
     * No device field — the relay knows the board from its token — and no
     * widget: the server only resets its timeout on it. Returns 0 if the
     * buffer is too small.
     */
    static size_t encodeHeartbeat(uint8_t* buffer, size_t bufferSize) {
        const uint8_t body[4] = { 0x00, 0x00, TYPE_HEARTBEAT, 0x00 };
        if (bufferSize < 9) return 0;
        buffer[0] = 0xAA;
        buffer[1] = 0x01;
        writeU16LE(buffer + 2, sizeof(body));
        memcpy(buffer + 4, body, sizeof(body));
        buffer[8] = crc8(body, sizeof(body));
        return 9;
    }

    // ============================================================
    //  ENCODE — SIGNAL (InstantIoT 2.0)
    // ============================================================

    /**
     * A SIGNAL frame: `InstantIoT.write(I0, 23.4)` on the wire.
     *
     * It rides the layout that already exists — a new TYPE code, exactly how
     * the heartbeat has always cohabited — so gesture frames are untouched and
     * the server's parser needs no fork.
     *
     *   AA | VER | LEN | DEV_COUNT=0 | WID_LEN=1 | addr | TYPE | TAG | value | CRC
     *
     * Two slots are reused rather than added: the address takes the WID field
     * on ONE byte, and the type tag takes the EVENT field. Zero extra byte, and
     * the whole frame is 14 bytes for a float against 19 for a named widget.
     *
     * The board never writes its own id here — DEV_COUNT is 0. The connection
     * is already authenticated by the device token, so repeating the identity
     * on every frame would buy nothing and cost bytes.
     */
    size_t encodeSignal(
        uint8_t* buffer,
        size_t bufferSize,
        uint8_t address,
        uint8_t typeTag,
        const uint8_t* payloadBytes = nullptr,
        size_t payloadLen = 0
    ) {
        uint8_t body[64];
        size_t b = 0;

        body[b++] = 0;          // DEV_COUNT — the relay knows the board
        body[b++] = 1;          // WID_LEN — the address is one byte
        body[b++] = address;
        body[b++] = TYPE_SIGNAL;
        body[b++] = typeTag;

        if (payloadBytes && payloadLen > 0) {
            if (b + payloadLen > sizeof(body)) return 0;
            memcpy(body + b, payloadBytes, payloadLen);
            b += payloadLen;
        }

        uint8_t crc = crc8(body, b);
        size_t frameSize = 4 + b + 1;
        if (frameSize > bufferSize) return 0;

        size_t pos = 0;
        buffer[pos++] = 0xAA;
        buffer[pos++] = 0x01;
        writeU16LE(buffer + pos, (uint16_t)b); pos += 2;
        memcpy(buffer + pos, body, b); pos += b;
        buffer[pos++] = crc;
        return pos;
    }

    // ============================================================
    //  DECODE — binary frame → DecodedMessage
    // ============================================================

    /**
     * A SIGNAL frame, read without the string machinery.
     *
     * `decode()` cannot be used for this: it reads the WID slot as a length-
     * prefixed string, and a signal puts a raw address byte there. `I0` would
     * be read as a zero-length string and `I4` would swallow the four bytes
     * behind it. So the address is read here, as the byte it is.
     *
     * Returns false for anything that is not a well-formed signal frame —
     * including every ordinary widget frame, which is what makes this usable
     * as the discriminator before the general decoder.
     */
    static bool decodeSignal(
        const uint8_t* buffer,
        size_t length,
        uint8_t& outAddress,
        uint8_t& outTag,
        const uint8_t*& outPayload,
        size_t& outPayloadLen,
        /**
         * True if the frame is a restore.
         *
         * Kept separate from `outTag`, which keeps its original meaning —
         * the value's type. Callers that only decode do not change a line;
         * only the one that must decide asks the question.
         */
        bool& outRestore
    ) {
        if (!buffer || length < 6) return false;
        if (buffer[0] != 0xAA || buffer[1] != 0x01) return false;

        uint16_t len = readU16LE(buffer + 2);
        if (length < (size_t)(4 + len + 1)) return false;

        // DEV_COUNT + WID_LEN + address + TYPE + TAG
        if (len < 5) return false;

        const uint8_t* body = buffer + 4;

        // Checked before the CRC so an ordinary widget frame is not charged
        // for a checksum its own decoder is about to compute again.
        if (body[0] != 0x00) return false;   // a signal carries no device list
        if (body[1] != 0x01) return false;   // the address is exactly one byte
        if (body[3] != TYPE_SIGNAL) return false;

        if (crc8(body, len) != body[len]) {
            IIOT_LOG("[Signal] CRC mismatch");
            return false;
        }

        outAddress    = body[2];
        outRestore    = (body[4] & SIGNAL_TAG_RESTORE) != 0;
        outTag        = body[4] & ~SIGNAL_TAG_RESTORE;
        outPayload    = body + 5;
        outPayloadLen = (size_t)len - 5;
        return true;
    }
};

} // namespace iiot
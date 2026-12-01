#pragma once
/**
 * ============================================================
 * 🔐 TlsClient_ESP32.hpp — TLS transport to InstantIoT Cloud
 * ============================================================
 *
 * The **TLS** variant of TcpClient_ESP32: the ESP32 joins a WiFi network
 * as a station, then opens an **encrypted (TLS)** connection to an
 * InstantIoT cloud server. The token and every frame travel encrypted —
 * never readable on the internet.
 *
 * Identical to the plaintext transport for everything else — handshake,
 * retry, backoff with jitter, the in-flight rule, the messages that stay
 * visible with debug off: all of it is [TcpSession]. What is here is only
 * what TLS adds: the trust settings, set before every attempt.
 *
 * Server verification (default): the Let's Encrypt roots (ISRG Root X1
 * and X2) are embedded, so the ESP32 checks the server's identity. For
 * hardware bring-up or debugging:
 *   - setCACert(pem) : supply your own root (self-hosted server).
 *   - setInsecure()  : encrypt WITHOUT verifying identity (not for
 *                      production — MITM is possible).
 *
 * On the server side, a TLS gateway (caddy-l4) terminates TLS on port
 * 9443 and forwards to the relay internally.
 *
 * Copyright (c) 2025 InstantIoT — MIT License
 * ============================================================
 */

#if !defined(ARDUINO_ARCH_ESP32) && !defined(ESP32)
#  error "TlsClient_ESP32.hpp requires ESP32"
#endif

#include <Arduino.h>
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <lwip/sockets.h>
#include "../TcpSession.hpp"
#include "WiFiReason_ESP32.hpp"
#include "../../certs/InstantIoT_LE_Roots.h"

// TLS handshake: bounds the negotiation time (seconds) so a silent
// connection cannot block the device's boot.
#ifndef INSTANTIOT_TLS_HANDSHAKE_TIMEOUT_S
  #define INSTANTIOT_TLS_HANDSHAKE_TIMEOUT_S 10
#endif

namespace iiot {

class TlsClient_ESP32 : public TcpSession {
public:

    // See the note in TcpClient_ESP32: the base only stores the reference.
    TlsClient_ESP32(
        const char* serverIp,
        uint16_t    serverPort,
        const char* token
    ) : TcpSession(sslClient_, serverIp, serverPort, token)
      , ssid_(nullptr)
      , pass_(nullptr)
      , caCert_(INSTANTIOT_LE_ROOT_CAS)  // validation par défaut (Let's Encrypt)
      , insecure_(false)
    {}

    // ============================================================
    // 🔑 WiFi credentials — called by the facade before begin()
    // ============================================================
    void setCredentials(const char* ssid, const char* pass) {
        ssid_ = ssid;
        pass_ = pass;
    }

    // ============================================================
    // 🔐 TLS trust — call BEFORE begin()
    // ============================================================
    //
    // setCACert: supply your own root (e.g. a self-hosted server with
    //   its own certificate). Replaces the Let's Encrypt roots.
    void setCACert(const char* pem) {
        caCert_   = pem;
        insecure_ = false;
    }

    // setInsecure: encrypts WITHOUT verifying the server's identity.
    //   ⚠️ MITM possible — bring-up/debugging only, not production.
    void setInsecure() {
        insecure_ = true;
    }

    // ============================================================
    // 🔎 GETTERS
    // ============================================================

    IPAddress getLocalIP()      const { return WiFi.localIP(); }
    bool      isWiFiConnected() const { return WiFi.status() == WL_CONNECTED; }

protected:

    bool linkUp() const override { return WiFi.status() == WL_CONNECTED; }

    /** The ONLY place that calls `WiFi.begin` — [TcpSession] guards it. */
    bool beginLink() override {
        listenForWiFiReasons();
        WiFi.mode(WIFI_STA);
        WiFi.begin(ssid_, pass_);
        return true;
    }

    /** Without `disconnect()` the next `begin()` hits the same error. */
    void endLinkAttempt() override { WiFi.disconnect(); }

    /**
     * The trust, set on EVERY attempt, before `connect()`: a reconnection
     * builds a fresh TLS context, and treating these as one-time calls is how
     * a transport reconnects into an unverified session.
     */
    void prepareClient() override {
        if (insecure_) {
            sslClient_.setInsecure();
            IIOT_LOG("[WiFiSecure] ⚠️ INSECURE mode — server identity NOT verified");
        } else {
            sslClient_.setCACert(caCert_);
        }
        sslClient_.setHandshakeTimeout(INSTANTIOT_TLS_HANDSHAKE_TIMEOUT_S);
        sslClient_.setTimeout(INSTANTIOT_TCP_CONNECT_TIMEOUT_MS);
    }

    /**
     * Keepalive: a dead server is noticed in about 30 s, not in minutes.
     * Probes start after 15 s of silence, every 5 s, 3 misses close.
     */
    void tuneSession() override {
        int on = 1, idle = 15, intv = 5, cnt = 3;
        sslClient_.setSocketOption(SOL_SOCKET, SO_KEEPALIVE, &on, sizeof(on));
        sslClient_.setOption(TCP_KEEPIDLE,  &idle);
        sslClient_.setOption(TCP_KEEPINTVL, &intv);
        sslClient_.setOption(TCP_KEEPCNT,   &cnt);
    }

    bool linkCredentialsReady() const override {
        if (ssid_ && pass_) return true;
        IIOT_LOG("[WiFiSecure] Missing WiFi credentials");
        return false;
    }

    /** The chip says WHY the WiFi failed, once per reason. See TcpClient_ESP32. */
    void onLinkDown() override { tellWiFiReason(); }
    void onLinkUp()   override { forgetWiFiReason(); }

private:
    const char* ssid_;
    const char* pass_;
    const char* caCert_;            // racine(s) de confiance (PEM)
    bool        insecure_;          // true = chiffre sans vérifier l'identité

    WiFiClientSecure sslClient_;
};

} // namespace iiot

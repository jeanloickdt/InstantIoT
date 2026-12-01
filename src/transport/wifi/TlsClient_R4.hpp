#pragma once
/**
 * ============================================================
 * 🔐 TlsClient_R4.hpp — TLS transport for the Uno R4 WiFi
 * ============================================================
 *
 * The TLS variant for the Uno R4 WiFi. TLS is performed by the on-board
 * ESP32-S3 modem through `WiFiSSLClient` (WiFiS3 library) — so the
 * RA4M1's SRAM is not the wall; the encryption lives on the modem.
 *
 *   - useDefaultCABundle() : use the CA bundle built into the modem
 *   - setCACert(pem) is kept for facade uniformity but is a no-op here.
 *
 * IMPORTANT: pass the **hostname** (not an IP) so that SNI and
 * certificate validation work.
 *
 * Everything else — handshake, retry, backoff with jitter, the in-flight
 * rule, the visible messages — is [TcpSession], and the WiFi half is the
 * same as [TcpClient_R4]: an IP before the link counts as up, and no
 * timeout on the client, ever.
 * ============================================================
 */

#if !defined(ARDUINO_UNOWIFIR4)
#  error "TlsClient_R4.hpp requires Arduino Uno R4 WiFi"
#endif

#include <Arduino.h>
#include <WiFiS3.h>
#include "../TcpSession.hpp"
#include "../../certs/InstantIoT_LE_Roots.h"

namespace iiot {

class TlsClient_R4 : public TcpSession {
public:

    // See the note in TcpClient_ESP32: the base only stores the reference.
    TlsClient_R4(
        const char* serverHost,
        uint16_t    serverPort,
        const char* token
    ) : TcpSession(sslClient_, serverHost, serverPort, token)
      , ssid_(nullptr)
      , pass_(nullptr)
      , caCert_(INSTANTIOT_LE_ROOT_X1)   // X1 SEULE : le modem WiFiS3 n'accepte
                                         // qu'un certificat, et X1+X2 concaténées
                                         // échouent chez lui.
                                         //
                                         // X1 n'est atteinte qu'au 4e certificat de
                                         // la chaîne — la X2 croisée par X1, que le
                                         // serveur envoie et qui expire en 2032. Le
                                         // R4 est la seule carte à en dépendre :
                                         // voir `certs/InstantIoT_LE_Roots.h`.
    {}

    void setCredentials(const char* ssid, const char* pass) {
        ssid_ = ssid;
        pass_ = pass;
    }

    // ----- Confiance TLS — appeler AVANT begin() -----
    void setCACert(const char* pem)  { caCert_ = pem; }        // racine maison
    void useDefaultCABundle()        { caCert_ = nullptr; }    // bundle du modem

    // ⚠️ No-op on the R4: WiFiSSLClient always validates the identity, there
    // is no "insecure" mode. Present for facade uniformity.
    void setInsecure() {
        IIOT_LOG("[WiFiR4Sec] setInsecure() ignored — the R4 always validates the certificate");
    }

    IPAddress getLocalIP()      const { return WiFi.localIP(); }
    bool      isWiFiConnected() const { return WiFi.status() == WL_CONNECTED; }

protected:

    /**
     * An IP, not just `WL_CONNECTED`: WiFiS3 announces the connection before
     * DHCP finishes, and going to TLS with 0.0.0.0 fails without explaining
     * anything.
     */
    bool linkUp() const override {
        return WiFi.status() == WL_CONNECTED
            && WiFi.localIP() != IPAddress(0, 0, 0, 0);
    }

    /** The ONLY place that calls `WiFi.begin` — [TcpSession] guards it. */
    bool beginLink() override {
        WiFi.begin(ssid_, pass_);
        return true;
    }

    /** Without `disconnect()` the next `begin()` hits the same error. */
    void endLinkAttempt() override { WiFi.disconnect(); }

    /**
     * The trust, before every attempt: embedded root(s), or the modem bundle
     * if nullptr.
     *
     * And NOTHING else — no `setConnectionTimeout()`: a non-zero timeout
     * switches connect() to the _CLIENTCONNECT modem command (temperamental)
     * instead of _CLIENTCONNECTNAME (WiFiS3's reliable path).
     */
    void prepareClient() override { sslClient_.setCACert(caCert_); }

    bool linkCredentialsReady() const override {
        if (!ssid_ || !pass_) {
            IIOT_LOG("[WiFiR4Sec] Missing WiFi credentials");
            return false;
        }
        if (WiFi.status() == WL_NO_MODULE) {
            IIOT_LOG("[WiFiR4Sec] WiFi module not found — check the ESP32-S3 firmware");
            return false;
        }
        return true;
    }

private:
    const char* ssid_;
    const char* pass_;
    const char* caCert_;

    WiFiSSLClient sslClient_;
};

} // namespace iiot

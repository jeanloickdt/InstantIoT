/*************************************************************
 * InstantIoT — a board that speaks MQTT
 *
 * Any MQTT client can join InstantIoT Cloud: this sketch uses PubSubClient,
 * the most common one on Arduino. From the InstantIoT library it only takes
 * the Let's Encrypt root certificates, to check it talks to the real server.
 *
 * What it does:
 *   - sends a temperature on signal I0 every 3 seconds;
 *   - turns the LED on or off when you flip signal I1 in the app.
 *
 * The rules, in short:
 *   - encrypted (TLS), port 8883; user name = the board token
 *     (the password is not read);
 *   - send a value:   topic "instantiot/I<n>", text "23.5", "42", "on"…
 *   - receive one:    subscribe to "instantiot/cmd/#",
 *                     each command arrives on "instantiot/cmd/I<n>".
 *
 * Replace before uploading:
 *   WIFI_SSID, WIFI_PASS   → your router
 *   DEVICE_TOKEN           → the token copied when you created the board
 *
 * Install first: Library Manager → "PubSubClient" (Nick O'Leary).
 * Boards: ESP32, Arduino UNO R4 WiFi.
 *************************************************************/

#if defined(ARDUINO_UNOWIFIR4)
  #include <WiFiS3.h>
#else
  #include <WiFi.h>
  #include <WiFiClientSecure.h>
#endif
#include <PubSubClient.h>
#include <InstantIoT.h>   // only for INSTANTIOT_LE_ROOT_CAS

const char* WIFI_SSID    = "MyWiFi";
const char* WIFI_PASS    = "MyPassword";
const char* DEVICE_TOKEN = "PASTE_TOKEN_HERE";

// The test server. At release: "instantiot.cloud", port 8883.
const char* MQTT_HOST = "api-dev.instantiot.io";
const int   MQTT_PORT = 18883;

#ifndef LED_BUILTIN
  #define LED_BUILTIN 2
#endif

#if defined(ARDUINO_UNOWIFIR4)
  WiFiSSLClient network;      // the encryption runs on the R4's Wi-Fi chip
#else
  WiFiClientSecure network;
#endif
PubSubClient mqtt(network);
unsigned long lastSend = 0;

// Called for every command the app sends to this board.
void onCommand(char* topic, byte* payload, unsigned int length) {
    String value;
    for (unsigned int i = 0; i < length; i++) value += (char)payload[i];
    Serial.print("command ");
    Serial.print(topic);
    Serial.print(" = ");
    Serial.println(value);

    if (String(topic) == "instantiot/cmd/I1") {
        digitalWrite(LED_BUILTIN, value == "1" ? HIGH : LOW);
    }
}

void connectMqtt() {
    Serial.print("MQTT: connecting… ");
    // Client id, user name (= token), password (not read).
    if (mqtt.connect("instantiot-board", DEVICE_TOKEN, "")) {
        Serial.println("connected");
        mqtt.subscribe("instantiot/cmd/#");
    } else {
        // 4 or 5 = the token is wrong; anything else = network, try again.
        Serial.print("failed, code ");
        Serial.println(mqtt.state());
    }
}

void setup() {
    Serial.begin(115200);
    pinMode(LED_BUILTIN, OUTPUT);

    WiFi.begin(WIFI_SSID, WIFI_PASS);
    Serial.print("WiFi: connecting");
    while (WiFi.status() != WL_CONNECTED) {
        delay(500);
        Serial.print(".");
    }
    Serial.println(" connected");

#if defined(ARDUINO_UNOWIFIR4)
    network.setCACert(INSTANTIOT_LE_ROOT_X1);    // this Wi-Fi chip takes one root only
#else
    network.setCACert(INSTANTIOT_LE_ROOT_CAS);
#endif
    mqtt.setServer(MQTT_HOST, MQTT_PORT);
    mqtt.setCallback(onCommand);
}

void loop() {
    if (!mqtt.connected()) {
        connectMqtt();
        if (!mqtt.connected()) { delay(5000); return; }
    }
    mqtt.loop();   // reads the commands and keeps the link alive

    if (millis() - lastSend >= 3000) {
        lastSend = millis();
        // Replace with your real sensor. Here, a value between 20 and 25.
        float temperature = 20.0 + random(0, 50) / 10.0;
        mqtt.publish("instantiot/I0", String(temperature, 1).c_str());
        Serial.print("sent I0 = ");
        Serial.println(temperature, 1);
    }
}

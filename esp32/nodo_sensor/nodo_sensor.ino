// PRACTICA 5 - EJERCICIO E2.1: ESP32 A (nodo sensor)
// Publicador MQTT de las medidas del sensor de llama del detector de incendios (P2-P4).
//
//   Tema:     aei/dat597/sensor/valor          (QoS 0, no retenido, ~1 mensaje/s)
//   Formato:  texto "1" o "0"
//   Escala:   deteccion de llama: 1 = llama detectada, 0 = sin llama
//
//   Sensor: salida DIGITAL DO del modulo de llama IR -> GPIO18 (HIGH = llama),
//   igual que en P4 (los pines analogicos accesibles son del ADC2, que no
//   funciona con el Wi-Fi activo). El umbral se ajusta con el potenciometro.
//
//   Reconexion: el Wi-Fi y el MQTT se recuperan solos sin bloquear el bucle
//   (reintento cada 5 s / 3 s). Identificador de cliente unico con la MAC.
//
// Credenciales: secrets.h (excluido por .gitignore). Ver secrets.example.h.

#include <WiFi.h>
#include <PubSubClient.h>
#include <esp_mac.h>

#include "secrets.h"

// ---------- Sensor ----------
const int PIN_FLAME_DO = 18;      // salida digital del modulo (HIGH = llama)

// ---------- MQTT ----------
const char *TEMA_SENSOR = "aei/dat597/sensor/valor";
const unsigned long PERIODO_MEDIDA_MS = 1000;
const unsigned long REINTENTO_WIFI_MS = 5000;
const unsigned long REINTENTO_MQTT_MS = 3000;

WiFiClient   clienteTcp;
PubSubClient mqtt(clienteTcp);
String       clientId;

unsigned long ultimaMedida = 0;
unsigned long ultimoIntentoWifi = 0;
unsigned long ultimoIntentoMqtt = 0;
bool          wifiAvisado = false;

// ---------- Lectura del sensor ----------
int leerSensor() {
  return digitalRead(PIN_FLAME_DO) == HIGH ? 1 : 0;   // 1 = llama, 0 = sin llama
}

// ---------- Wi-Fi ----------
void gestionarWifi() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!wifiAvisado) {
      wifiAvisado = true;
      Serial.printf("[WIFI] Conectado a '%s'  IP=%s  pasarela=%s  RSSI=%d dBm\n",
                    WIFI_SSID, WiFi.localIP().toString().c_str(),
                    WiFi.gatewayIP().toString().c_str(), WiFi.RSSI());
    }
    return;
  }
  if (wifiAvisado) {
    wifiAvisado = false;
    Serial.println("[WIFI] Conexion perdida");
  }
  if (millis() - ultimoIntentoWifi >= REINTENTO_WIFI_MS || ultimoIntentoWifi == 0) {
    ultimoIntentoWifi = millis();
    Serial.printf("[WIFI] Conectando a '%s'...\n", WIFI_SSID);
    WiFi.disconnect();
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  }
}

// ---------- MQTT ----------
void gestionarMqtt() {
  if (!wifiAvisado) return;               // primero el Wi-Fi, luego el MQTT
  if (mqtt.connected()) {
    mqtt.loop();
    return;
  }
  if (millis() - ultimoIntentoMqtt < REINTENTO_MQTT_MS && ultimoIntentoMqtt != 0) return;
  ultimoIntentoMqtt = millis();

  Serial.printf("[MQTT] Conectando a %s:%d como '%s' (id=%s)... ",
                MQTT_HOST, MQTT_PORT, MQTT_USER, clientId.c_str());
  if (mqtt.connect(clientId.c_str(), MQTT_USER, MQTT_PASSWORD)) {
    Serial.println("OK");
  } else {
    // -2 = no hay conexion TCP (IP/puerto/red), 4 = usuario o clave incorrectos, 5 = no autorizado
    Serial.printf("FALLO (estado=%d), reintento en %lu s\n", mqtt.state(), REINTENTO_MQTT_MS / 1000);
  }
}

// ---------- Programa principal ----------
void setup() {
  Serial.begin(115200);
  delay(300);
  pinMode(PIN_FLAME_DO, INPUT);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);   // MAC de fabrica (eFuse): valida antes de arrancar el Wi-Fi
  char id[40];
  snprintf(id, sizeof(id), "aei-dat597-sensor-%02X%02X%02X", mac[3], mac[4], mac[5]);
  clientId = id;

  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setKeepAlive(15);

  Serial.println();
  Serial.println("===== P5 - ESP32 A: nodo sensor MQTT =====");
  Serial.printf("Sensor: DO GPIO18 | Tema: %s | Valores: 1 = llama, 0 = sin llama\n", TEMA_SENSOR);
}

void loop() {
  gestionarWifi();
  gestionarMqtt();

  if (millis() - ultimaMedida >= PERIODO_MEDIDA_MS) {
    ultimaMedida = millis();
    int valor = leerSensor();
    const char *payload = valor ? "1" : "0";

    bool ok = mqtt.connected() && mqtt.publish(TEMA_SENSOR, payload);
    Serial.printf("[MEDIDA] %s | PUBLISH %s '%s' -> %s\n",
                  valor ? "LLAMA (1)" : "sin llama (0)", TEMA_SENSOR, payload,
                  ok ? "OK" : (mqtt.connected() ? "ERROR" : "SIN CONEXION"));
  }
}

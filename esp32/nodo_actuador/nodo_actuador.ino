// PRACTICA 5 - EJERCICIOS E2.2 y E2.3: ESP32 B (nodo actuador)
// Suscriptor MQTT de las medidas + alarma fisica del detector de incendios (P2-P4).
//
//   Actuador: LED rojo (GPIO22) + zumbador (GPIO19, PWM) = alarma; LED verde (GPIO23) = reposo.
//
//   Temas:
//     aei/dat597/sensor/valor      SUSCRIBE  "1" = llama, "0" = sin llama
//     aei/dat597/actuador/orden    SUSCRIBE  "0" | "1" | "AUTO"
//     aei/dat597/actuador/estado   PUBLICA   "0" | "1"  estado FISICO aplicado (retenido)
//     aei/dat597/actuador/modo     PUBLICA   "AUTO" | "MANUAL"                 (retenido)
//
//   Modo AUTO (condicion de P2): medida 1 (llama) -> alarma 1; medida 0 -> alarma 0.
//   Modo MANUAL: las ordenes "0"/"1" fijan la alarma y se conservan; las nuevas
//     medidas se muestran pero NO cambian el actuador. "AUTO" vuelve al modo
//     automatico y reevalua con la ultima medida valida.
//   Mensajes no validos (medida distinta de "0"/"1", orden desconocida):
//     se ignoran, se informa por Serial y el actuador no cambia.
//
//   Reconexion: Wi-Fi y MQTT se recuperan solos; al reconectar se vuelve a
//   suscribir y se republica el estado y el modo.
//
// Credenciales: secrets.h (excluido por .gitignore). Ver secrets.example.h.

#include <WiFi.h>
#include <PubSubClient.h>
#include <esp_mac.h>

#include "secrets.h"

// ---------- Pines ----------
const int PIN_LED_RED   = 22;
const int PIN_LED_GREEN = 23;
const int PIN_BUZZER    = 19;
const int PWM_CANAL     = 0;
const int PWM_RESOLUCION = 8;

// ---------- MQTT ----------
const char *TEMA_SENSOR = "aei/dat597/sensor/valor";
const char *TEMA_ORDEN  = "aei/dat597/actuador/orden";
const char *TEMA_ESTADO = "aei/dat597/actuador/estado";
const char *TEMA_MODO   = "aei/dat597/actuador/modo";
const unsigned long REINTENTO_WIFI_MS = 5000;
const unsigned long REINTENTO_MQTT_MS = 3000;

WiFiClient   clienteTcp;
PubSubClient mqtt(clienteTcp);
String       clientId;

// ---------- Estado ----------
enum Modo { MODO_AUTO, MODO_MANUAL };
Modo modo = MODO_AUTO;
bool alarmaActiva = false;
int  ultimaMedida = -1;          // -1 = aun no se ha recibido ninguna medida valida

unsigned long ultimoIntentoWifi = 0;
unsigned long ultimoIntentoMqtt = 0;
unsigned long ultimoCambioTono = 0;
bool tonoAlto = false;
bool wifiAvisado = false;

const char *textoModo() { return modo == MODO_AUTO ? "AUTO" : "MANUAL"; }

// ---------- Actuador (alarma) ----------
void sonarTono(int freq) {
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
  ledcWriteTone(PIN_BUZZER, freq);
#else
  ledcWriteTone(PWM_CANAL, freq);
#endif
}

void silenciarBuzzer() {
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
  ledcWrite(PIN_BUZZER, 0);
#else
  ledcWrite(PWM_CANAL, 0);
#endif
}

// Publica el estado FISICO y el modo (retenidos: openHAB los recibe al conectarse)
void publicarEstado() {
  if (!mqtt.connected()) return;
  const char *est = alarmaActiva ? "1" : "0";
  bool ok1 = mqtt.publish(TEMA_ESTADO, est, true);
  bool ok2 = mqtt.publish(TEMA_MODO, textoModo(), true);
  Serial.printf("[MQTT] PUBLISH %s '%s' (%s), %s '%s' (%s)\n",
                TEMA_ESTADO, est, ok1 ? "OK" : "ERROR",
                TEMA_MODO, textoModo(), ok2 ? "OK" : "ERROR");
}

// Aplica el estado a los pines y lo confirma por MQTT
void aplicarAlarma(bool activar, const char *motivo) {
  bool cambia = (activar != alarmaActiva);
  alarmaActiva = activar;
  if (activar) {
    digitalWrite(PIN_LED_GREEN, LOW);
  } else {
    silenciarBuzzer();
    digitalWrite(PIN_LED_RED, LOW);
    digitalWrite(PIN_LED_GREEN, HIGH);
  }
  Serial.printf("[ACCION] %s -> alarma %s%s [modo %s]\n", motivo,
                activar ? "ACTIVADA (1)" : "DESACTIVADA (0)",
                cambia ? "" : " (sin cambios)", textoModo());
  publicarEstado();
}

// Sirena no bloqueante (alterna 2500/800 Hz cada 100 ms, como en P3/P4)
void actualizarSirena() {
  if (!alarmaActiva) return;
  if (millis() - ultimoCambioTono >= 100) {
    ultimoCambioTono = millis();
    tonoAlto = !tonoAlto;
    digitalWrite(PIN_LED_RED, tonoAlto ? HIGH : LOW);
    sonarTono(tonoAlto ? 2500 : 800);
  }
}

// ---------- Logica de control ----------
void evaluarAutomatico(int llama) {
  if (llama == 1) {
    Serial.println("[COND] medida = 1 -> FUEGO: la alarma debe estar ACTIVADA");
    if (!alarmaActiva) aplicarAlarma(true, "AUTO: llama detectada");
  } else {
    Serial.println("[COND] medida = 0 -> sin fuego: la alarma debe estar DESACTIVADA");
    if (alarmaActiva) aplicarAlarma(false, "AUTO: sin llama");
  }
}

void procesarMedida(const String &txt) {
  if (txt != "0" && txt != "1") {
    Serial.printf("[SENSOR] Medida NO valida '%s' (se esperaba 0 o 1) -> ignorada\n", txt.c_str());
    return;
  }
  int v = (txt == "1") ? 1 : 0;
  ultimaMedida = v;
  Serial.printf("[SENSOR] Recibido %d (%s)\n", v, v ? "llama" : "sin llama");
  if (modo == MODO_AUTO) {
    evaluarAutomatico(v);
  } else {
    Serial.printf("[COND] Modo MANUAL: la medida no cambia el actuador (alarma=%d)\n", alarmaActiva);
  }
}

void procesarOrden(String txt) {
  txt.toUpperCase();
  Serial.printf("[ORDEN] Recibida '%s'\n", txt.c_str());
  if (txt == "0" || txt == "1") {
    modo = MODO_MANUAL;
    aplicarAlarma(txt == "1", "Orden MANUAL");
  } else if (txt == "AUTO") {
    modo = MODO_AUTO;
    Serial.println("[ORDEN] Vuelta a modo AUTO");
    bool antes = alarmaActiva;
    if (ultimaMedida >= 0) {
      evaluarAutomatico(ultimaMedida);   // si cambia la alarma, aplicarAlarma() ya publica
    }
    if (alarmaActiva == antes) publicarEstado();   // confirma el modo AUTO aunque el actuador no cambie
  } else {
    Serial.printf("[ORDEN] Orden NO reconocida '%s' -> ignorada (validas: 0, 1, AUTO)\n", txt.c_str());
    publicarEstado();   // reafirma el estado real
  }
}

void alRecibir(char *tema, byte *payload, unsigned int len) {
  String txt;
  txt.reserve(len);
  for (unsigned int i = 0; i < len; i++) txt += (char)payload[i];
  txt.trim();
  Serial.printf("[MQTT] <- %s '%s'\n", tema, txt.c_str());

  if (strcmp(tema, TEMA_SENSOR) == 0)      procesarMedida(txt);
  else if (strcmp(tema, TEMA_ORDEN) == 0)  procesarOrden(txt);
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
    Serial.println("[WIFI] Conexion perdida (la alarma conserva su estado)");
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
    bool s1 = mqtt.subscribe(TEMA_SENSOR, 0);
    bool s2 = mqtt.subscribe(TEMA_ORDEN, 1);
    Serial.printf("[MQTT] SUBSCRIBE %s (%s), %s (%s)\n",
                  TEMA_SENSOR, s1 ? "OK" : "ERROR", TEMA_ORDEN, s2 ? "OK" : "ERROR");
    publicarEstado();
  } else {
    // -2 = no hay conexion TCP (IP/puerto/red), 4 = usuario o clave incorrectos, 5 = no autorizado
    Serial.printf("FALLO (estado=%d), reintento en %lu s\n", mqtt.state(), REINTENTO_MQTT_MS / 1000);
  }
}

// ---------- Programa principal ----------
void setup() {
  Serial.begin(115200);
  delay(300);

  pinMode(PIN_LED_RED, OUTPUT);
  pinMode(PIN_LED_GREEN, OUTPUT);
#if ESP_ARDUINO_VERSION >= ESP_ARDUINO_VERSION_VAL(3, 0, 0)
  ledcAttach(PIN_BUZZER, 2000, PWM_RESOLUCION);
#else
  ledcSetup(PWM_CANAL, 2000, PWM_RESOLUCION);
  ledcAttachPin(PIN_BUZZER, PWM_CANAL);
#endif
  silenciarBuzzer();
  digitalWrite(PIN_LED_RED, LOW);
  digitalWrite(PIN_LED_GREEN, HIGH);

  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);

  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_STA);   // MAC de fabrica (eFuse): valida antes de arrancar el Wi-Fi
  char id[40];
  snprintf(id, sizeof(id), "aei-dat597-actuador-%02X%02X%02X", mac[3], mac[4], mac[5]);
  clientId = id;

  mqtt.setServer(MQTT_HOST, MQTT_PORT);
  mqtt.setCallback(alRecibir);
  mqtt.setKeepAlive(15);

  Serial.println();
  Serial.println("===== P5 - ESP32 B: nodo actuador MQTT =====");
  Serial.println("AUTO: llama (1) -> alarma ON, sin llama (0) -> OFF | Ordenes: 0, 1, AUTO");
}

void loop() {
  gestionarWifi();
  gestionarMqtt();
  actualizarSirena();
}

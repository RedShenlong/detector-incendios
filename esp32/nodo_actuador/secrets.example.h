// Plantilla de credenciales del NODO ACTUADOR (ESP32 B). SI se sube al repositorio.
// Copiar como "secrets.h" en esta carpeta y rellenar. secrets.h NO se sube (.gitignore).
#pragma once

// Red Wi-Fi local (2,4 GHz)
#define WIFI_SSID      "nombre-de-la-red"
#define WIFI_PASSWORD  "clave-wifi"

// Broker Mosquitto: IP del ORDENADOR en esa red (no la IP interna de Docker)
#define MQTT_HOST      "192.168.1.10"
#define MQTT_PORT      1883

// Usuario MQTT de este nodo (creado con mosquitto_passwd)
#define MQTT_USER      "actuador"
#define MQTT_PASSWORD  "clave-mqtt-actuador"

# Detector de incendios con MQTT

Un ESP32 detecta la llama y otro hace sonar la alarma. En medio, un broker con permisos mínimos, un panel
de control y un histórico. Todo en local, sin nube. La historia completa, con capturas, está en
[redshenlong.com/incendios](https://redshenlong.com/incendios).

![Panel de openHAB con la llama detectada y la alarma activada](docs/panel.png)

* **ESP32 A** lee el sensor de llama y publica una medida por segundo.
* **ESP32 B** decide, mueve la alarma y confirma lo que ha hecho. Si falla el panel, la alarma sigue funcionando.
* **openHAB** enseña el estado, manda órdenes y guarda el histórico en **InfluxDB**.
* **Mosquitto** solo deja a cada cliente publicar y leer lo suyo. Hay ocho pruebas en `docker/pruebas_acl.sh`.

Práctica de Arquitectura de Entornos Inteligentes (Universidad de Almería), por Diego Amador Talib.

> **Limitación:** MQTT va con contraseña, pero sin TLS. Vale para una red local de pruebas. Para usarlo
> en serio, lo siguiente sería cifrar el puerto 8883 con una CA propia.

## Temas

| Tema (`aei/dat597/...`) | Publica | Valores |
|---|---|---|
| `sensor/valor` | ESP32 A (`sensor`) | `1` llama / `0` sin llama |
| `actuador/orden` | openHAB (`openhab`) | `0`, `1`, `AUTO` |
| `actuador/estado` | ESP32 B (`actuador`) | `1`/`0` estado físico (retenido) |
| `actuador/modo` | ESP32 B (`actuador`) | `AUTO`/`MANUAL` (retenido) |

## Archivos que NO están en el repositorio (crearlos en local)

| Archivo | Plantilla | Contenido |
|---|---|---|
| `docker/.env` | `docker/.env.example` | Credenciales iniciales y token de administrador de InfluxDB |
| `docker/mosquitto/config/passwd` | – | Usuarios MQTT (se genera con `mosquitto_passwd`) |
| `docker/openhab/conf/services/influxdb.cfg` | `influxdb.cfg.example` | Token de openHAB para InfluxDB |
| `esp32/nodo_*/secrets.h` | `secrets.example.h` | Wi-Fi, IP del ordenador y usuario MQTT |

## Puesta en marcha

```bash
git clone https://github.com/RedShenlong/detector-incendios.git
cd detector-incendios/docker

# 1. Variables de InfluxDB
cp .env.example .env            # editar la contraseña y poner un token: openssl rand -hex 32

# 2. Usuarios MQTT (pide cada contraseña; -c solo en el primero porque crea el archivo)
docker run --rm -it -v "$PWD/mosquitto/config:/mosquitto/config" eclipse-mosquitto:2.1.2-alpine \
  mosquitto_passwd -c /mosquitto/config/passwd sensor
docker run --rm -it -v "$PWD/mosquitto/config:/mosquitto/config" eclipse-mosquitto:2.1.2-alpine \
  mosquitto_passwd /mosquitto/config/passwd actuador
docker run --rm -it -v "$PWD/mosquitto/config:/mosquitto/config" eclipse-mosquitto:2.1.2-alpine \
  mosquitto_passwd /mosquitto/config/passwd openhab

# Mosquitto 2.x avisa si passwd/acl son legibles por todos: dárselos a su usuario (uid 1883)
sudo chown 1883:1883 mosquitto/config/passwd mosquitto/config/acl
sudo chmod 0600 mosquitto/config/passwd mosquitto/config/acl

# 3. Arrancar
docker compose up -d
docker compose ps
docker compose logs --tail=50 mosquitto
```

4. **InfluxDB** (`http://IP:8086`): en *Load Data → API Tokens* crea un token con lectura y escritura solo en el bucket `openhab` y pégalo en `openhab/conf/services/influxdb.cfg`.
5. **openHAB** (`http://IP:8080`): crea el usuario administrador. Los complementos (MQTT, InfluxDB, Map, Basic UI) se instalan solos desde `addons.cfg`. Crea en la interfaz el *Bridge* MQTT con el ID **`mosquitto`** (`mqtt:broker:mosquitto`), host `mosquitto`, puerto `1883` y usuario `openhab`. La contraseña queda en el volumen, no en Git. El *Thing*, los *Items*, el *sitemap* y la persistencia se cargan desde `openhab/conf/`.
   Panel: `http://IP:8080/basicui/app?sitemap=aei`
6. **ESP32**: copia `secrets.example.h` como `secrets.h` en cada nodo, rellénalo (`MQTT_HOST` = IP del ordenador en la Wi-Fi, no la IP de Docker) y súbelo con PlatformIO (`pio run -t upload -t monitor`).

## Pruebas de ACL

```bash
./pruebas_acl.sh IP      # pide las 3 contraseñas, usa MQTT v5 + QoS 1 (RC 135 = denegado)
docker compose logs -f mosquitto | grep -E "prueba-acl|Denied"
```

## Parar

`docker compose down` conserva los datos (volúmenes con nombre). `docker compose down -v` **borra** el histórico y la configuración de InfluxDB y openHAB.

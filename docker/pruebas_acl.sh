#!/usr/bin/env bash
# ============================================================
# P5 - AEI (E5.2): pruebas de autorizacion (ACL) de Mosquitto
# Uso:  ./pruebas_acl.sh [IP_BROKER]        (por defecto 192.168.1.10)
# Las contrasenas se piden por teclado y no se muestran ni se guardan.
#
# Se usa MQTT v5 + QoS 1: el PUBACK incluye un codigo de motivo
#   RC 0   -> publicacion aceptada
#   RC 135 -> "Not authorized" (denegada por la ACL)
# ============================================================
H="${1:-192.168.1.10}"
B="aei/dat597"

read -s -p "Contraseña de sensor:   " PS; echo
read -s -p "Contraseña de actuador: " PA; echo
read -s -p "Contraseña de openhab:  " PO; echo

n=0
titulo() { n=$((n+1)); echo; echo "=== Prueba $n: $1"; echo "    Esperado: $2"; }

# Publica con QoS 1 y muestra solo el codigo de respuesta del broker
pub() {  # usuario clave tema mensaje
  local out rc
  out=$(mosquitto_pub -V mqttv5 -q 1 -d -h "$H" -u "$1" -P "$2" -i "prueba-acl-$1" -t "$3" -m "$4" 2>&1)
  # Linea original del broker (PUBACK) y avisos del cliente, tal cual
  echo "$out" | grep -iE "received (PUBACK|CONNACK)|warning|error|refused" | sed 's/^/    broker> /'
  rc=$(echo "$out" | grep -o "received PUBACK.*" | grep -oE "RC:? ?[0-9]+" | grep -oE "[0-9]+$")
  if   [ "$rc" = 0 ];  then echo "    Obtenido: RC=0 -> PUBLICACIÓN ACEPTADA"
  elif [ -n "$rc" ];   then echo "    Obtenido: RC=$rc -> PUBLICACIÓN DENEGADA (no se entrega a los suscriptores)"
  else                      echo "    Obtenido: ver respuesta del broker arriba"; fi
}

titulo "sensor PUBLICA en $B/sensor/valor"          "permitido"
pub sensor "$PS" "$B/sensor/valor" "0"

titulo "sensor PUBLICA en $B/actuador/orden"        "DENEGADO (el sensor no puede dar órdenes)"
pub sensor "$PS" "$B/actuador/orden" "1"

titulo "actuador SE SUSCRIBE a $B/sensor/valor"     "permitido (recibe una medida real)"
m=$(mosquitto_sub -h "$H" -u actuador -P "$PA" -i prueba-acl-actuador-sub -t "$B/sensor/valor" -C 1 -W 5 -v 2>&1)
[ -n "$m" ] && echo "    Obtenido: recibido '$m' -> SUSCRIPCIÓN ACEPTADA" || echo "    Obtenido: no se recibió nada en 5 s"

titulo "actuador PUBLICA un valor FALSO en $B/sensor/valor" "DENEGADO (no puede falsificar medidas)"
pub actuador "$PA" "$B/sensor/valor" "1"

titulo "openhab PUBLICA en $B/actuador/orden"       "permitido"
pub openhab "$PO" "$B/actuador/orden" "AUTO"

titulo "openhab PUBLICA en $B/sensor/valor"         "DENEGADO (no puede alterar las medidas)"
pub openhab "$PO" "$B/sensor/valor" "1"

titulo "cliente SIN credenciales se conecta"        "DENEGADO (conexión rechazada)"
echo "    Obtenido: $(mosquitto_pub -h "$H" -i prueba-acl-anonimo -t "$B/sensor/valor" -m 1 2>&1 | head -1)"

titulo "sensor con contraseña INCORRECTA"           "DENEGADO (conexión rechazada)"
echo "    Obtenido: $(mosquitto_pub -h "$H" -u sensor -P clave-incorrecta -i prueba-acl-mala -t "$B/sensor/valor" -m 1 2>&1 | head -1)"

unset PS PA PO
echo

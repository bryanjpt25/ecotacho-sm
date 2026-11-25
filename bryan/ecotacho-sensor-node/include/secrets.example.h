#pragma once
// Copia este archivo como include/secrets.h y completa tus datos.
// secrets.h está en .gitignore: NO lo subas (el repo es público).
#define ECO_WIFI_SSID "nombre_de_tu_red_2.4GHz"
#define ECO_WIFI_PASS "clave_de_tu_wifi"
#define ECO_MQTT_HOST "192.168.1.50"   // IP de la laptop con "docker compose up" (reserva esa IP en el router)
#define ECO_MQTT_PORT 1883
#define ECO_MQTT_USER "ecotacho"       // el MQTT_USER de tu .env
#define ECO_MQTT_PASS "cambia_esto"    // el MQTT_PASSWORD de tu .env
#define ECO_TACHO_ID "tacho-unmsm-01"  // el mismo id en el nodo de visión y en el de sensores

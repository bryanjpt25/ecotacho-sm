# Simulador de nodos EcoTacho SM

Publica por MQTT, con el formato de `docs/contratos.md`, lo que enviarían los dos nodos del tacho:
telemetría, eventos de visión, eventos de peso y estado (con LWT). Sirve para probar el backend y el
dashboard sin hardware y como respaldo **declarado** en la demo.

Los mensajes salen con `tacho_id = tacho-sim-01`, así que **no se mezclan** con los del tacho real y el
dashboard muestra el aviso permanente «DATOS SIMULADOS».

## Uso

```
docker compose --profile sim up simulador                       # con Docker
docker compose --profile sim run --rm simulador python /sim/simulador.py --broker mosquitto --velocidad 4
python tools/simulador/simulador.py --broker localhost          # sin Docker (pip install paho-mqtt)
```

Opciones útiles: `--velocidad 4` (acelera el tiempo), `--max-depositos 20`, `--manual` (emula el Plan B),
`--semilla 1` (secuencia reproducible), `--tacho tacho-sim-02`.

Qué genera: depósitos (visión -> peso -> visión «vacío»), alguna visión sin peso, algún peso sin visión,
clases `no_seguro`, vaciados del tacho (delta negativo) y la alerta de llenado cuando el volumen sube de 85 %.

Para verlo en el dashboard: <http://localhost:3000/?tacho=tacho-sim-01>

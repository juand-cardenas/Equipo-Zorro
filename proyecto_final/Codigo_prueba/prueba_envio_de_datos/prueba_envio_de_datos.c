#include <stdio.h>
#include <stdint.h>
#include "pico/stdlib.h"
#include "wifi_nodered.h"

// 1. Configuración de destino Node-RED (igual a tu ejemplo)
#define NODERED_HOST   "192.168.247.213"
#define NODERED_PORT   1880
#define NODERED_PATH   "/datos-pico"

#define INTERVALO_MS   10000  // 10 s para probar rápido (cambia a 60000 para 1 min)

// Genera una fecha/hora simulada avanzando desde 2026-12-09 14:00:00
static void obtener_fecha_simulada(char *buf, size_t len) {
    uint32_t seg_transcurridos = to_ms_since_boot(get_absolute_time()) / 1000u;
    uint32_t seg_dia = (14u * 3600u) + seg_transcurridos;

    unsigned hh = (seg_dia / 3600u) % 24u;
    unsigned mm = (seg_dia / 60u) % 60u;
    unsigned ss = seg_dia % 60u;

    snprintf(buf, len, "2026-12-09 %02u:%02u:%02u", hh, mm, ss);
}

int main(void) {
    stdio_init_all();
    sleep_ms(3000); // Tiempo para abrir el monitor serie USB

    printf("=== Prueba de envio Wi-Fi -> Node-RED ===\n");

    // 2. Conectar Wi-Fi (si es la primera vez, levanta el AP "PicoW-Meteo")
    if (!wifi_nodered_init(NODERED_HOST, NODERED_PORT, NODERED_PATH)) {
        printf("Error critico inicializando Wi-Fi.\n");
        while (true) {
            sleep_ms(1000);
        }
    }

    // 3. Bucle de envío de datos simulados
    while (true) {
        char fecha[24];
        obtener_fecha_simulada(fecha, sizeof(fecha));

        float temperatura = 24.8f;
        int humedad = 65;

        char json_payload[128];
        snprintf(json_payload, sizeof(json_payload),
                 "{\"temperatura\":%.1f,\"humedad\":%d,\"fecha\":\"%s\"}",
                 temperatura, humedad, fecha);

        printf("Enviando: %s\n", json_payload);

        bool ok = wifi_nodered_send_json(json_payload);
        if (ok) {
            printf("Resultado: Enviado OK (HTTP 2xx)\n\n");
        } else {
            printf("Resultado: Error al enviar\n\n");
        }

        sleep_ms(INTERVALO_MS);
    }
}
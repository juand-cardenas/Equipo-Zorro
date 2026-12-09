#ifndef WIFI_NODERED_H
#define WIFI_NODERED_H

#include <stdbool.h>

// Inicializa el chip Wi-Fi, intenta conectar con credenciales en Flash
// o levanta el Portal Cautivo (AP) si no hay red válida.
// Devuelve true si logró conectarse, false si ocurrió un error de inicialización.
bool wifi_nodered_init(const char *server_host, int server_port, const char *endpoint_path);

// Devuelve true si la Pico W tiene enlace Wi-Fi e IP activa en modo STA.
bool wifi_nodered_is_connected(void);

// Envía un string en formato JSON mediante HTTP POST a Node-RED.
// Reintenta reconectar el Wi-Fi si se cayó el enlace.
// Devuelve true si el servidor respondió con código HTTP 2xx.
bool wifi_nodered_send_json(const char *json_payload);

// Borra las credenciales guardadas en Flash y reinicia la Pico W.
void wifi_nodered_reset_credentials(void);

#endif // WIFI_NODERED_H
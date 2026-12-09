/**
 * @file wifi_nodered.h
 * @brief Interfaz del módulo de conectividad Wi-Fi, portal cautivo y envío HTTP POST a Node-RED.
 *
 * @details Proporciona las funciones públicas para inicializar el transceptor CYW43 de la
 * Raspberry Pi Pico W, gestionar credenciales persistentes en memoria Flash mediante un portal
 * cautivo (AP) y transmitir cargas útiles en formato JSON hacia un servidor Node-RED.
 *
 * @project Meteoro (Estación Meteorológica)
 * @course Electrónica Digital III
 * @institution Facultad de Ingeniería - Programa de Ingeniería Electrónica, Universidad de Antioquia
 * @date 9 de septiembre de 2026
 * @authors
 * - Juan Diego Carrera Quintero
 * - Daniel Eduardo Lopez Rodriguez
 * - Juan David Cardenas Lozano
 * - Brahiam Gomez Murillo
 */

#ifndef WIFI_NODERED_H
#define WIFI_NODERED_H

#include <stdbool.h>

/**
 * @brief Inicializa el chip Wi-Fi, conecta con credenciales en Flash o inicia el Portal Cautivo.
 *
 * @details Configura la arquitectura CYW43 y verifica si existen credenciales válidas almacenadas
 * en la memoria Flash. Si las encuentra, intenta conectarse en modo estación (STA). De lo contrario,
 * levanta un punto de acceso (AP) con portal cautivo para su configuración.
 *
 * @param[in] server_host Dirección IP o nombre de dominio del servidor Node-RED.
 * @param[in] server_port Puerto TCP del servidor Node-RED (por ejemplo, 1880).
 * @param[in] endpoint_path Ruta del endpoint HTTP donde se recibirán los datos (por ejemplo, "/meteo").
 * @return true Si logró conectarse exitosamente a la red Wi-Fi en modo STA.
 * @return false Si ocurrió un error de inicialización del hardware Wi-Fi.
 */
bool wifi_nodered_init(const char *server_host, int server_port, const char *endpoint_path);

/**
 * @brief Verifica si la Raspberry Pi Pico W tiene enlace Wi-Fi activo en modo estación (STA).
 *
 * @return true Si el módulo CYW43 está inicializado y posee enlace de red e IP activa.
 * @return false Si el módulo no está inicializado o no hay conexión activa.
 */
bool wifi_nodered_is_connected(void);

/**
 * @brief Envía una cadena en formato JSON mediante una petición HTTP POST a Node-RED.
 *
 * @details Comprueba el estado de la conexión Wi-Fi (intentando reconectar si se perdió el enlace),
 * resuelve el host por DNS si es necesario y realiza una transacción TCP/HTTP POST.
 *
 * @param[in] json_payload Cadena de texto terminada en nulo con el cuerpo JSON a transmitir.
 * @return true Si el servidor respondió con un código de estado HTTP 2xx.
 * @return false Si falló la conexión, la resolución DNS, el envío TCP o expiró el tiempo de espera.
 */
bool wifi_nodered_send_json(const char *json_payload);

/**
 * @brief Borra las credenciales Wi-Fi almacenadas en Flash y reinicia la Raspberry Pi Pico W.
 *
 * @details Desinicializa el controlador CYW43, borra el sector de memoria Flash asignado a las
 * credenciales de forma segura y fuerza un reinicio por hardware mediante el Watchdog.
 */
void wifi_nodered_reset_credentials(void);

#endif // WIFI_NODERED_H
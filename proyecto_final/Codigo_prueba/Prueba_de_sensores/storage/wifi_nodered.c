/**
 * @file wifi_nodered.c
 * @brief Implementación de conectividad Wi-Fi, portal cautivo DNS/HTTP, almacenamiento en Flash y cliente HTTP POST.
 *
 * @details Gestiona el ciclo completo de red en la Raspberry Pi Pico W usando lwIP y Pico SDK 2.x:
 * lectura/escritura segura en memoria Flash, servidor DHCP/DNS/HTTP para configuración mediante
 * portal cautivo, conexión en modo estación (STA) y envío de telemetría JSON hacia Node-RED.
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

#include "wifi_nodered.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "pico/stdlib.h"
#include "pico/cyw43_arch.h"
#include "pico/flash.h"
#include "hardware/flash.h"
#include "hardware/watchdog.h"

#include "lwip/tcp.h"
#include "lwip/udp.h"
#include "lwip/dns.h"
#include "lwip/ip_addr.h"
#include "dhcpserver.h"

// ============================================================================
// CONFIGURACIÓN DE FLASH Y CONSTANTES
// ============================================================================

/** @brief Desplazamiento del último sector de Flash reservado para credenciales Wi-Fi. */
#define FLASH_TARGET_OFFSET (PICO_FLASH_SIZE_BYTES - FLASH_SECTOR_SIZE)

/** @brief Número mágico ("WIFI" en ASCII) para validar la integridad de las credenciales en Flash. */
#define WIFI_MAGIC_NUMBER   0x57494649u // "WIFI"

/** @brief Nombre de red (SSID) del punto de acceso del portal cautivo. */
#define AP_SSID             "PicoW-Meteo"

/** @brief Contraseña WPA2 del punto de acceso del portal cautivo. */
#define AP_PASS             "12345678"

/** @brief Tamaño máximo del búfer de recepción HTTP en modo punto de acceso. */
#define AP_RX_BUF_SIZE      1024

/** @brief Tamaño máximo del búfer para construir la petición HTTP POST saliente. */
#define HTTP_REQ_BUF_SIZE   1536

/** @brief Tiempo máximo de espera (en milisegundos) para la resolución DNS. */
#define DNS_TIMEOUT_MS      5000

/** @brief Tiempo máximo de espera (en milisegundos) para la respuesta HTTP de Node-RED. */
#define HTTP_TIMEOUT_MS     10000

/** @brief Tiempo máximo de permanencia en el portal cautivo (5 min) si ya existían credenciales previas. */
#define PORTAL_TIMEOUT_MS   300000u     // 5 minutos si ya había red guardada

/**
 * @struct wifi_creds_t
 * @brief Estructura persistente para almacenar credenciales Wi-Fi en memoria Flash.
 */
typedef struct {
    uint32_t magic; /**< Firma de validación (@ref WIFI_MAGIC_NUMBER). */
    char ssid[64];  /**< Nombre de la red Wi-Fi (SSID) terminado en nulo. */
    char pass[64];  /**< Contraseña de la red Wi-Fi terminada en nulo. */
} wifi_creds_t;

_Static_assert(sizeof(wifi_creds_t) <= FLASH_PAGE_SIZE, "wifi_creds_t excede FLASH_PAGE_SIZE");

// ============================================================================
// ESTADO INTERNO DEL MÓDULO
// ============================================================================

/** @brief Host o dirección IP del servidor Node-RED destino. */
static char g_server_host[128];

/** @brief Puerto TCP del servidor Node-RED destino. */
static int  g_server_port = 1880;

/** @brief Ruta URL del endpoint HTTP en Node-RED. */
static char g_endpoint_path[128];

/** @brief Indica si el subsistema inalámbrico CYW43 ha sido inicializado. */
static bool g_cyw43_ready = false;

/** @brief Credenciales Wi-Fi activas cargadas desde Flash. */
static wifi_creds_t g_active_creds;

/** @brief Indica si existen credenciales válidas cargadas en @ref g_active_creds. */
static bool g_has_active_creds = false;

/** @brief Bandera volátil que señala la recepción de nuevas credenciales desde el portal cautivo. */
static volatile bool g_creds_received = false;

/** @brief Credenciales temporales recibidas del formulario web antes de escribirse en Flash. */
static wifi_creds_t g_pending_creds;

// ============================================================================
// HTML Y RESPUESTAS DEL PORTAL CAUTIVO
// ============================================================================

/** @brief Respuesta HTTP 200 con la página HTML del formulario de configuración Wi-Fi. */
static const char PORTAL_HTML[] =
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: text/html; charset=utf-8\r\n"
    "Connection: close\r\n\r\n"
    "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
    "<title>Configurar Pico W</title></head>"
    "<body style='font-family:sans-serif;max-width:400px;margin:40px auto;padding:20px;'>"
    "<h2>Configurar Wi-Fi</h2>"
    "<form method='POST' action='/save'>"
    "<label>Nombre de Red (SSID):</label><br>"
    "<input type='text' name='ssid' maxlength='63' style='width:100%;padding:8px;margin:8px 0;box-sizing:border-box;' required><br>"
    "<label>Contraseña (dejar vacía si es abierta):</label><br>"
    "<input type='password' name='pass' maxlength='63' style='width:100%;padding:8px;margin:8px 0;box-sizing:border-box;'><br>"
    "<button type='submit' style='width:100%;padding:10px;background:#007bff;color:white;border:none;margin-top:10px;'>Guardar y Conectar</button>"
    "</form></body></html>";

/** @brief Respuesta HTTP 200 de confirmación tras guardar las credenciales Wi-Fi. */
static const char SAVED_HTML[] =
    "HTTP/1.1 200 OK\r\n"
    "Content-Type: text/html; charset=utf-8\r\n"
    "Connection: close\r\n\r\n"
    "<!DOCTYPE html><html><body style='font-family:sans-serif;text-align:center;margin-top:50px;'>"
    "<h2>¡Datos guardados!</h2>"
    "<p>La Pico W se está reiniciando para conectarse a tu red...</p>"
    "</body></html>";

/** @brief Respuesta HTTP 302 para redirigir las sondas de portal cautivo hacia 192.168.4.1. */
static const char REDIRECT_HTTP[] =
    "HTTP/1.1 302 Found\r\n"
    "Location: http://192.168.4.1/\r\n"
    "Content-Length: 0\r\n"
    "Connection: close\r\n\r\n";

// ============================================================================
// 1. MEMORIA FLASH SEGURA (PICO SDK 2.x)
// ============================================================================

/**
 * @brief Lee y valida las credenciales Wi-Fi almacenadas en la memoria Flash mapeada (XIP).
 *
 * @param[out] creds Puntero a la estructura donde se copiarán las credenciales válidas.
 * @return true Si el número mágico coincide y el SSID no está vacío.
 * @return false Si no hay credenciales válidas almacenadas.
 */
static bool load_credentials(wifi_creds_t *creds) {
    const wifi_creds_t *flash_data = (const wifi_creds_t *)(XIP_BASE + FLASH_TARGET_OFFSET);
    if (flash_data->magic == WIFI_MAGIC_NUMBER && flash_data->ssid[0] != '\0') {
        memcpy(creds, flash_data, sizeof(wifi_creds_t));
        creds->ssid[sizeof(creds->ssid) - 1] = '\0';
        creds->pass[sizeof(creds->pass) - 1] = '\0';
        return true;
    }
    return false;
}

/**
 * @brief Callback ejecutado de forma segura para borrar y programar una página en Flash.
 *
 * @param[in] param Puntero al búfer alineado de tamaño @c FLASH_PAGE_SIZE a escribir.
 */
static void flash_program_cb(void *param) {
    const uint8_t *buffer = (const uint8_t *)param;
    flash_range_erase(FLASH_TARGET_OFFSET, FLASH_SECTOR_SIZE);
    flash_range_program(FLASH_TARGET_OFFSET, buffer, FLASH_PAGE_SIZE);
}

/**
 * @brief Callback ejecutado de forma segura para borrar el sector de credenciales en Flash.
 *
 * @param[in] param Parámetro no utilizado.
 */
static void flash_erase_cb(void *param) {
    (void)param;
    flash_range_erase(FLASH_TARGET_OFFSET, FLASH_SECTOR_SIZE);
}

/**
 * @brief Almacena las credenciales Wi-Fi en Flash utilizando @c flash_safe_execute.
 *
 * @param[in] creds Puntero a las credenciales que se desean persistir.
 */
static void save_credentials_safe(const wifi_creds_t *creds) {
    uint8_t buffer[FLASH_PAGE_SIZE];
    memset(buffer, 0xFF, sizeof(buffer));
    memcpy(buffer, creds, sizeof(wifi_creds_t));

    // Ejecutar escritura segura fuera de contexto de interrupción/lwIP
    flash_safe_execute(flash_program_cb, buffer, UINT32_MAX);
}

void wifi_nodered_reset_credentials(void) {
    if (g_cyw43_ready) {
        cyw43_arch_deinit();
        g_cyw43_ready = false;
    }
    flash_safe_execute(flash_erase_cb, NULL, UINT32_MAX);
    watchdog_reboot(0, 0, 100);
    while (true) {
        tight_loop_contents();
    }
}

// ============================================================================
// 2. UTILIDADES HTTP Y FORMULARIOS
// ============================================================================

/**
 * @brief Decodifica una cadena en formato URL-encoded (application/x-www-form-urlencoded).
 *
 * @param[out] dst Búfer de destino para la cadena decodificada.
 * @param[in] src Cadena de origen codificada.
 * @param[in] max_len Tamaño máximo del búfer de destino incluyendo el terminador nulo.
 */
static void url_decode(char *dst, const char *src, size_t max_len) {
    size_t i = 0;
    while (*src && i < max_len - 1) {
        if (*src == '+') {
            dst[i++] = ' ';
            src++;
        } else if (*src == '%' && isxdigit((unsigned char)src[1]) && isxdigit((unsigned char)src[2])) {
            char hex[3] = { src[1], src[2], '\0' };
            dst[i++] = (char)strtol(hex, NULL, 16);
            src += 3;
        } else {
            dst[i++] = *src++;
        }
    }
    dst[i] = '\0';
}

/**
 * @brief Extrae el valor crudo de un campo específico dentro del cuerpo de un formulario POST.
 *
 * @param[in] body Cuerpo de la petición HTTP POST.
 * @param[in] key Nombre de la clave seguida de '=' (por ejemplo, "ssid=").
 * @param[out] out Búfer donde se almacenará el valor extraído.
 * @param[in] out_size Capacidad máxima del búfer @p out.
 */
static void extract_form_field(const char *body, const char *key, char *out, size_t out_size) {
    out[0] = '\0';
    size_t key_len = strlen(key);
    const char *p = body;

    while (p && *p) {
        if (strncmp(p, key, key_len) == 0) {
            p += key_len;
            size_t len = 0;
            while (p[len] && p[len] != '&' && p[len] != '\r' && p[len] != '\n') {
                len++;
            }
            if (len >= out_size) {
                len = out_size - 1;
            }
            memcpy(out, p, len);
            out[len] = '\0';
            return;
        }
        p = strchr(p, '&');
        if (p) {
            p++;
        }
    }
}

/**
 * @brief Analiza las cabeceras HTTP para obtener el valor numérico de Content-Length.
 *
 * @param[in] headers Puntero al inicio de las cabeceras HTTP.
 * @param[in] hdr_len Longitud total del bloque de cabeceras.
 * @return Valor entero de Content-Length, o 0 si no está presente.
 */
static int parse_content_length(const char *headers, size_t hdr_len) {
    const char *needle = "content-length:";
    size_t nlen = strlen(needle);

    for (size_t i = 0; i + nlen < hdr_len; i++) {
        size_t j = 0;
        while (j < nlen && tolower((unsigned char)headers[i + j]) == needle[j]) {
            j++;
        }
        if (j == nlen) {
            const char *val = headers + i + nlen;
            while (*val == ' ' || *val == '\t') {
                val++;
            }
            return atoi(val);
        }
    }
    return 0;
}

// ============================================================================
// 3. SERVIDOR DNS CAUTIVO (UDP PUERTO 53 -> 192.168.4.1)
// ============================================================================

/**
 * @brief Callback UDP de lwIP que responde todas las consultas DNS tipo A apuntando a 192.168.4.1.
 *
 * @param[in] arg Argumento de usuario (no utilizado).
 * @param[in] pcb Bloque de control de protocolo UDP.
 * @param[in] p Búfer de paquete recibido con la consulta DNS.
 * @param[in] addr Dirección IP del cliente que realizó la consulta.
 * @param[in] port Puerto UDP origen del cliente.
 */
static void captive_dns_recv(void *arg, struct udp_pcb *pcb, struct pbuf *p,
                             const ip_addr_t *addr, u16_t port) {
    (void)arg;
    if (!p) {
        return;
    }

    if (p->tot_len >= 12 && p->tot_len <= 512) {
        uint8_t req[512];
        uint8_t resp[528];
        u16_t req_len = pbuf_copy_partial(p, req, p->tot_len, 0);

        // Solo responder consultas estándar (QR == 0) con al menos 1 pregunta
        uint16_t qdcount = (uint16_t)((req[4] << 8) | req[5]);
        if ((req[2] & 0x80) == 0 && qdcount >= 1) {
            // Localizar el final de la primera pregunta (QNAME + QTYPE + QCLASS)
            size_t idx = 12;
            while (idx < req_len && req[idx] != 0) {
                if ((req[idx] & 0xC0) == 0xC0) {
                    idx += 2;
                    break;
                }
                idx += (size_t)req[idx] + 1;
            }
            if (idx < req_len && req[idx] == 0) {
                idx++;
            }

            if (idx + 4 <= req_len) {
                uint16_t qtype = (uint16_t)((req[idx] << 8) | req[idx + 1]);
                idx += 4; // Incluye QTYPE y QCLASS

                memcpy(resp, req, idx);
                resp[2] = 0x81; // Response + Recursion Desired
                resp[3] = 0x80; // Recursion Available + No Error
                resp[4] = 0x00;
                resp[5] = 0x01; // QDCOUNT = 1
                resp[8] = 0x00;
                resp[9] = 0x00; // NSCOUNT = 0
                resp[10] = 0x00;
                resp[11] = 0x00; // ARCOUNT = 0

                size_t resp_len = idx;
                if (qtype == 1 || qtype == 255) { // Tipo A o ANY
                    resp[6] = 0x00;
                    resp[7] = 0x01; // ANCOUNT = 1
                    const uint8_t answer[16] = {
                        0xC0, 0x0C,             // Puntero al nombre en offset 12
                        0x00, 0x01,             // TYPE = A
                        0x00, 0x01,             // CLASS = IN
                        0x00, 0x00, 0x00, 0x3C, // TTL = 60s
                        0x00, 0x04,             // RDLENGTH = 4
                        192, 168, 4, 1          // IP del AP
                    };
                    memcpy(resp + resp_len, answer, sizeof(answer));
                    resp_len += sizeof(answer);
                } else {
                    // Responder NODATA para consultas AAAA (IPv6) u otras
                    resp[6] = 0x00;
                    resp[7] = 0x00;
                }

                struct pbuf *out = pbuf_alloc(PBUF_TRANSPORT, (u16_t)resp_len, PBUF_RAM);
                if (out) {
                    pbuf_take(out, resp, (u16_t)resp_len);
                    udp_sendto(pcb, out, addr, port);
                    pbuf_free(out);
                }
            }
        }
    }

    pbuf_free(p);
}

// ============================================================================
// 4. SERVIDOR HTTP DEL PORTAL CAUTIVO (SOPORTA POST FRAGMENTADO)
// ============================================================================

/**
 * @struct ap_conn_t
 * @brief Contexto de estado para una conexión TCP entrante en el servidor HTTP del portal cautivo.
 */
typedef struct {
    char buf[AP_RX_BUF_SIZE]; /**< Búfer de acumulación para cabeceras y cuerpo HTTP. */
    size_t len;               /**< Cantidad de bytes acumulados actualmente en @ref buf. */
    bool response_sent;       /**< Indica si ya se encoló la respuesta HTTP al cliente. */
} ap_conn_t;

/**
 * @brief Cierra de manera limpia una conexión TCP del portal cautivo y libera su contexto.
 *
 * @param[in,out] tpcb Bloque de control de protocolo TCP de lwIP.
 * @param[in,out] conn Estructura de estado de la conexión a liberar.
 */
static void ap_close_conn(struct tcp_pcb *tpcb, ap_conn_t *conn) {
    if (tpcb) {
        tcp_arg(tpcb, NULL);
        tcp_recv(tpcb, NULL);
        tcp_sent(tpcb, NULL);
        tcp_err(tpcb, NULL);
        tcp_poll(tpcb, NULL, 0);
        if (tcp_close(tpcb) != ERR_OK) {
            tcp_abort(tpcb);
        }
    }
    if (conn) {
        free(conn);
    }
}

/**
 * @brief Callback TCP invocado cuando los datos enviados al cliente han sido confirmados (ACK).
 *
 * @param[in] arg Puntero al contexto @ref ap_conn_t.
 * @param[in,out] tpcb Bloque de control de protocolo TCP.
 * @param[in] len Cantidad de bytes confirmados.
 * @return Código de estado lwIP (@c ERR_OK).
 */
static err_t ap_http_sent(void *arg, struct tcp_pcb *tpcb, u16_t len) {
    (void)len;
    ap_conn_t *conn = (ap_conn_t *)arg;
    if (conn && conn->response_sent && tcp_sndqueuelen(tpcb) == 0) {
        ap_close_conn(tpcb, conn);
    }
    return ERR_OK;
}

/**
 * @brief Callback TCP invocado ante un error fatal o reinicio abrupto de la conexión.
 *
 * @param[in] arg Puntero al contexto @ref ap_conn_t.
 * @param[in] err Código de error reportado por lwIP.
 */
static void ap_http_err(void *arg, err_t err) {
    (void)err;
    ap_conn_t *conn = (ap_conn_t *)arg;
    if (conn) {
        free(conn);
    }
}

/**
 * @brief Callback periódico TCP para cerrar conexiones inactivas del portal cautivo.
 *
 * @param[in] arg Puntero al contexto @ref ap_conn_t.
 * @param[in,out] tpcb Bloque de control de protocolo TCP.
 * @return Código de estado lwIP (@c ERR_OK).
 */
static err_t ap_http_poll(void *arg, struct tcp_pcb *tpcb) {
    ap_conn_t *conn = (ap_conn_t *)arg;
    ap_close_conn(tpcb, conn);
    return ERR_OK;
}

/**
 * @brief Callback de recepción TCP que procesa peticiones GET y POST fragmentadas del portal cautivo.
 *
 * @param[in] arg Puntero al contexto @ref ap_conn_t.
 * @param[in,out] tpcb Bloque de control de protocolo TCP.
 * @param[in] p Búfer de paquete recibido (NULL si el cliente cerró la conexión).
 * @param[in] err Código de error de recepción de lwIP.
 * @return Código de estado lwIP (@c ERR_OK).
 */
static err_t ap_http_recv(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err) {
    ap_conn_t *conn = (ap_conn_t *)arg;
    if (!conn) {
        if (p) {
            tcp_recved(tpcb, p->tot_len);
            pbuf_free(p);
        }
        tcp_close(tpcb);
        return ERR_OK;
    }

    if (!p || err != ERR_OK) {
        if (p) {
            pbuf_free(p);
        }
        ap_close_conn(tpcb, conn);
        return ERR_OK;
    }

    size_t space = (AP_RX_BUF_SIZE - 1) - conn->len;
    size_t to_copy = p->tot_len < space ? p->tot_len : space;
    if (to_copy > 0) {
        pbuf_copy_partial(p, conn->buf + conn->len, (u16_t)to_copy, 0);
        conn->len += to_copy;
        conn->buf[conn->len] = '\0';
    }

    tcp_recved(tpcb, p->tot_len);
    pbuf_free(p);

    if (conn->response_sent) {
        return ERR_OK;
    }

    char *hdr_end = strstr(conn->buf, "\r\n\r\n");
    if (!hdr_end) {
        if (conn->len >= AP_RX_BUF_SIZE - 1) {
            ap_close_conn(tpcb, conn);
        }
        return ERR_OK;
    }

    size_t hdr_len = (size_t)(hdr_end - conn->buf);
    char *body = hdr_end + 4;
    size_t body_len = conn->len - (size_t)(body - conn->buf);

    if (strncmp(conn->buf, "POST /save", 10) == 0) {
        int content_len = parse_content_length(conn->buf, hdr_len);
        if (content_len > 0 && (int)body_len < content_len && conn->len < AP_RX_BUF_SIZE - 1) {
            // Esperar el siguiente paquete TCP con el cuerpo del formulario
            return ERR_OK;
        }

        char raw_ssid[128] = {0};
        char raw_pass[128] = {0};
        extract_form_field(body, "ssid=", raw_ssid, sizeof(raw_ssid));
        extract_form_field(body, "pass=", raw_pass, sizeof(raw_pass));

        wifi_creds_t parsed;
        memset(&parsed, 0, sizeof(parsed));
        parsed.magic = WIFI_MAGIC_NUMBER;
        url_decode(parsed.ssid, raw_ssid, sizeof(parsed.ssid));
        url_decode(parsed.pass, raw_pass, sizeof(parsed.pass));

        if (parsed.ssid[0] != '\0') {
            g_pending_creds = parsed;
            g_creds_received = true;
            tcp_write(tpcb, SAVED_HTML, sizeof(SAVED_HTML) - 1, TCP_WRITE_FLAG_COPY);
        } else {
            tcp_write(tpcb, PORTAL_HTML, sizeof(PORTAL_HTML) - 1, TCP_WRITE_FLAG_COPY);
        }
    } else if (strncmp(conn->buf, "GET / ", 6) == 0 || strncmp(conn->buf, "GET /?", 6) == 0) {
        tcp_write(tpcb, PORTAL_HTML, sizeof(PORTAL_HTML) - 1, TCP_WRITE_FLAG_COPY);
    } else {
        // Redirige peticiones de detección cautiva de Android/iOS/Windows
        tcp_write(tpcb, REDIRECT_HTTP, sizeof(REDIRECT_HTTP) - 1, TCP_WRITE_FLAG_COPY);
    }

    conn->response_sent = true;
    tcp_output(tpcb);
    return ERR_OK;
}

/**
 * @brief Callback de aceptación TCP para nuevas conexiones entrantes al servidor HTTP del AP.
 *
 * @param[in] arg Argumento de usuario (no utilizado).
 * @param[in,out] newpcb Nuevo bloque de control de protocolo TCP asignado al cliente.
 * @param[in] err Código de estado de aceptación de lwIP.
 * @return @c ERR_OK si se aceptó correctamente, o código de error lwIP en caso contrario.
 */
static err_t ap_http_accept(void *arg, struct tcp_pcb *newpcb, err_t err) {
    (void)arg;
    if (err != ERR_OK || !newpcb) {
        return ERR_VAL;
    }

    ap_conn_t *conn = (ap_conn_t *)calloc(1, sizeof(ap_conn_t));
    if (!conn) {
        tcp_abort(newpcb);
        return ERR_ABRT;
    }

    tcp_arg(newpcb, conn);
    tcp_recv(newpcb, ap_http_recv);
    tcp_sent(newpcb, ap_http_sent);
    tcp_err(newpcb, ap_http_err);
    tcp_poll(newpcb, ap_http_poll, 8); // ~4 segundos de inactividad
    return ERR_OK;
}

/**
 * @brief Levanta el modo Punto de Acceso (AP) con servidores DHCP, DNS cautivo y HTTP.
 *
 * @details Bloquea la ejecución hasta que el usuario ingrese nuevas credenciales mediante la
 * interfaz web o hasta que expire @ref PORTAL_TIMEOUT_MS (si ya existía una red guardada).
 * Al finalizar, guarda las credenciales en Flash si se recibieron y reinicia el sistema.
 *
 * @param[in] has_saved_creds Indica si existían credenciales previas para habilitar el timeout.
 */
static void start_captive_portal(bool has_saved_creds) {
    printf("[WiFi] Iniciando Punto de Acceso: %s (clave: %s)\n", AP_SSID, AP_PASS);
    cyw43_arch_enable_ap_mode(AP_SSID, AP_PASS, CYW43_AUTH_WPA2_AES_PSK);

    ip4_addr_t gw, mask;
    IP4_ADDR(&gw, 192, 168, 4, 1);
    IP4_ADDR(&mask, 255, 255, 255, 0);

    dhcp_server_t dhcp_server;
    struct udp_pcb *dns_pcb = NULL;
    struct tcp_pcb *http_pcb = NULL;

    cyw43_arch_lwip_begin();
    dhcp_server_init(&dhcp_server, &gw, &mask);

    dns_pcb = udp_new_ip_type(IPADDR_TYPE_ANY);
    if (dns_pcb && udp_bind(dns_pcb, IP_ANY_TYPE, 53) == ERR_OK) {
        udp_recv(dns_pcb, captive_dns_recv, NULL);
    }

    struct tcp_pcb *raw_pcb = tcp_new_ip_type(IPADDR_TYPE_ANY);
    if (raw_pcb && tcp_bind(raw_pcb, IP_ANY_TYPE, 80) == ERR_OK) {
        http_pcb = tcp_listen_with_backlog(raw_pcb, 4);
        if (http_pcb) {
            tcp_accept(http_pcb, ap_http_accept);
        }
    }
    cyw43_arch_lwip_end();

    printf("[WiFi] Conéctate a '%s' y abre http://192.168.4.1\n", AP_SSID);

    absolute_time_t start_time = get_absolute_time();
    while (!g_creds_received) {
        sleep_ms(100);
        if (has_saved_creds &&
            absolute_time_diff_us(start_time, get_absolute_time()) > ((int64_t)PORTAL_TIMEOUT_MS * 1000)) {
            printf("[WiFi] Timeout del portal. Reiniciando para reintentar red guardada...\n");
            break;
        }
    }

    // Dar tiempo a que el navegador reciba la página SAVED_HTML
    if (g_creds_received) {
        sleep_ms(1000);
    }

    cyw43_arch_lwip_begin();
    if (http_pcb) tcp_close(http_pcb);
    if (dns_pcb) udp_remove(dns_pcb);
    dhcp_server_deinit(&dhcp_server);
    cyw43_arch_lwip_end();

    cyw43_arch_deinit();
    g_cyw43_ready = false;

    if (g_creds_received) {
        printf("[WiFi] Guardando SSID '%s' en Flash...\n", g_pending_creds.ssid);
        save_credentials_safe(&g_pending_creds);
    }

    watchdog_reboot(0, 0, 100);
    while (true) {
        tight_loop_contents();
    }
}

// ============================================================================
// 5. CONEXIÓN STA Y RECONEXIÓN
// ============================================================================

/**
 * @brief Intenta conectar la Pico W a un punto de acceso Wi-Fi en modo estación (STA).
 *
 * @param[in] creds Credenciales Wi-Fi (SSID y contraseña) a utilizar.
 * @param[in] attempts Número máximo de intentos de conexión antes de desistir.
 * @return true Si se estableció la conexión y se obtuvo dirección IP.
 * @return false Si fallaron todos los intentos de conexión.
 */
static bool connect_sta(const wifi_creds_t *creds, int attempts) {
    uint32_t auth = (creds->pass[0] == '\0') ? CYW43_AUTH_OPEN : CYW43_AUTH_WPA2_MIXED_PSK;

    for (int i = 1; i <= attempts; i++) {
        printf("[WiFi] Conectando a '%s' (intento %d/%d)...\n", creds->ssid, i, attempts);
        int res = cyw43_arch_wifi_connect_timeout_ms(creds->ssid, creds->pass, auth, 15000);
        if (res == 0) {
            printf("[WiFi] Conectado. IP: %s\n", ip4addr_ntoa(netif_ip4_addr(netif_default)));
            return true;
        }
        printf("[WiFi] Error de conexión (%d).\n", res);
        sleep_ms(1000);
    }
    return false;
}

bool wifi_nodered_init(const char *server_host, int server_port, const char *endpoint_path) {
    snprintf(g_server_host, sizeof(g_server_host), "%s", server_host);
    g_server_port = server_port;
    snprintf(g_endpoint_path, sizeof(g_endpoint_path), "%s", endpoint_path);

    if (!g_cyw43_ready) {
        if (cyw43_arch_init() != 0) {
            printf("[WiFi] Error al inicializar CYW43\n");
            return false;
        }
        g_cyw43_ready = true;
    }

    g_has_active_creds = load_credentials(&g_active_creds);
    if (g_has_active_creds) {
        cyw43_arch_enable_sta_mode();
        if (connect_sta(&g_active_creds, 2)) {
            return true;
        }
        cyw43_arch_disable_sta_mode();
    }

    // Abre portal cautivo (bloquea hasta guardar o expirar y reinicia)
    start_captive_portal(g_has_active_creds);
    return false;
}

bool wifi_nodered_is_connected(void) {
    if (!g_cyw43_ready) {
        return false;
    }
    return cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) == CYW43_LINK_UP;
}

// ============================================================================
// 6. RESOLUCIÓN DNS Y ENVÍO HTTP POST A NODE-RED
// ============================================================================

/**
 * @struct dns_state_t
 * @brief Estado de sincronización para las consultas DNS asíncronas de lwIP.
 */
typedef struct {
    ip_addr_t ip;       /**< Dirección IP resuelta. */
    volatile bool done; /**< Bandera que indica finalización de la consulta DNS. */
    volatile bool ok;   /**< Bandera que indica si la resolución DNS fue exitosa. */
    uint32_t req_id;    /**< Identificador secuencial para descartar respuestas tardías. */
} dns_state_t;

/** @brief Instancia global del estado de resolución DNS. */
static dns_state_t g_dns_state;

/**
 * @brief Callback invocado por lwIP al completarse una resolución de nombre DNS.
 *
 * @param[in] name Nombre de dominio consultado (no utilizado).
 * @param[in] ipaddr Dirección IP resultante (NULL si falló la resolución).
 * @param[in] arg Identificador de petición (@c req_id) convertido a puntero.
 */
static void dns_found_cb(const char *name, const ip_addr_t *ipaddr, void *arg) {
    (void)name;
    uint32_t id = (uint32_t)(uintptr_t)arg;
    if (id != g_dns_state.req_id) {
        return; // Ignorar respuesta tardía de una consulta anterior
    }
    if (ipaddr) {
        g_dns_state.ip = *ipaddr;
        g_dns_state.ok = true;
    } else {
        g_dns_state.ok = false;
    }
    g_dns_state.done = true;
}

/**
 * @brief Convierte una cadena IP literal o resuelve un nombre de dominio mediante DNS.
 *
 * @param[in] host Cadena con la dirección IP o nombre de dominio.
 * @param[out] out_ip Puntero donde se almacenará la dirección IP resuelta.
 * @return true Si se obtuvo una dirección IP válida dentro del tiempo límite.
 * @return false Si falló la consulta DNS o expiró @ref DNS_TIMEOUT_MS.
 */
static bool resolve_host(const char *host, ip_addr_t *out_ip) {
    if (ipaddr_aton(host, out_ip)) {
        return true;
    }

    cyw43_arch_lwip_begin();
    g_dns_state.req_id++;
    uint32_t my_id = g_dns_state.req_id;
    g_dns_state.done = false;
    g_dns_state.ok = false;
    err_t err = dns_gethostbyname(host, &g_dns_state.ip, dns_found_cb, (void *)(uintptr_t)my_id);
    cyw43_arch_lwip_end();

    if (err == ERR_OK) {
        *out_ip = g_dns_state.ip;
        return true;
    }
    if (err != ERR_INPROGRESS) {
        return false;
    }

    int elapsed = 0;
    while (!g_dns_state.done && elapsed < DNS_TIMEOUT_MS) {
        sleep_ms(50);
        elapsed += 50;
    }

    if (g_dns_state.done && g_dns_state.ok) {
        *out_ip = g_dns_state.ip;
        return true;
    }
    return false;
}

/**
 * @struct http_post_state_t
 * @brief Contexto de estado para una transacción cliente HTTP POST mediante TCP crudo de lwIP.
 */
typedef struct {
    struct tcp_pcb *pcb;    /**< Bloque de control de protocolo TCP de la conexión activa. */
    const char *request;    /**< Puntero al búfer con la petición HTTP completa. */
    size_t len;             /**< Longitud total en bytes de la petición HTTP. */
    volatile bool done;     /**< Bandera que indica el fin de la transacción TCP. */
    volatile bool success;  /**< Bandera que indica si se recibió un código HTTP 2xx. */
} http_post_state_t;

/**
 * @brief Callback de recepción TCP que evalúa el código de estado HTTP devuelto por Node-RED.
 *
 * @param[in] arg Puntero al contexto @ref http_post_state_t.
 * @param[in,out] tpcb Bloque de control de protocolo TCP.
 * @param[in] p Búfer de paquete con la respuesta HTTP del servidor.
 * @param[in] err Código de error de recepción de lwIP.
 * @return Código de estado lwIP (@c ERR_OK).
 */
static err_t post_recv_cb(void *arg, struct tcp_pcb *tpcb, struct pbuf *p, err_t err) {
    http_post_state_t *state = (http_post_state_t *)arg;
    if (!state) {
        if (p) {
            tcp_recved(tpcb, p->tot_len);
            pbuf_free(p);
        }
        tcp_close(tpcb);
        return ERR_OK;
    }

    if (!p || err != ERR_OK) {
        if (p) {
            pbuf_free(p);
        }
        tcp_arg(tpcb, NULL);
        tcp_recv(tpcb, NULL);
        tcp_err(tpcb, NULL);
        tcp_close(tpcb);
        state->pcb = NULL;
        state->done = true;
        return ERR_OK;
    }

    // Verificar código HTTP 2xx en la primera línea de respuesta
    char status_line[24] = {0};
    u16_t copy_len = p->tot_len < (sizeof(status_line) - 1) ? p->tot_len : (sizeof(status_line) - 1);
    pbuf_copy_partial(p, status_line, copy_len, 0);

    if (strncmp(status_line, "HTTP/1.1 2", 10) == 0 || strncmp(status_line, "HTTP/1.0 2", 10) == 0) {
        state->success = true;
    }

    tcp_recved(tpcb, p->tot_len);
    pbuf_free(p);

    tcp_arg(tpcb, NULL);
    tcp_recv(tpcb, NULL);
    tcp_err(tpcb, NULL);
    tcp_close(tpcb);
    state->pcb = NULL;
    state->done = true;
    return ERR_OK;
}

/**
 * @brief Callback TCP invocado cuando se establece la conexión con el servidor Node-RED.
 *
 * @param[in] arg Puntero al contexto @ref http_post_state_t.
 * @param[in,out] tpcb Bloque de control de protocolo TCP.
 * @param[in] err Código de estado de la conexión TCP.
 * @return @c ERR_OK si la petición se encoló correctamente, o código de error lwIP.
 */
static err_t post_connected_cb(void *arg, struct tcp_pcb *tpcb, err_t err) {
    http_post_state_t *state = (http_post_state_t *)arg;
    if (!state || err != ERR_OK) {
        if (state) {
            state->done = true;
        }
        return err;
    }

    tcp_recv(tpcb, post_recv_cb);
    err_t wr_err = tcp_write(tpcb, state->request, (u16_t)state->len, TCP_WRITE_FLAG_COPY);
    if (wr_err != ERR_OK) {
        state->done = true;
        return wr_err;
    }
    tcp_output(tpcb);
    return ERR_OK;
}

/**
 * @brief Callback TCP invocado si ocurre un error en la conexión saliente hacia Node-RED.
 *
 * @param[in] arg Puntero al contexto @ref http_post_state_t.
 * @param[in] err Código de error reportado por lwIP.
 */
static void post_err_cb(void *arg, err_t err) {
    (void)err;
    http_post_state_t *state = (http_post_state_t *)arg;
    if (state) {
        // lwIP ya liberó el pcb al invocar err_cb
        state->pcb = NULL;
        state->done = true;
    }
}

bool wifi_nodered_send_json(const char *json_payload) {
    if (!json_payload) {
        return false;
    }

    if (!wifi_nodered_is_connected()) {
        if (!g_has_active_creds || !connect_sta(&g_active_creds, 1)) {
            printf("[WiFi] Sin conexión para enviar datos.\n");
            return false;
        }
    }

    char http_req[HTTP_REQ_BUF_SIZE];
    int req_len;
    if (g_server_port == 80) {
        req_len = snprintf(http_req, sizeof(http_req),
            "POST %s HTTP/1.1\r\n"
            "Host: %s\r\n"
            "Content-Type: application/json\r\n"
            "Content-Length: %u\r\n"
            "Connection: close\r\n\r\n"
            "%s",
            g_endpoint_path, g_server_host, (unsigned)strlen(json_payload), json_payload);
    } else {
        req_len = snprintf(http_req, sizeof(http_req),
            "POST %s HTTP/1.1\r\n"
            "Host: %s:%d\r\n"
            "Content-Type: application/json\r\n"
            "Content-Length: %u\r\n"
            "Connection: close\r\n\r\n"
            "%s",
            g_endpoint_path, g_server_host, g_server_port, (unsigned)strlen(json_payload), json_payload);
    }

    if (req_len < 0 || req_len >= (int)sizeof(http_req)) {
        printf("[WiFi] Payload JSON demasiado grande para el buffer HTTP.\n");
        return false;
    }

    ip_addr_t remote_ip;
    if (!resolve_host(g_server_host, &remote_ip)) {
        printf("[WiFi] Error resolviendo host: %s\n", g_server_host);
        return false;
    }

    http_post_state_t state = {
        .pcb = NULL,
        .request = http_req,
        .len = (size_t)req_len,
        .done = false,
        .success = false
    };

    cyw43_arch_lwip_begin();
    state.pcb = tcp_new_ip_type(IP_GET_TYPE(&remote_ip));
    if (!state.pcb) {
        cyw43_arch_lwip_end();
        return false;
    }

    tcp_arg(state.pcb, &state);
    tcp_err(state.pcb, post_err_cb);

    err_t conn_err = tcp_connect(state.pcb, &remote_ip, (u16_t)g_server_port, post_connected_cb);
    if (conn_err != ERR_OK) {
        tcp_arg(state.pcb, NULL);
        tcp_err(state.pcb, NULL);
        tcp_abort(state.pcb);
        state.pcb = NULL;
        cyw43_arch_lwip_end();
        return false;
    }
    cyw43_arch_lwip_end();

    int elapsed = 0;
    while (!state.done && elapsed < HTTP_TIMEOUT_MS) {
        sleep_ms(20);
        elapsed += 20;
    }

    // Si expiró el timeout, abortar de forma segura para evitar uso de pila liberada
    if (!state.done) {
        cyw43_arch_lwip_begin();
        if (state.pcb) {
            tcp_arg(state.pcb, NULL);
            tcp_recv(state.pcb, NULL);
            tcp_err(state.pcb, NULL);
            tcp_abort(state.pcb);
            state.pcb = NULL;
        }
        cyw43_arch_lwip_end();
        printf("[WiFi] Timeout esperando respuesta de Node-RED.\n");
        return false;
    }

    return state.success;
}
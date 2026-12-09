/**
 * @file dhcpserver.c
 * @brief Implementación del protocolo DHCP (RFC 2131) sobre UDP en lwIP para la Raspberry Pi Pico W.
 *
 * @details Procesa tramas DHCP DISCOVER y DHCP REQUEST recibidas en el puerto 67, gestiona la
 * asignación y reutilización de direcciones IP en una tabla de arrendamientos (leases) y responde
 * mediante broadcast UDP hacia el puerto 68 con las opciones de red (máscara, router, DNS y tiempo
 * de concesión).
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

#include "dhcpserver.h"

#include <stddef.h>
#include <string.h>

#include "pico/time.h"
#include "lwip/ip.h"
#include "lwip/netif.h"
#include "lwip/udp.h"

/** @brief Puerto UDP estándar de escucha del servidor DHCP (BOOTPS). */
#define PORT_DHCP_SERVER       67

/** @brief Puerto UDP estándar de escucha del cliente DHCP (BOOTPC). */
#define PORT_DHCP_CLIENT       68

/** @brief Código de operación BOOTP/DHCP para peticiones enviadas por el cliente. */
#define DHCP_OP_REQUEST        1

/** @brief Código de operación BOOTP/DHCP para respuestas enviadas por el servidor. */
#define DHCP_OP_REPLY          2

/** @brief Tipo de mensaje DHCPDISCOVER (búsqueda de servidores disponibles). */
#define DHCP_DISCOVER          1

/** @brief Tipo de mensaje DHCPOFFER (oferta de dirección IP del servidor). */
#define DHCP_OFFER             2

/** @brief Tipo de mensaje DHCPREQUEST (solicitud o renovación de IP por parte del cliente). */
#define DHCP_REQUEST           3

/** @brief Tipo de mensaje DHCPACK (confirmación definitiva de asignación de IP). */
#define DHCP_ACK               5

/** @brief Opción DHCP 0: Relleno (Padding) de un byte. */
#define DHCP_OPT_PAD           0

/** @brief Opción DHCP 1: Máscara de subred (Subnet Mask). */
#define DHCP_OPT_SUBNET_MASK   1

/** @brief Opción DHCP 3: Puerta de enlace predeterminada (Router). */
#define DHCP_OPT_ROUTER        3

/** @brief Opción DHCP 6: Servidor de nombres de dominio (DNS). */
#define DHCP_OPT_DNS           6

/** @brief Opción DHCP 50: Dirección IP solicitada explícitamente por el cliente. */
#define DHCP_OPT_REQUESTED_IP  50

/** @brief Opción DHCP 51: Tiempo de duración del arrendamiento IP en segundos. */
#define DHCP_OPT_LEASE_TIME    51

/** @brief Opción DHCP 53: Tipo de mensaje DHCP (Discover, Offer, Request, Ack). */
#define DHCP_OPT_MSG_TYPE      53

/** @brief Opción DHCP 54: Identificador (IP) del servidor DHCP. */
#define DHCP_OPT_SERVER_ID     54

/** @brief Opción DHCP 255: Marcador de fin de opciones DHCP. */
#define DHCP_OPT_END           255

/** @brief Tamaño mínimo válido en bytes de un paquete DHCP (cabecera fija + magic cookie). */
#define DHCP_MIN_SIZE          240

/** @brief Duración predeterminada de la concesión de dirección IP (24 horas en segundos). */
#define DEFAULT_LEASE_TIME_S   (24u * 60u * 60u) // 24 horas

/**
 * @struct dhcp_msg_t
 * @brief Estructura binaria de la trama estándar BOOTP/DHCP (RFC 2131).
 */
typedef struct {
    uint8_t  op;           /**< Código de operación (@ref DHCP_OP_REQUEST o @ref DHCP_OP_REPLY). */
    uint8_t  htype;        /**< Tipo de dirección hardware (1 = Ethernet 10Mb). */
    uint8_t  hlen;         /**< Longitud de dirección hardware en bytes (6 para MAC). */
    uint8_t  hops;         /**< Saltos de agentes relay DHCP. */
    uint32_t xid;          /**< Identificador aleatorio de transacción elegido por el cliente. */
    uint16_t secs;         /**< Segundos transcurridos desde que el cliente inició el proceso. */
    uint16_t flags;        /**< Banderas DHCP (bit más significativo indica broadcast). */
    uint8_t  ciaddr[4];    /**< Dirección IP actual del cliente (si ya posee una válida). */
    uint8_t  yiaddr[4];    /**< Dirección IP ofrecida/asignada al cliente ("Your IP address"). */
    uint8_t  siaddr[4];    /**< Dirección IP del siguiente servidor en el arranque. */
    uint8_t  giaddr[4];    /**< Dirección IP del agente relay DHCP. */
    uint8_t  chaddr[16];   /**< Dirección hardware (MAC) del cliente. */
    uint8_t  sname[64];    /**< Nombre opcional del servidor terminado en nulo. */
    uint8_t  file[128];    /**< Nombre del archivo de arranque opcional. */
    uint8_t  options[312]; /**< Campo de opciones variables precedido por el magic cookie de 4 bytes. */
} dhcp_msg_t;

_Static_assert(offsetof(dhcp_msg_t, options) == 236, "Layout DHCP invalido");

/**
 * @brief Obtiene el tiempo transcurrido desde el arranque del microcontrolador en segundos.
 *
 * @return Segundos enteros desde el inicio del sistema.
 */
static uint32_t now_seconds(void) {
    return to_ms_since_boot(get_absolute_time()) / 1000u;
}

/**
 * @brief Escribe una opción DHCP con formato TLV (Tipo-Longitud-Valor) y avanza el puntero.
 *
 * @param[in,out] opt Doble puntero a la posición actual dentro del arreglo de opciones DHCP.
 * @param[in] code Código numérico de la opción DHCP.
 * @param[in] len Longitud en bytes de los datos de la opción.
 * @param[in] data Puntero a los bytes de valor de la opción.
 */
static void opt_write_bytes(uint8_t **opt, uint8_t code, uint8_t len, const void *data) {
    uint8_t *p = *opt;
    p[0] = code;
    p[1] = len;
    memcpy(p + 2, data, len);
    *opt = p + 2 + len;
}

/**
 * @brief Escribe una opción DHCP de 1 byte de longitud y avanza el puntero.
 *
 * @param[in,out] opt Doble puntero a la posición actual dentro del arreglo de opciones DHCP.
 * @param[in] code Código numérico de la opción DHCP.
 * @param[in] val Valor de 8 bits a escribir.
 */
static void opt_write_u8(uint8_t **opt, uint8_t code, uint8_t val) {
    opt_write_bytes(opt, code, 1, &val);
}

/**
 * @brief Busca o asigna una ranura (slot) del pool de direcciones IP para una dirección MAC dada.
 *
 * @details Aplica cuatro criterios en orden de prioridad:
 * 1. Si el cliente solicitó una IP específica disponible o ya asignada a su MAC, la concede.
 * 2. Si la MAC ya tiene un registro previo en la tabla, reutiliza su misma IP.
 * 3. Asigna la primera ranura libre o cuyo arrendamiento haya expirado.
 * 4. Si el pool está lleno, recicla la ranura con el tiempo de expiración más antiguo.
 *
 * @param[in] d Puntero a la instancia del servidor DHCP.
 * @param[in] mac Dirección MAC de 6 bytes del cliente.
 * @param[in] preferred_slot Índice de ranura preferido (-1 si el cliente no pidió una IP válida).
 * @return Índice de ranura asignado dentro del rango @c [0, DHCPS_MAX_IP - 1].
 */
static int find_or_alloc_slot(dhcp_server_t *d, const uint8_t mac[6], int preferred_slot) {
    uint32_t now = now_seconds();

    // 1) Si pide una IP específica válida, verificar que sea suya o esté libre
    if (preferred_slot >= 0 && preferred_slot < DHCPS_MAX_IP) {
        dhcp_server_lease_t *l = &d->lease[preferred_slot];
        if (memcmp(l->mac, mac, 6) == 0 || l->expiry == 0 || l->expiry <= now) {
            return preferred_slot;
        }
    }

    // 2) Buscar si la MAC ya tenía una IP asignada
    for (int i = 0; i < DHCPS_MAX_IP; i++) {
        if (memcmp(d->lease[i].mac, mac, 6) == 0) {
            return i;
        }
    }

    // 3) Buscar un espacio libre o vencido
    for (int i = 0; i < DHCPS_MAX_IP; i++) {
        if (d->lease[i].expiry == 0 || d->lease[i].expiry <= now) {
            return i;
        }
    }

    // 4) Si está lleno, reutilizar el más antiguo
    int oldest = 0;
    for (int i = 1; i < DHCPS_MAX_IP; i++) {
        if (d->lease[i].expiry < d->lease[oldest].expiry) {
            oldest = i;
        }
    }
    return oldest;
}

/**
 * @brief Callback UDP de lwIP que procesa datagramas DHCP entrantes y envía respuestas OFFER/ACK.
 *
 * @param[in] arg Puntero a la estructura @ref dhcp_server_t.
 * @param[in,out] upcb Bloque de control de protocolo UDP receptor.
 * @param[in] p Búfer de paquete lwIP con la trama DHCP recibida.
 * @param[in] src_addr Dirección IP origen del datagrama (no utilizada).
 * @param[in] src_port Puerto UDP origen del datagrama (no utilizado).
 */
static void dhcp_server_process(void *arg, struct udp_pcb *upcb, struct pbuf *p,
                                const ip_addr_t *src_addr, u16_t src_port) {
    (void)src_addr;
    (void)src_port;

    dhcp_server_t *d = (dhcp_server_t *)arg;
    if (!p) {
        return;
    }

    if (p->tot_len < DHCP_MIN_SIZE) {
        pbuf_free(p);
        return;
    }

    dhcp_msg_t msg;
    memset(&msg, 0, sizeof(msg));
    size_t copy_len = p->tot_len < sizeof(msg) ? p->tot_len : sizeof(msg);
    pbuf_copy_partial(p, &msg, (u16_t)copy_len, 0);
    pbuf_free(p);

    // Validar solicitud DHCP y magic cookie (99.130.83.99)
    if (msg.op != DHCP_OP_REQUEST ||
        msg.options[0] != 99 || msg.options[1] != 130 ||
        msg.options[2] != 83 || msg.options[3] != 99) {
        return;
    }

    // Parsear opciones entrantes
    uint8_t msg_type = 0;
    uint8_t req_ip[4] = {0};
    bool has_req_ip = false;

    const uint8_t *opt = msg.options + 4;
    const uint8_t *opt_end = ((const uint8_t *)&msg) + copy_len;

    while (opt < opt_end) {
        uint8_t code = *opt++;
        if (code == DHCP_OPT_END) {
            break;
        }
        if (code == DHCP_OPT_PAD) {
            continue;
        }
        if (opt >= opt_end) {
            break;
        }
        uint8_t len = *opt++;
        if (opt + len > opt_end) {
            break;
        }
        if (code == DHCP_OPT_MSG_TYPE && len == 1) {
            msg_type = opt[0];
        } else if (code == DHCP_OPT_REQUESTED_IP && len == 4) {
            memcpy(req_ip, opt, 4);
            has_req_ip = true;
        }
        opt += len;
    }

    uint8_t reply_type = 0;
    if (msg_type == DHCP_DISCOVER) {
        reply_type = DHCP_OFFER;
    } else if (msg_type == DHCP_REQUEST) {
        reply_type = DHCP_ACK;
    } else {
        return;
    }

    uint8_t srv_ip[4];
    uint8_t nm_ip[4];
    memcpy(srv_ip, &ip_2_ip4(&d->ip)->addr, 4);
    memcpy(nm_ip, &ip_2_ip4(&d->nm)->addr, 4);

    int preferred = -1;
    if (has_req_ip &&
        (req_ip[0] & nm_ip[0]) == (srv_ip[0] & nm_ip[0]) &&
        (req_ip[1] & nm_ip[1]) == (srv_ip[1] & nm_ip[1]) &&
        (req_ip[2] & nm_ip[2]) == (srv_ip[2] & nm_ip[2]) &&
        req_ip[3] >= DHCPS_BASE_IP &&
        req_ip[3] < (DHCPS_BASE_IP + DHCPS_MAX_IP)) {
        preferred = (int)(req_ip[3] - DHCPS_BASE_IP);
    }

    int slot = find_or_alloc_slot(d, msg.chaddr, preferred);
    uint8_t assigned_last_octet = (uint8_t)(DHCPS_BASE_IP + slot);

    if (reply_type == DHCP_ACK) {
        memcpy(d->lease[slot].mac, msg.chaddr, 6);
        d->lease[slot].expiry = now_seconds() + DEFAULT_LEASE_TIME_S;
    }

    // Construir respuesta DHCP
    msg.op = DHCP_OP_REPLY;
    memset(msg.ciaddr, 0, 4);
    memcpy(msg.yiaddr, srv_ip, 3);
    msg.yiaddr[3] = assigned_last_octet;
    memcpy(msg.siaddr, srv_ip, 4);
    memset(msg.giaddr, 0, 4);
    memset(msg.sname, 0, sizeof(msg.sname));
    memset(msg.file, 0, sizeof(msg.file));
    memset(msg.options + 4, 0, sizeof(msg.options) - 4);

    uint8_t *w = msg.options + 4;
    opt_write_u8(&w, DHCP_OPT_MSG_TYPE, reply_type);
    opt_write_bytes(&w, DHCP_OPT_SERVER_ID, 4, srv_ip);
    opt_write_bytes(&w, DHCP_OPT_SUBNET_MASK, 4, nm_ip);
    opt_write_bytes(&w, DHCP_OPT_ROUTER, 4, srv_ip);
    opt_write_bytes(&w, DHCP_OPT_DNS, 4, srv_ip);

    uint8_t lease_be[4] = {
        (uint8_t)(DEFAULT_LEASE_TIME_S >> 24),
        (uint8_t)(DEFAULT_LEASE_TIME_S >> 16),
        (uint8_t)(DEFAULT_LEASE_TIME_S >> 8),
        (uint8_t)(DEFAULT_LEASE_TIME_S)
    };
    opt_write_bytes(&w, DHCP_OPT_LEASE_TIME, 4, lease_be);
    *w++ = DHCP_OPT_END;

    u16_t resp_len = (u16_t)(w - (uint8_t *)&msg);
    struct pbuf *out = pbuf_alloc(PBUF_TRANSPORT, resp_len, PBUF_RAM);
    if (!out) {
        return;
    }

    pbuf_take(out, &msg, resp_len);

    struct netif *nif = ip_current_input_netif();
    if (nif) {
        udp_sendto_if(upcb, out, IP_ADDR_BROADCAST, PORT_DHCP_CLIENT, nif);
    } else {
        udp_sendto(upcb, out, IP_ADDR_BROADCAST, PORT_DHCP_CLIENT);
    }
    pbuf_free(out);
}

void dhcp_server_init(dhcp_server_t *d, ip_addr_t *ip, ip_addr_t *nm) {
    memset(d, 0, sizeof(*d));
    ip_addr_copy(d->ip, *ip);
    ip_addr_copy(d->nm, *nm);

    d->udp = udp_new();
    if (!d->udp) {
        return;
    }

    udp_recv(d->udp, dhcp_server_process, d);
    udp_bind(d->udp, IP_ANY_TYPE, PORT_DHCP_SERVER);
}

void dhcp_server_deinit(dhcp_server_t *d) {
    if (d && d->udp) {
        udp_remove(d->udp);
        d->udp = NULL;
    }
}
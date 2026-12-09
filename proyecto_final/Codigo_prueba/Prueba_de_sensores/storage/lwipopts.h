/**
 * @file lwipopts.h
 * @brief Archivo de configuración de la pila TCP/IP ligera (lwIP) para la Raspberry Pi Pico W.
 *
 * @details Define los parámetros de memoria, protocolos habilitados (ARP, IPv4, ICMP, UDP, TCP,
 * DHCP y DNS), tamaños de ventana/búferes TCP y callbacks de interfaz de red requeridos para
 * operar en modo bare-metal (@c NO_SYS = 1) con el controlador inalámbrico CYW43.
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

#ifndef _LWIPOPTS_H
#define _LWIPOPTS_H

/* ============================================================================
 * CONFIGURACIÓN DEL SISTEMA Y API DE RED
 * ============================================================================ */

/** @brief Ejecuta lwIP sin sistema operativo (modo bare-metal basado en callbacks). */
#define NO_SYS                      1

/** @brief Deshabilita la API de sockets estilo BSD (incompatible con @c NO_SYS = 1). */
#define LWIP_SOCKET                 0

/** @brief Deshabilita la API secuencial Netconn (incompatible con @c NO_SYS = 1). */
#define LWIP_NETCONN                0

/* ============================================================================
 * GESTIÓN DE MEMORIA Y POOLS DE BÚFERES (PBUF)
 * ============================================================================ */

/** @brief Utiliza el gestor de memoria estático interno de lwIP en lugar de @c malloc de C. */
#define MEM_LIBC_MALLOC             0

/** @brief Alineación de memoria en bytes (4 bytes para arquitectura ARM Cortex-M0+). */
#define MEM_ALIGNMENT               4

/** @brief Tamaño total en bytes del heap interno de lwIP. */
#define MEM_SIZE                    8000

/** @brief Número máximo de segmentos TCP en cola simultáneamente. */
#define MEMP_NUM_TCP_SEG            32

/** @brief Número máximo de paquetes en espera de resolución ARP. */
#define MEMP_NUM_ARP_QUEUE          10

/** @brief Cantidad de búferes @c pbuf disponibles en el pool de recepción/transmisión. */
#define PBUF_POOL_SIZE              24

/* ============================================================================
 * PROTOCOLOS Y CARACTERÍSTICAS DE RED HABILITADAS
 * ============================================================================ */

/** @brief Habilita el protocolo de resolución de direcciones (ARP). */
#define LWIP_ARP                    1

/** @brief Habilita el soporte para tramas Ethernet. */
#define LWIP_ETHERNET               1

/** @brief Habilita el protocolo ICMP (permite responder peticiones ping). */
#define LWIP_ICMP                   1

/** @brief Habilita sockets RAW de bajo nivel en lwIP. */
#define LWIP_RAW                    1

/** @brief Habilita el cliente DHCP para asignación automática de IP en modo estación. */
#define LWIP_DHCP                   1

/** @brief Habilita el protocolo de red IPv4. */
#define LWIP_IPV4                   1

/** @brief Habilita el protocolo de transporte TCP. */
#define LWIP_TCP                    1

/** @brief Habilita el protocolo de transporte UDP (usado por DHCP y servidor DNS cautivo). */
#define LWIP_UDP                    1

/** @brief Habilita el cliente de resolución de nombres de dominio (DNS). */
#define LWIP_DNS                    1

/** @brief Habilita el envío de tramas TCP Keep-Alive para mantener conexiones activas. */
#define LWIP_TCP_KEEPALIVE          1

/** @brief Fuerza que cada paquete saliente se consolide en un único @c pbuf (requerido por CYW43). */
#define LWIP_NETIF_TX_SINGLE_PBUF   1

/** @brief Deshabilita la comprobación ARP previa tras recibir oferta DHCP para acelerar conexión. */
#define DHCP_DOES_ARP_CHECK         0

/** @brief Deshabilita la detección de conflictos de dirección (ACD) en DHCP. */
#define LWIP_DHCP_DOES_ACD_CHECK    0

/* ============================================================================
 * PARÁMETROS DE RENDIMIENTO TCP
 * ============================================================================ */

/** @brief Tamaño máximo de segmento TCP (Maximum Segment Size) en bytes. */
#define TCP_MSS                     1460

/** @brief Tamaño de la ventana de recepción TCP (8 veces el MSS). */
#define TCP_WND                     (8 * TCP_MSS)

/** @brief Tamaño del búfer de transmisión TCP en bytes (8 veces el MSS). */
#define TCP_SND_BUF                 (8 * TCP_MSS)

/** @brief Longitud máxima de la cola de envío TCP medida en segmentos @c pbuf. */
#define TCP_SND_QUEUELEN            ((4 * (TCP_SND_BUF) + (TCP_MSS - 1)) / (TCP_MSS))

/* ============================================================================
 * CALLBACKS DE INTERFAZ DE RED Y DEPURACIÓN
 * ============================================================================ */

/** @brief Habilita callbacks ante cambios en el estado lógico (UP/DOWN) de la interfaz de red. */
#define LWIP_NETIF_STATUS_CALLBACK  1

/** @brief Habilita callbacks ante cambios en el estado físico del enlace Wi-Fi. */
#define LWIP_NETIF_LINK_CALLBACK    1

/** @brief Habilita el soporte para asignar un nombre de host (hostname) a la interfaz de red. */
#define LWIP_NETIF_HOSTNAME         1

/** @brief Deshabilita la recolección de estadísticas internas de lwIP para ahorrar RAM. */
#define LWIP_STATS                  0

/** @brief Deshabilita los mensajes de depuración verbosos de lwIP. */
#define LWIP_DEBUG                  0

#endif // _LWIPOPTS_H
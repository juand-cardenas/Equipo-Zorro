/**
 * @file dhcpserver.h
 * @brief Interfaz del servidor DHCP ligero sobre UDP/lwIP para el modo Punto de Acceso (AP).
 *
 * @details Define las estructuras de arrendamiento (leases) y las funciones públicas para
 * inicializar y detener un servidor DHCP básico en la Raspberry Pi Pico W, permitiendo
 * asignar direcciones IPv4 dinámicas a los clientes que se conectan al portal cautivo.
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

#ifndef _DHCPSERVER_H
#define _DHCPSERVER_H

#include <stdint.h>
#include "lwip/ip_addr.h"

/** @brief Último octeto de la primera dirección IPv4 asignable del pool DHCP (ej. 192.168.4.16). */
#define DHCPS_BASE_IP (16)

/** @brief Cantidad máxima de clientes simultáneos soportados en la tabla de arrendamientos DHCP. */
#define DHCPS_MAX_IP  (8)

/**
 * @struct _dhcp_server_lease_t
 * @brief Registro individual de asignación (lease) de una dirección IP a una dirección MAC cliente.
 */
typedef struct _dhcp_server_lease_t {
    uint8_t mac[6];  /**< Dirección física (MAC) de 6 bytes del dispositivo cliente. */
    uint32_t expiry; /**< Marca de tiempo (en segundos desde el arranque) en que expira la concesión. */
} dhcp_server_lease_t;

/**
 * @struct _dhcp_server_t
 * @brief Estructura de estado principal de una instancia del servidor DHCP.
 */
typedef struct _dhcp_server_t {
    ip_addr_t ip;                              /**< Dirección IPv4 del servidor DHCP y puerta de enlace (AP). */
    ip_addr_t nm;                              /**< Máscara de subred entregada a los clientes. */
    dhcp_server_lease_t lease[DHCPS_MAX_IP];   /**< Tabla de arrendamientos activos e históricos. */
    struct udp_pcb *udp;                       /**< Bloque de control de protocolo UDP ligado al puerto 67. */
} dhcp_server_t;

/**
 * @brief Inicializa y arranca el servidor DHCP en el puerto UDP 67.
 *
 * @details Reinicia la tabla de arrendamientos, configura la IP y máscara de subred del punto
 * de acceso y registra el callback UDP de lwIP para atender mensajes DHCP DISCOVER y REQUEST.
 *
 * @param[out] d Puntero a la estructura de control @ref dhcp_server_t a inicializar.
 * @param[in] ip Puntero a la dirección IPv4 del servidor (puerta de enlace y DNS).
 * @param[in] nm Puntero a la máscara de subred de la red local.
 */
void dhcp_server_init(dhcp_server_t *d, ip_addr_t *ip, ip_addr_t *nm);

/**
 * @brief Detiene el servidor DHCP y libera el socket UDP asociado.
 *
 * @param[in,out] d Puntero a la instancia activa de @ref dhcp_server_t.
 */
void dhcp_server_deinit(dhcp_server_t *d);

#endif // _DHCPSERVER_H
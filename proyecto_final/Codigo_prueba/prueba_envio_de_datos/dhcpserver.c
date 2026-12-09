#include "dhcpserver.h"

#include <stddef.h>
#include <string.h>

#include "pico/time.h"
#include "lwip/ip.h"
#include "lwip/netif.h"
#include "lwip/udp.h"

#define PORT_DHCP_SERVER       67
#define PORT_DHCP_CLIENT       68

#define DHCP_OP_REQUEST        1
#define DHCP_OP_REPLY          2

#define DHCP_DISCOVER          1
#define DHCP_OFFER             2
#define DHCP_REQUEST           3
#define DHCP_ACK               5

#define DHCP_OPT_PAD           0
#define DHCP_OPT_SUBNET_MASK   1
#define DHCP_OPT_ROUTER        3
#define DHCP_OPT_DNS           6
#define DHCP_OPT_REQUESTED_IP  50
#define DHCP_OPT_LEASE_TIME    51
#define DHCP_OPT_MSG_TYPE      53
#define DHCP_OPT_SERVER_ID     54
#define DHCP_OPT_END           255

#define DHCP_MIN_SIZE          240
#define DEFAULT_LEASE_TIME_S   (24u * 60u * 60u) // 24 horas

typedef struct {
    uint8_t  op;
    uint8_t  htype;
    uint8_t  hlen;
    uint8_t  hops;
    uint32_t xid;
    uint16_t secs;
    uint16_t flags;
    uint8_t  ciaddr[4];
    uint8_t  yiaddr[4];
    uint8_t  siaddr[4];
    uint8_t  giaddr[4];
    uint8_t  chaddr[16];
    uint8_t  sname[64];
    uint8_t  file[128];
    uint8_t  options[312];
} dhcp_msg_t;

_Static_assert(offsetof(dhcp_msg_t, options) == 236, "Layout DHCP invalido");

static uint32_t now_seconds(void) {
    return to_ms_since_boot(get_absolute_time()) / 1000u;
}

static void opt_write_bytes(uint8_t **opt, uint8_t code, uint8_t len, const void *data) {
    uint8_t *p = *opt;
    p[0] = code;
    p[1] = len;
    memcpy(p + 2, data, len);
    *opt = p + 2 + len;
}

static void opt_write_u8(uint8_t **opt, uint8_t code, uint8_t val) {
    opt_write_bytes(opt, code, 1, &val);
}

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
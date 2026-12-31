/* Airlink OS - network: own Intel e1000 driver + own Ethernet/ARP/IPv4/ICMP/UDP/DHCP/DNS stack. */

#include "kernel.h"



/* ---------------- e1000 (82540EM family) registers ---------------- */

#define E_CTRL   0x0000

#define E_STATUS 0x0008

#define E_ICR    0x00C0

#define E_IMS    0x00D0

#define E_IMC    0x00D8

#define E_RCTL   0x0100

#define E_TCTL   0x0400

#define E_TIPG   0x0410

#define E_RDBAL  0x2800

#define E_RDBAH  0x2804

#define E_RDLEN  0x2808

#define E_RDH    0x2810

#define E_RDT    0x2818

#define E_TDBAL  0x3800

#define E_TDBAH  0x3804

#define E_TDLEN  0x3808

#define E_TDH    0x3810

#define E_TDT    0x3818

#define E_RAL    0x5400

#define E_RAH    0x5404

#define E_MTA    0x5200



#define CTRL_RST 0x04000000

#define CTRL_SLU 0x00000040

#define RCTL_EN  0x00000002

#define RCTL_UPE 0x00000008

#define RCTL_MPE 0x00000010

#define RCTL_BAM 0x00008000

#define RCTL_SECRC 0x04000000

#define TCTL_EN  0x00000002

#define TCTL_PSP 0x00000008

#define TXD_CMD_EOP 0x01

#define TXD_CMD_IFCS 0x02

#define TXD_CMD_RS 0x08



typedef struct __attribute__((packed)) { uint64_t addr; uint16_t length, csum; uint8_t status, errors; uint16_t special; } RxDesc;

typedef struct __attribute__((packed)) { uint64_t addr; uint16_t length; uint8_t cso, cmd, status, css; uint16_t special; } TxDesc;



#define RX_N 32

#define TX_N 16

#define RX_BUFSZ 2048



static volatile uint8_t *mmio = NULL;

static RxDesc rx_ring[RX_N] __attribute__((aligned(16)));

static TxDesc tx_ring[TX_N] __attribute__((aligned(16)));

static uint8_t rx_buf[RX_N][RX_BUFSZ] __attribute__((aligned(16)));

static uint8_t tx_buf[TX_N][1600] __attribute__((aligned(16)));

static int rx_cur = 0, tx_cur = 0;



int net_present = 0, net_link = 0;

char net_driver[32] = "none";

char net_ifname[16] = "eth0";

uint8_t net_mac[6] = {0x52, 0x54, 0x00, 0x12, 0x34, 0x56};

uint32_t net_ip = 0, net_mask = 0, net_gw = 0, net_dns = 0; /* host byte order */

int net_dhcp_state = 0;



static inline uint32_t erd(uint32_t r) { return *(volatile uint32_t *)(mmio + r); }

static inline void ewr(uint32_t r, uint32_t v) { *(volatile uint32_t *)(mmio + r) = v; }

static inline uint16_t bswap16(uint16_t v) { return (uint16_t)((v >> 8) | (v << 8)); }

static inline uint32_t bswap32(uint32_t v) { return (v >> 24) | ((v >> 8) & 0xFF00) | ((v << 8) & 0xFF0000) | (v << 24); }

#define HTONS(x) bswap16(x)

#define HTONL(x) bswap32(x)



void ip_to_str(uint32_t ip, char *buf, int n) {

    snprintf(buf, (size_t)n, "%u.%u.%u.%u", (unsigned)((ip >> 24) & 255), (unsigned)((ip >> 16) & 255), (unsigned)((ip >> 8) & 255), (unsigned)(ip & 255));

}

uint32_t ip_parse(const char *s) {

    unsigned a, b, c, d;

    const char *p = s;

    char *end = NULL;

    a = (unsigned)strtoul(p, &end, 10); if (!end || *end != '.') return 0; p = end + 1;

    b = (unsigned)strtoul(p, &end, 10); if (!end || *end != '.') return 0; p = end + 1;

    c = (unsigned)strtoul(p, &end, 10); if (!end || *end != '.') return 0; p = end + 1;

    d = (unsigned)strtoul(p, &end, 10);

    if (!end || *end != 0 || a > 255 || b > 255 || c > 255 || d > 255) return 0;

    return (a << 24) | (b << 16) | (c << 8) | d;

}



/* ---------------- e1000 driver ---------------- */

void net_mac_str(char *out) {

    snprintf(out, 18, "%02x:%02x:%02x:%02x:%02x:%02x", net_mac[0], net_mac[1], net_mac[2], net_mac[3], net_mac[4], net_mac[5]);

}



int net_init(void) {

    PciDev devs[64];

    int n = kpci_scan(devs, 64);

    PciDev *nic = NULL;

    for (int i = 0; i < n; i++) {

        if (devs[i].vendor == 0x8086 && (devs[i].device == 0x100E || devs[i].device == 0x100F || devs[i].device == 0x1004 || devs[i].device == 0x1008 || devs[i].device == 0x1009)) {

            nic = &devs[i]; break;

        }

    }

    if (!nic) { kprintf("[net] no supported e1000 NIC found\n"); return -1; }

    kpci_enable_bus_master(nic);

    uint64_t bar = kpci_bar_addr(nic, 0, NULL);

    if (!bar) return -1;

    mmio = (volatile uint8_t *)bar;

    snprintf(net_driver, sizeof(net_driver), "e1000 (Intel %04x:%04x)", nic->vendor, nic->device);



    ewr(E_IMC, 0xFFFFFFFF);

    ewr(E_CTRL, erd(E_CTRL) | CTRL_RST);

    ktime_sleep_ms(20);

    (void)erd(E_ICR);

    ewr(E_IMC, 0xFFFFFFFF);

    ewr(E_CTRL, erd(E_CTRL) | CTRL_SLU | 0x00000200 /* ASDE */);



    /* MAC from RAL/RAH (programmed by the firmware / hypervisor) */

    uint32_t ral = erd(E_RAL), rah = erd(E_RAH);

    uint8_t m[6];

    m[0] = (uint8_t)(ral & 0xFF); m[1] = (uint8_t)((ral >> 8) & 0xFF);

    m[2] = (uint8_t)((ral >> 16) & 0xFF); m[3] = (uint8_t)((ral >> 24) & 0xFF);

    m[4] = (uint8_t)(rah & 0xFF); m[5] = (uint8_t)((rah >> 8) & 0xFF);

    /* accept the device MAC if it is a valid unicast address */

    int valid = 1;

    for (int i = 0; i < 6; i++) if (m[i] == 0xFF) { valid = 0; break; }

    int allzero = 1;

    for (int i = 0; i < 6; i++) if (m[i] != 0) { allzero = 0; break; }

    if (allzero || !valid) {

        /* keep the default MAC */

    } else {

        memcpy(net_mac, m, 6);

    }

    ewr(E_RAL, (uint32_t)net_mac[0] | ((uint32_t)net_mac[1] << 8) | ((uint32_t)net_mac[2] << 16) | ((uint32_t)net_mac[3] << 24));

    ewr(E_RAH, (uint32_t)net_mac[4] | ((uint32_t)net_mac[5] << 8) | 0x80000000u);



    /* clear multicast table */

    for (int i = 0; i < 128; i += 4) ewr(E_MTA + (uint32_t)i, 0);



    /* RX ring */

    for (int i = 0; i < RX_N; i++) {

        rx_ring[i].addr = (uint64_t)(uintptr_t)rx_buf[i];

        rx_ring[i].status = 0;

    }

    rx_cur = 0;

    ewr(E_RDBAL, (uint32_t)(uintptr_t)rx_ring);

    ewr(E_RDBAH, 0);

    ewr(E_RDLEN, RX_N * sizeof(RxDesc));

    ewr(E_RDH, 0);

    ewr(E_RDT, RX_N - 1);

    ewr(E_RCTL, RCTL_EN | RCTL_BAM | RCTL_SECRC | RCTL_UPE | RCTL_MPE); /* buffer size 2048 = 0 */



    /* TX ring */

    for (int i = 0; i < TX_N; i++) { tx_ring[i].addr = (uint64_t)(uintptr_t)tx_buf[i]; tx_ring[i].status = 1; }

    tx_cur = 0;

    ewr(E_TDBAL, (uint32_t)(uintptr_t)tx_ring);

    ewr(E_TDBAH, 0);

    ewr(E_TDLEN, TX_N * sizeof(TxDesc));

    ewr(E_TDH, 0);

    ewr(E_TDT, 0);

    ewr(E_TIPG, 10 | (8 << 10) | (6 << 20));

    ewr(E_TCTL, TCTL_EN | TCTL_PSP | (0x10 << 4) | (0x40 << 12));

    net_present = 1;

    net_link = (erd(E_STATUS) & 2) ? 1 : 0;

    kprintf("[net] %s mac=%02x:%02x:%02x:%02x:%02x:%02x link=%d\n", net_driver, net_mac[0], net_mac[1], net_mac[2], net_mac[3], net_mac[4], net_mac[5], net_link);

    return 0;

}



static int eth_send(const uint8_t *dst, uint16_t type, const void *payload, int len) {

    if (!net_present || len > 1500) return -1;

    int i = tx_cur;

    if (!(tx_ring[i].status & 1)) i = (i + 1) % TX_N; /* try next descriptor */

    if (!(tx_ring[i].status & 1)) return -1;          /* ring full, drop */

    tx_cur = (i + 1) % TX_N;

    uint8_t *b = tx_buf[i];

    memcpy(b, dst, 6);

    memcpy(b + 6, net_mac, 6);

    b[12] = (uint8_t)(type >> 8); b[13] = (uint8_t)(type & 0xFF);

    memcpy(b + 14, payload, (size_t)len);

    int total = len + 14;

    if (total < 60) { memset(b + total, 0, (size_t)(60 - total)); total = 60; }

    tx_ring[i].addr = (uint64_t)(uintptr_t)b;

    tx_ring[i].length = (uint16_t)total;

    tx_ring[i].cso = 0; tx_ring[i].css = 0; tx_ring[i].special = 0;

    tx_ring[i].status = 0;

    tx_ring[i].cmd = TXD_CMD_EOP | TXD_CMD_IFCS | TXD_CMD_RS;

    __asm__ volatile("" ::: "memory");

    ewr(E_TDT, (uint32_t)tx_cur);

    return 0;

}



/* ---------------- ARP ---------------- */

typedef struct { uint32_t ip; uint8_t mac[6]; int valid; uint64_t ts; } ArpEnt;

static ArpEnt arp_cache[8];



static void arp_update(uint32_t ip, const uint8_t *mac) {

    int slot = -1;

    for (int i = 0; i < 8; i++) { if (arp_cache[i].valid && arp_cache[i].ip == ip) { slot = i; break; } if (slot < 0 && !arp_cache[i].valid) slot = i; }

    if (slot < 0) slot = 0;

    arp_cache[slot].ip = ip; memcpy(arp_cache[slot].mac, mac, 6); arp_cache[slot].valid = 1; arp_cache[slot].ts = ktime_ms();

}

static int arp_lookup(uint32_t ip, uint8_t *mac) {

    for (int i = 0; i < 8; i++) if (arp_cache[i].valid && arp_cache[i].ip == ip) { memcpy(mac, arp_cache[i].mac, 6); return 1; }

    return 0;

}

static void arp_request(uint32_t ip) {

    uint8_t pkt[28];

    memset(pkt, 0, sizeof(pkt));

    pkt[0] = 0; pkt[1] = 1; pkt[2] = 8; pkt[3] = 0; pkt[4] = 6; pkt[5] = 4; pkt[6] = 0; pkt[7] = 1;

    memcpy(pkt + 8, net_mac, 6);

    pkt[14] = (uint8_t)(net_ip >> 24); pkt[15] = (uint8_t)(net_ip >> 16); pkt[16] = (uint8_t)(net_ip >> 8); pkt[17] = (uint8_t)net_ip;

    pkt[24] = (uint8_t)(ip >> 24); pkt[25] = (uint8_t)(ip >> 16); pkt[26] = (uint8_t)(ip >> 8); pkt[27] = (uint8_t)ip;

    uint8_t bcast[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

    eth_send(bcast, 0x0806, pkt, 28);

}

static void arp_input(const uint8_t *p, int len) {

    if (len < 28 || p[0] != 0 || p[1] != 1 || p[2] != 8 || p[3] != 0) return;

    uint32_t sip = ((uint32_t)p[14] << 24) | ((uint32_t)p[15] << 16) | ((uint32_t)p[16] << 8) | p[17];

    uint32_t tip = ((uint32_t)p[24] << 24) | ((uint32_t)p[25] << 16) | ((uint32_t)p[26] << 8) | p[27];

    uint16_t op = (uint16_t)((p[6] << 8) | p[7]);

    arp_update(sip, p + 8);

    if (op == 1 && net_ip && tip == net_ip) { /* request for us: reply */

        uint8_t r[28];

        memcpy(r, p, 28);

        r[6] = 0; r[7] = 2;

        memcpy(r + 8, net_mac, 6);

        r[14] = (uint8_t)(net_ip >> 24); r[15] = (uint8_t)(net_ip >> 16); r[16] = (uint8_t)(net_ip >> 8); r[17] = (uint8_t)net_ip;

        memcpy(r + 18, p + 8, 6);

        memcpy(r + 24, p + 14, 4);

        eth_send(p + 8, 0x0806, r, 28);

    }

}



/* ---------------- IP checksum ---------------- */

static uint16_t csum16(const void *data, int len) {

    const uint8_t *p = (const uint8_t *)data;

    uint32_t sum = 0;

    while (len > 1) { sum += (uint32_t)((p[0] << 8) | p[1]); p += 2; len -= 2; }

    if (len) sum += (uint32_t)(p[0] << 8);

    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);

    return (uint16_t)~sum;

}



/* ---------------- IPv4 + ICMP + UDP ---------------- */

static int ip_send(uint32_t dst_ip, uint8_t proto, const void *payload, int len) {

    if (!net_present || len > 1480) return -1;

    uint8_t pkt[1500];

    uint8_t *ip = pkt;

    memset(ip, 0, 20);

    ip[0] = 0x45; ip[1] = 0; ip[2] = (uint8_t)((20 + len) >> 8); ip[3] = (uint8_t)((20 + len) & 0xFF);

    ip[4] = 0; ip[5] = (uint8_t)(ktime_ms() & 0xFF); ip[6] = 0x40; ip[7] = 0; ip[8] = 64; /* TTL */

    ip[9] = proto;

    ip[12] = (uint8_t)(net_ip >> 24); ip[13] = (uint8_t)(net_ip >> 16); ip[14] = (uint8_t)(net_ip >> 8); ip[15] = (uint8_t)net_ip;

    ip[16] = (uint8_t)(dst_ip >> 24); ip[17] = (uint8_t)(dst_ip >> 16); ip[18] = (uint8_t)(dst_ip >> 8); ip[19] = (uint8_t)dst_ip;

    uint16_t c = csum16(ip, 20);

    ip[10] = (uint8_t)(c >> 8); ip[11] = (uint8_t)(c & 0xFF);

    memcpy(ip + 20, payload, (size_t)len);

    uint32_t nexthop = dst_ip;

    uint8_t dstmac[6];

    if (((dst_ip & net_mask) != (net_ip & net_mask)) && net_gw) nexthop = net_gw;

    if (dst_ip == 0xFFFFFFFFu) { memset(dstmac, 0xFF, 6); }

    else {

        if (!arp_lookup(nexthop, dstmac)) { arp_request(nexthop); return 0; /* caller will retry */ }

    }

    return eth_send(dstmac, 0x0800, pkt, 20 + len);

}



static int udp_send(uint32_t dst_ip, uint16_t sport, uint16_t dport, const void *data, int len) {

    uint8_t pkt[1490];

    memset(pkt, 0, 8);

    pkt[0] = (uint8_t)(sport >> 8); pkt[1] = (uint8_t)sport;

    pkt[2] = (uint8_t)(dport >> 8); pkt[3] = (uint8_t)dport;

    pkt[4] = (uint8_t)((len + 8) >> 8); pkt[5] = (uint8_t)((len + 8) & 0xFF);

    memcpy(pkt + 8, data, (size_t)len);

    return ip_send(dst_ip, 17, pkt, 8 + len);

}



/* ping tracking */

static volatile int ping_got = 0;

static volatile int ping_reply_seq = 0;

static volatile uint64_t ping_reply_ms = 0;



static void icmp_input(const uint8_t *ip, int ihl, const uint8_t *p, int len) {

    if (len < 8) return;

    uint8_t type = p[0];

    if (type == 8) { /* echo request -> reply */

        int rlen = len > 1480 ? 1480 : len;

        uint8_t r[1480];

        memcpy(r, p, (size_t)rlen);

        r[0] = 0; r[1] = 0; r[2] = 0; r[3] = 0;

        uint16_t c = csum16(r, rlen);

        r[2] = (uint8_t)(c >> 8); r[3] = (uint8_t)(c & 0xFF);

        uint32_t src = ((uint32_t)ip[12] << 24) | ((uint32_t)ip[13] << 16) | ((uint32_t)ip[14] << 8) | ip[15];

        ip_send(src, 1, r, rlen);

    } else if (type == 0) { /* echo reply */

        int seq = (p[6] << 8) | p[7];

        ping_reply_seq = seq;

        ping_reply_ms = ktime_ms();

        ping_got = 1;

    }

    (void)ihl;

}



/* ---------------- DHCP client ---------------- */

typedef struct __attribute__((packed)) {

    uint8_t op, htype, hlen, hops;

    uint32_t xid;

    uint16_t secs, flags;

    uint32_t ciaddr, yiaddr, siaddr, giaddr;

    uint8_t chaddr[16];

    uint8_t sname[64];

    uint8_t file[128];

    uint32_t magic;

    uint8_t options[312];

} DhcpPkt;



static uint32_t dhcp_xid = 0x4149524Cu;

static uint32_t dhcp_server = 0, dhcp_offer = 0;

static uint64_t dhcp_last_tx = 0;

static int dhcp_retries = 0;



static void dhcp_send(int msgtype) {

    DhcpPkt d;

    memset(&d, 0, sizeof(d));

    d.op = 1; d.htype = 1; d.hlen = 6; d.xid = HTONL(dhcp_xid);

    d.flags = HTONS(0x8000);

    memcpy(d.chaddr, net_mac, 6);

    d.magic = HTONL(0x63825363u);

    int o = 0;

    d.options[o++] = 53; d.options[o++] = 1; d.options[o++] = (uint8_t)msgtype;

    d.options[o++] = 61; d.options[o++] = 7; d.options[o++] = 1; memcpy(d.options + o, net_mac, 6); o += 6;

    d.options[o++] = 55; d.options[o++] = 3; d.options[o++] = 1; d.options[o++] = 3; d.options[o++] = 6;

    if (msgtype == 3) {

        d.options[o++] = 50; d.options[o++] = 4;

        d.options[o++] = (uint8_t)(dhcp_offer >> 24); d.options[o++] = (uint8_t)(dhcp_offer >> 16); d.options[o++] = (uint8_t)(dhcp_offer >> 8); d.options[o++] = (uint8_t)dhcp_offer;

        d.options[o++] = 54; d.options[o++] = 4;

        d.options[o++] = (uint8_t)(dhcp_server >> 24); d.options[o++] = (uint8_t)(dhcp_server >> 16); d.options[o++] = (uint8_t)(dhcp_server >> 8); d.options[o++] = (uint8_t)dhcp_server;

    }

    d.options[o++] = 255;

    int rc = udp_send(0xFFFFFFFFu, 68, 67, &d, (int)((uint8_t *)&d.options[o] - (uint8_t *)&d));

    dhcp_last_tx = ktime_ms();

}



static void dhcp_input(const uint8_t *p, int len) {

    if (len < 240) return;

    const DhcpPkt *d = (const DhcpPkt *)p;

    if (d->op != 2 || bswap32(d->xid) != dhcp_xid) return;

    if (memcmp(d->chaddr, net_mac, 6)) return;

    uint32_t yi = bswap32(d->yiaddr);

    int msg = 0; uint32_t mask = 0, gw = 0, dns = 0, server = 0;

    int o = 240;

    while (o < len) {

        uint8_t code = p[o++];

        if (code == 0) continue;

        if (code == 255) break;

        if (o >= len) break;

        uint8_t l = p[o++];

        if (o + l > len) break;

        if (code == 53 && l >= 1) msg = p[o];

        else if (code == 1 && l == 4) mask = ((uint32_t)p[o] << 24) | ((uint32_t)p[o + 1] << 16) | ((uint32_t)p[o + 2] << 8) | p[o + 3];

        else if (code == 3 && l >= 4) gw = ((uint32_t)p[o] << 24) | ((uint32_t)p[o + 1] << 16) | ((uint32_t)p[o + 2] << 8) | p[o + 3];

        else if (code == 6 && l >= 4) dns = ((uint32_t)p[o] << 24) | ((uint32_t)p[o + 1] << 16) | ((uint32_t)p[o + 2] << 8) | p[o + 3];

        else if (code == 54 && l == 4) server = ((uint32_t)p[o] << 24) | ((uint32_t)p[o + 1] << 16) | ((uint32_t)p[o + 2] << 8) | p[o + 3];

        o += l;

    }

    if (msg == 2 && yi) { /* OFFER */

        dhcp_offer = yi;

        dhcp_server = server;

        net_dhcp_state = 1;

        dhcp_send(3); /* REQUEST */

    } else if (msg == 5) { /* ACK */

        net_ip = yi;

        net_mask = mask ? mask : 0xFFFFFF00u;

        net_gw = gw;

        net_dns = dns;

        net_dhcp_state = 2;

        char ip[32], g[32], dn[32], m[32];

        ip_to_str(net_ip, ip, sizeof(ip)); ip_to_str(net_gw, g, sizeof(g)); ip_to_str(net_dns, dn, sizeof(dn)); ip_to_str(net_mask, m, sizeof(m));

        kprintf("[net] DHCP bound: ip=%s mask=%s gw=%s dns=%s\n", ip, m, g, dn);

    }

}



int net_dhcp_start(void) {

    if (!net_present) return -1;

    net_ip = 0; net_mask = 0; net_gw = 0; net_dns = 0;

    net_dhcp_state = 1;

    dhcp_retries = 0;

    dhcp_xid = 0x4149524Cu ^ (uint32_t)ktime_ms();

    dhcp_send(1);

    return 0;

}



/* ---------------- DNS ---------------- */

static volatile int dns_done = 0, dns_ok = 0;

static volatile uint16_t dns_id = 0;

static volatile uint32_t net_dns_result = 0;

static void dns_input(const uint8_t *p, int len) {

    if (len < 12) return;

    uint16_t id = (uint16_t)((p[0] << 8) | p[1]);

    if (id != dns_id) return;

    int an = (p[6] << 8) | p[7];

    int off = 12;

    /* skip questions */

    int qd = (p[4] << 8) | p[5];

    for (int q = 0; q < qd && off < len; q++) {

        while (off < len && p[off] != 0) { if (p[off] & 0xC0) { off = len; break; } off += p[off] + 1; }

        off += 5;

    }

    for (int a = 0; a < an && off + 10 <= len; a++) {

        if ((p[off] & 0xC0) == 0xC0) off += 2;

        else { while (off < len && p[off] != 0) off += p[off] + 1; off++; }

        if (off + 10 > len) break;

        uint16_t type = (uint16_t)((p[off] << 8) | p[off + 1]);

        uint16_t rdlen = (uint16_t)((p[off + 8] << 8) | p[off + 9]);

        off += 10;

        if (off + rdlen > len) break;

        if (type == 1 && rdlen == 4) {

            net_dns_result = ((uint32_t)p[off] << 24) | ((uint32_t)p[off + 1] << 16) | ((uint32_t)p[off + 2] << 8) | p[off + 3];

            dns_ok = 1; dns_done = 1;

            return;

        }

        off += rdlen;

    }

    dns_done = 1;

}



int net_dns_resolve(const char *name, uint32_t *ip_out) {

    if (!net_present) return -1;

    uint32_t ip = ip_parse(name);

    if (ip) { *ip_out = ip; return 0; }

    if (!net_dns) return -1;

    uint8_t q[512];

    memset(q, 0, 12);

    dns_id = (uint16_t)(0x1000 + (ktime_ms() & 0x0FFF));

    q[0] = (uint8_t)(dns_id >> 8); q[1] = (uint8_t)dns_id;

    q[2] = 1; /* RD */

    q[5] = 1; /* QDCOUNT=1 */

    int o = 12;

    const char *s = name;

    while (*s) {

        const char *dot = strchr(s, '.');

        int l = dot ? (int)(dot - s) : (int)strlen(s);

        if (l <= 0 || l > 63 || o + l + 2 >= (int)sizeof(q)) return -1;

        q[o++] = (uint8_t)l;

        memcpy(q + o, s, (size_t)l); o += l;

        s += l; if (*s == '.') s++;

    }

    q[o++] = 0;

    q[o++] = 0; q[o++] = 1; /* QTYPE A */

    q[o++] = 0; q[o++] = 1; /* QCLASS IN */

    dns_done = 0; dns_ok = 0;

    for (int tries = 0; tries < 3 && !dns_done; tries++) {

        udp_send(net_dns, 53000 + (dns_id & 0xFF), 53, q, o);

        uint64_t t0 = ktime_ms();

        while (!dns_done && ktime_ms() - t0 < 1200) { net_poll(); ktime_sleep_ms(5); }

    }

    if (!dns_ok) return -1;

    *ip_out = net_dns_result;

    return 0;

}



/* ---------------- IPv4 demux ---------------- */

static void ip_input(const uint8_t *p, int len) {

    if (len < 20 || (p[0] >> 4) != 4) return;

    int ihl = (p[0] & 0xF) * 4;

    if (ihl < 20 || ihl > len) return;

    int total = (p[2] << 8) | p[3];

    if (total > len) total = len;

    if (csum16(p, ihl) != 0) return;

    uint32_t src = ((uint32_t)p[12] << 24) | ((uint32_t)p[13] << 16) | ((uint32_t)p[14] << 8) | p[15];

    uint32_t dst = ((uint32_t)p[16] << 24) | ((uint32_t)p[17] << 16) | ((uint32_t)p[18] << 8) | p[19];

    if (net_ip && dst != net_ip && dst != 0xFFFFFFFFu && dst != (net_ip | ~net_mask)) return;

    uint8_t proto = p[9];

    const uint8_t *pl = p + ihl;

    int plen = total - ihl;

    if (proto == 1) {

        icmp_input(p, ihl, pl, plen);

    } else if (proto == 6 && plen >= 20) {

        tcp_input(pl, plen, src);

    } else if (proto == 17 && plen >= 8) {

        uint16_t sport = (uint16_t)((pl[0] << 8) | pl[1]), dport = (uint16_t)((pl[2] << 8) | pl[3]);

        int ul = (pl[4] << 8) | pl[5];

        if (ul >= 8 && ul - 8 <= plen - 8) {

            const uint8_t *ud = pl + 8; int udl = ul - 8;

            if (dport == 68) dhcp_input(ud, udl);

            else if (sport == 53 && (dport >= 53000)) dns_input(ud, udl);

        }

    }

    (void)src;

}



static void eth_input(const uint8_t *frame, int len) {

    if (len < 14) return;

    uint16_t type = (uint16_t)((frame[12] << 8) | frame[13]);

    if (type == 0x0806) arp_input(frame + 14, len - 14);

    else if (type == 0x0800) ip_input(frame + 14, len - 14);

}



void net_poll(void) {

    if (!net_present) return;

    net_link = (erd(E_STATUS) & 2) ? 1 : 0;

    while (1) {

        RxDesc *d = &rx_ring[rx_cur];

        if (!(d->status & 1)) break;

        int len = d->length;

        if ((d->status & 1) && len > 0 && len <= RX_BUFSZ) eth_input(rx_buf[rx_cur], len);

        d->status = 0;

        d->length = 0;

        int old = rx_cur;

        rx_cur = (rx_cur + 1) % RX_N;

        ewr(E_RDT, (uint32_t)old);

    }

    /* DHCP first attempt once the link comes up */

    if (net_link && net_dhcp_state == 0) net_dhcp_start();

    if (net_dhcp_state == 1 && ktime_ms() - dhcp_last_tx > 2000) {

        dhcp_retries++;

        if (dhcp_retries % 4 == 0) dhcp_xid = 0x4149524Cu ^ (uint32_t)ktime_ms();

        dhcp_send(1);

    }

}



/* ---------------- ping ---------------- */

int net_ping(uint32_t ip, int seq, int timeout_ms) {

    if (!net_present) return -1;

    uint8_t pkt[40];

    memset(pkt, 0, sizeof(pkt));

    pkt[0] = 8; pkt[1] = 0;

    pkt[4] = 0x12; pkt[5] = 0x34; /* id */

    pkt[6] = (uint8_t)(seq >> 8); pkt[7] = (uint8_t)seq;

    for (int i = 8; i < 40; i++) pkt[i] = (uint8_t)('A' + (i % 26));

    uint16_t c = csum16(pkt, 40);

    pkt[2] = (uint8_t)(c >> 8); pkt[3] = (uint8_t)(c & 0xFF);

    ping_got = 0;

    uint64_t t0 = ktime_ms();

    /* resolve ARP and retry a few times if the first send has no MAC yet */

    for (int tries = 0; tries < 6 && !ping_got; tries++) {

        ip_send(ip, 1, pkt, 40);

        uint64_t send_t = ktime_ms();

        while (!ping_got && ktime_ms() - send_t < 400) { net_poll(); ktime_sleep_ms(2); }

    }

    if (!ping_got) return -1;

    return (int)(ping_reply_ms - t0);

}



/* ==================== TCP (minimal) ==================== */

#define TCP_CLOSED 0

#define TCP_SYN_SENT 1

#define TCP_ESTABLISHED 2

#define TCP_FIN_WAIT1 3

#define TCP_FIN_WAIT2 4

#define TCP_CLOSE_WAIT 5

#define TCP_LAST_ACK 6

#define TCP_TIME_WAIT 7



static int tcp_state = TCP_CLOSED;

static uint32_t tcp_local_ip = 0;

static uint32_t tcp_remote_ip2 = 0;

static uint16_t tcp_local_port = 0;

static uint16_t tcp_remote_port = 0;

static uint32_t tcp_seq = 0;       /* our next seq to send */

static uint32_t tcp_ack_seq = 0;   /* next seq we expect from remote */

static uint32_t tcp_irs = 0;       /* initial remote seq */

static uint8_t tcp_rxbuf[65536];

static int tcp_rxlen = 0;

static int tcp_rxready = 0;

static int tcp_connect_done = 0;

static int tcp_error = 0;



static uint16_t tcp_checksum(uint32_t src, uint32_t dst, const uint8_t *seg, int seglen) {
    uint32_t sum = 0;
    uint8_t ph[12];
    ph[0] = (uint8_t)(src >> 24); ph[1] = (uint8_t)(src >> 16); ph[2] = (uint8_t)(src >> 8); ph[3] = (uint8_t)src;
    ph[4] = (uint8_t)(dst >> 24); ph[5] = (uint8_t)(dst >> 16); ph[6] = (uint8_t)(dst >> 8); ph[7] = (uint8_t)dst;
    ph[8] = 0; ph[9] = 6;
    ph[10] = (uint8_t)(seglen >> 8); ph[11] = (uint8_t)seglen;
    for (int i = 0; i < 12; i += 2) sum += ((uint32_t)ph[i] << 8) | ph[i+1];
    const uint8_t *p = seg;
    int len = seglen;
    while (len > 1) { sum += ((uint32_t)p[0] << 8) | p[1]; p += 2; len -= 2; }
    if (len) sum += (uint32_t)p[0] << 8;
    while (sum >> 16) sum = (sum & 0xFFFF) + (sum >> 16);
    return (uint16_t)~sum;
}



static void tcp_send_segment(uint8_t flags, const void *data, int dlen) {

    int hdrlen = 20;

    int tot = hdrlen + dlen;

    uint8_t seg[1600];

    memset(seg, 0, tot);

    /* src/dst ports */

    seg[0] = (uint8_t)(tcp_local_port >> 8); seg[1] = (uint8_t)tcp_local_port;

    seg[2] = (uint8_t)(tcp_remote_port >> 8); seg[3] = (uint8_t)tcp_remote_port;

    /* seq */

    seg[4] = (uint8_t)(tcp_seq >> 24); seg[5] = (uint8_t)(tcp_seq >> 16); seg[6] = (uint8_t)(tcp_seq >> 8); seg[7] = (uint8_t)tcp_seq;

    /* ack */

    seg[8] = (uint8_t)(tcp_ack_seq >> 24); seg[9] = (uint8_t)(tcp_ack_seq >> 16); seg[10] = (uint8_t)(tcp_ack_seq >> 8); seg[11] = (uint8_t)tcp_ack_seq;

    seg[12] = (uint8_t)((5 << 4)); /* data offset = 5 (20 bytes) */

    seg[13] = flags;

    /* window */

    seg[14] = 0x0F; seg[15] = 0xFF; /* 4095 */

    if (dlen > 0 && data) memcpy(seg + 20, data, dlen);

    /* checksum */

    uint16_t cs = tcp_checksum(tcp_local_ip, tcp_remote_ip2, seg, tot);

    seg[16] = (uint8_t)(cs >> 8); seg[17] = (uint8_t)cs;

    /* send via IP */

    ip_send(tcp_remote_ip2, 6, seg, tot);

    if (flags & 0x01) tcp_seq++; /* FIN */

    if (flags & 0x02) tcp_seq++; /* SYN */

    tcp_seq += dlen;

}



/* ==================== remote shell server (TCP port 2323) ==================== */
#define RS_PORT 2323
#define RS_BUF 2048
static int rs_state = 0; /* 0=listen 1=syn_rcvd 2=established */
static uint32_t rs_rip = 0;
static uint16_t rs_rport = 0;
static uint32_t rs_seq = 0, rs_ack = 0;
static char rs_rx[RS_BUF];
static int rs_rxlen = 0;
static volatile int rs_busy = 0;

static void rs_send_raw(uint8_t flags, const void *data, int dlen) {
    if (dlen > 1400) dlen = 1400;
    int tot = 20 + dlen;
    uint8_t seg[1600];
    memset(seg, 0, (size_t)tot);
    seg[0] = (uint8_t)(RS_PORT >> 8); seg[1] = (uint8_t)RS_PORT;
    seg[2] = (uint8_t)(rs_rport >> 8); seg[3] = (uint8_t)rs_rport;
    seg[4] = (uint8_t)(rs_seq >> 24); seg[5] = (uint8_t)(rs_seq >> 16); seg[6] = (uint8_t)(rs_seq >> 8); seg[7] = (uint8_t)rs_seq;
    seg[8] = (uint8_t)(rs_ack >> 24); seg[9] = (uint8_t)(rs_ack >> 16); seg[10] = (uint8_t)(rs_ack >> 8); seg[11] = (uint8_t)rs_ack;
    seg[12] = 5 << 4;
    seg[13] = flags;
    seg[14] = 0x1F; seg[15] = 0xFF;
    if (dlen > 0 && data) memcpy(seg + 20, data, (size_t)dlen);
    uint16_t cs = tcp_checksum(net_ip, rs_rip, seg, tot);
    seg[16] = (uint8_t)(cs >> 8); seg[17] = (uint8_t)cs;
    ip_send(rs_rip, 6, seg, tot);
    if (flags & 0x02) rs_seq++;
    if (flags & 0x01) rs_seq++;
    rs_seq += (uint32_t)dlen;
}

static void rs_send_all(const void *data, int len) {
    const uint8_t *p = (const uint8_t *)data;
    while (len > 0) {
        int n = len > 1400 ? 1400 : len;
        rs_send_raw(0x18, p, n);
        p += n;
        len -= n;
    }
}

typedef struct { char line[400]; } RsJob;
static void rs_worker(void *arg) {
    RsJob *j = (RsJob *)arg;
    char *out = (char *)kmalloc(65536);
    int n = 0;
    if (out) n = term_exec_capture(j->line, out, 65536);
    if (out && n > 0) rs_send_all(out, n);
    char prompt[] = "\r\nairlink> ";
    rs_send_all(prompt, (int)sizeof(prompt) - 1);
    if (out) kfree(out);
    kfree(j);
    rs_busy = 0;
}

static void rs_process_lines(void) {
    int start = 0;
    for (int i = 0; i < rs_rxlen; i++) {
        if (rs_rx[i] == '\r' || rs_rx[i] == '\n') {
            int linelen = i - start;
            if (linelen > 0 && !rs_busy) {
                RsJob *j = (RsJob *)kmalloc(sizeof(RsJob));
                if (j) {
                    int cl = linelen > 398 ? 398 : linelen;
                    memcpy(j->line, rs_rx + start, (size_t)cl);
                    j->line[cl] = 0;
                    rs_busy = 1;
                    if (kthread_spawn("remote", rs_worker, j) != 0) { kfree(j); rs_busy = 0; }
                }
            }
            start = i + 1;
        }
    }
    if (start > 0) {
        int remain = rs_rxlen - start;
        if (remain > 0) memmove(rs_rx, rs_rx + start, (size_t)remain);
        rs_rxlen = remain;
    }
    if (rs_rxlen >= RS_BUF - 1) rs_rxlen = 0;
}

static void rs_input(const uint8_t *p, int len, uint32_t src_ip) {
    uint16_t sport = (uint16_t)((p[0] << 8) | p[1]);
    uint32_t seq = ((uint32_t)p[4] << 24) | ((uint32_t)p[5] << 16) | ((uint32_t)p[6] << 8) | p[7];
    uint32_t ack = ((uint32_t)p[8] << 24) | ((uint32_t)p[9] << 16) | ((uint32_t)p[10] << 8) | p[11];
    int doff = (p[12] >> 4) * 4;
    if (doff < 20 || doff > len) return;
    uint8_t flags = p[13];
    int dlen = len - doff;
    const uint8_t *data = p + doff;
    if ((flags & 0x02) && !(flags & 0x10)) {
        rs_rip = src_ip;
        rs_rport = sport;
        rs_ack = seq + 1;
        rs_seq = (uint32_t)(ktime_ms() * 1000 + 1);
        rs_state = 1;
        rs_rxlen = 0;
        rs_send_raw(0x12, NULL, 0);
        return;
    }
    if (rs_state == 0) return;
    if (src_ip != rs_rip || sport != rs_rport) return;
    if (rs_state == 1) {
        if ((flags & 0x10) && ack == rs_seq) {
            rs_state = 2;
            char hello[] = "Airlink OS remote shell (type 'help')\r\nairlink> ";
            rs_send_all(hello, (int)sizeof(hello) - 1);
        } else return;
    }
    if (rs_state == 2) {
        if (dlen > 0 && seq == rs_ack) {
            int space = RS_BUF - 1 - rs_rxlen;
            int copy = dlen < space ? dlen : space;
            if (copy > 0) {
                memcpy(rs_rx + rs_rxlen, data, (size_t)copy);
                rs_rxlen += copy;
            }
            rs_ack = seq + (uint32_t)dlen;
            rs_send_raw(0x10, NULL, 0);
            rs_process_lines();
        }
        if (flags & 0x01) {
            rs_ack++;
            rs_send_raw(0x10, NULL, 0);
            rs_send_raw(0x11, NULL, 0);
            rs_state = 0;
            rs_rxlen = 0;
        }
    }
}

void tcp_input(const uint8_t *p, int len, uint32_t src_ip) {

    if (len < 20) return;

    uint16_t sport = (uint16_t)((p[0] << 8) | p[1]);

    uint16_t dport = (uint16_t)((p[2] << 8) | p[3]);

    if (dport == RS_PORT) { rs_input(p, len, src_ip); return; }
    if (dport != tcp_local_port) return;

    if (src_ip != tcp_remote_ip2) return;

    if (sport != tcp_remote_port) return;

    uint32_t seq = ((uint32_t)p[4] << 24) | ((uint32_t)p[5] << 16) | ((uint32_t)p[6] << 8) | p[7];

    uint32_t ack = ((uint32_t)p[8] << 24) | ((uint32_t)p[9] << 16) | ((uint32_t)p[10] << 8) | p[11];

    int doff = (p[12] >> 4) * 4;

    uint8_t flags = p[13];

    int dlen = len - doff;

    const uint8_t *data = p + doff;



    /* SYN-ACK */

    if (tcp_state == TCP_SYN_SENT && (flags & 0x12) == 0x12) {

        tcp_irs = seq;

        tcp_ack_seq = seq + 1;

        tcp_seq = ack;

        tcp_state = TCP_ESTABLISHED;

        tcp_connect_done = 1;

        /* send ACK */

        tcp_send_segment(0x10, NULL, 0);

        return;

    }

    /* data */

    if (tcp_state == TCP_ESTABLISHED) {

        if (dlen > 0) {

            if (seq == tcp_ack_seq) {

                int space = (int)sizeof(tcp_rxbuf) - tcp_rxlen;

                int copy = dlen < space ? dlen : space;

                if (copy > 0) {

                    memcpy(tcp_rxbuf + tcp_rxlen, data, copy);

                    tcp_rxlen += copy;

                    tcp_rxready = 1;

                }

                tcp_ack_seq = seq + dlen;

                tcp_send_segment(0x10, NULL, 0); /* ACK */

            }

        }

        if (flags & 0x01) { /* FIN */

            tcp_ack_seq++;

            tcp_send_segment(0x10, NULL, 0);

            tcp_state = TCP_CLOSE_WAIT;

        }

    }

    if (tcp_state == TCP_FIN_WAIT1 && (flags & 0x11) == 0x11) {

        tcp_ack_seq++;

        tcp_send_segment(0x10, NULL, 0);

        tcp_state = TCP_TIME_WAIT;

    }

}



int tcp_connect(uint32_t ip, uint16_t port) {

    tcp_state = TCP_CLOSED;

    tcp_rxlen = 0; tcp_rxready = 0; tcp_connect_done = 0; tcp_error = 0;

    tcp_local_ip = net_ip;

    tcp_remote_ip2 = ip;

    tcp_remote_port = port;

    tcp_local_port = 40000 + (uint16_t)(ktime_ms() & 0x3FFF);

    tcp_seq = (uint32_t)(ktime_ms() * 1000 + 1);

    tcp_ack_seq = 0;

    tcp_state = TCP_SYN_SENT;

    tcp_send_segment(0x02, NULL, 0); /* SYN */

    uint64_t t0 = ktime_ms();

    while (!tcp_connect_done && !tcp_error && ktime_ms() - t0 < 5000) {

        net_poll();

        ktime_sleep_ms(5);

    }

    if (!tcp_connect_done) { tcp_state = TCP_CLOSED; return -1; }

    return 0;

}



int tcp_send_data(const void *data, int len) {

    if (tcp_state != TCP_ESTABLISHED) return -1;

    tcp_send_segment(0x18, data, len); /* PSH+ACK */

    return len;

}



int tcp_recv_data(void *buf, int max, int timeout_ms) {

    uint64_t t0 = ktime_ms();

    while (tcp_rxlen == 0 && tcp_state == TCP_ESTABLISHED && ktime_ms() - t0 < (uint64_t)timeout_ms) {

        net_poll();

        ktime_sleep_ms(5);

    }

    if (tcp_rxlen == 0) return 0;

    int n = tcp_rxlen < max ? tcp_rxlen : max;

    memcpy(buf, tcp_rxbuf, n);

    /* shift remaining */

    if (n < tcp_rxlen) memmove(tcp_rxbuf, tcp_rxbuf + n, tcp_rxlen - n);

    tcp_rxlen -= n;

    if (tcp_rxlen == 0) tcp_rxready = 0;

    return n;

}



void tcp_close_conn(void) {

    if (tcp_state == TCP_ESTABLISHED) {

        tcp_send_segment(0x01, NULL, 0); /* FIN */

        tcp_state = TCP_FIN_WAIT1;

    }

    tcp_state = TCP_CLOSED;

}



int tcp_is_connected(void) { return tcp_state == TCP_ESTABLISHED; }



/* ==================== HTTP GET ==================== */

/* Downloads a file from a URL (http://host/path) into buf.

 * Returns the number of bytes downloaded, or -1 on error.

 */

int net_http_get(const char *url, void *buf, int maxsize) {

    char cur_url[512];

    snprintf(cur_url, sizeof(cur_url), "%s", url);

    for (int redir = 0; redir < 5; redir++) {

        /* parse URL */

        if (strncmp(cur_url, "http://", 7) != 0) return -1;

        const char *host = cur_url + 7;

        const char *path = strchr(host, '/');

        char hostname[128];
        uint16_t port = 80;

        if (path) { int hl = path - host; if (hl > 127) hl = 127; memcpy(hostname, host, hl); hostname[hl] = 0; }

        else { strcpy(hostname, host); path = "/"; }

        if (!path || !*path) path = "/";

        /* optional :port in the host part */
        char *colon = strchr(hostname, ':');
        if (colon) {
            int pv = atoi(colon + 1);
            if (pv > 0 && pv < 65536) port = (uint16_t)pv;
            *colon = 0;
        }

        /* resolve host */

        uint32_t ip = 0;

        if (net_dns_resolve(hostname, &ip) != 0) return -1;

        /* connect */

        if (tcp_connect(ip, port) != 0) return -1;

        /* send request */

        char req[1024];

                snprintf(req, sizeof(req), "GET %s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n", path, hostname);
        tcp_send_data(req, (int)strlen(req));

        /* receive response */

        char *out = (char *)buf;

        int total = 0;

        char tmp[4096];

        int header_done = 0;

        int is_redirect = 0;

        char location[512] = "";

        /* read until connection closes or buffer full */

        uint64_t t0 = ktime_ms();

        while (total < maxsize && ktime_ms() - t0 < 30000) {

            int n = tcp_recv_data(tmp, sizeof(tmp), 2000);

            if (n > 0) {

                t0 = ktime_ms();

                if (!header_done) {

                    char *hdr_end = NULL;

                    for (int i = 0; i <= n - 4; i++) {
                        if (tmp[i] == '\r' && tmp[i+1] == '\n' && tmp[i+2] == '\r' && tmp[i+3] == '\n') { hdr_end = tmp + i + 4; break; }
                    }


                    if (hdr_end) {

                        header_done = 1;

                        /* check status code */

                        if (strncmp(tmp, "HTTP/", 5) == 0) {

                            int code = 0;

                            const char *sp = strchr(tmp, ' ');

                            if (sp) code = atoi(sp + 1);

                            if (code == 301 || code == 302 || code == 303 || code == 307) {

                                is_redirect = 1;

                                /* find Location header */

                                char *loc = strstr(tmp, "Location:");

                                if (!loc) loc = strstr(tmp, "location:");

                                if (loc) {

                                    loc += 9;

                                    while (*loc == ' ') loc++;

                                    int li = 0;

                                    while (loc[li] && loc[li] != '\r' && loc[li] != '\n' && li < 511) { location[li] = loc[li]; li++; }


                                    location[li] = 0;

                                }

                            }

                        }

                        int body_len = n - (hdr_end - tmp);

                        if (body_len > 0 && total + body_len <= maxsize && !is_redirect) {

                            memcpy(out + total, hdr_end, body_len);

                            total += body_len;

                        }

                    }

                } else {

                    if (total + n <= maxsize) {

                        memcpy(out + total, tmp, n);

                        total += n;

                    } else {

                        int space = maxsize - total;

                        if (space > 0) { memcpy(out + total, tmp, space); total += space; }

                        break;

                    }

                }

            } else if (tcp_state != TCP_ESTABLISHED) {

                break;

            }

        }

        tcp_close_conn();

        if (is_redirect && location[0]) {

            snprintf(cur_url, sizeof(cur_url), "%s", location);

            total = 0;

            continue;

        }

        return total > 0 ? total : -1;

    }

    return -1;

}


#pragma once
#include "udp.h"
using ip4_addr_t=ip_addr_t;
inline const ip4_addr_t *ip_2_ip4(const ip_addr_t *ip) {return ip;}
inline std::uint32_t ip4_addr_get_u32(const ip4_addr_t *ip) {
    return std::uint32_t(ip->bytes[0]) | std::uint32_t(ip->bytes[1])<<8 |
           std::uint32_t(ip->bytes[2])<<16 | std::uint32_t(ip->bytes[3])<<24;
}
inline std::uint32_t lwip_ntohl(std::uint32_t ip) {return __builtin_bswap32(ip);}
struct netif {
    ip_addr_t address{}, mask{{255,255,255,0}};
    std::uint8_t hwaddr_len=6, hwaddr[6]={2,3,4,5,6,7};
};
inline const ip_addr_t *netif_ip4_addr(const netif *n) {return &n->address;}
inline const ip_addr_t *netif_ip4_netmask(const netif *n) {return &n->mask;}
inline auto ip4_addr1(const ip_addr_t *a) {return a->bytes[0];}
inline auto ip4_addr2(const ip_addr_t *a) {return a->bytes[1];}
inline auto ip4_addr3(const ip_addr_t *a) {return a->bytes[2];}
inline auto ip4_addr4(const ip_addr_t *a) {return a->bytes[3];}

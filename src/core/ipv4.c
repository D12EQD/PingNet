// #include <assert.h>
// #include <string.h>
//
// #include "def.h"
// #include "ipv4.h"
// #include "lib/logger.h"
//
// // 4 1 8 首总偏
// #define IPV4HDR_HEADLEN_SIZE 4
// #define IPV4HDR_TOTALLEN_SIZE 1
// #define IPV4HDR_OFF_SIZE 8 
//
// // easy get
// #define ipv4_hdr_ver(h) ((h->ver_headlen) >> 4)
// #define ipv4_hdr_headlen(h) ((h->ver_headlen) & 0xF)
// #define ipv4_hdr_flag(h)   (((ntohs((h)->flag_off) >> 13) & 0x07))
// #define ipv4_hdr_MF(h)     (((ntohs((h)->flag_off) >> 13) & 0x01))
// #define ipv4_hdr_DF(h)     (((ntohs((h)->flag_off) >> 14) & 0x01))
// #define ipv4_hdr_OFFSET(h) ((ntohs((h)->flag_off) & 0x1FFF))
// #define ipv4_hdr_off(h) HOST_TO_NET_SHORT(((h->flag_off) & 0x1FFFF))
//
// #define IPV4_TIME_OUT_LIMIT 50 
// #define IP_HASH_TABLE_SIZE 512
//
// #define IPV4_ERROR 0
// #define IPV4_SUCCESS 1
// #define IPV4_DOING 2
// #define IPV4_UNKNOW 3
//
// struct ipv4_hash_val{
//     ip4_addr_t src_ip;
//     ip4_addr_t dest_ip;
//     u32 id;
//     u32 protocol;
//     Pbuffer * buf;
// };
//
// /* 路由查找*/
// ip4_addr_t ipv4_route(ip4_addr_t dest, NetInfo *netif){
//     // TODO : 增加路由表功能 实现最长掩码匹配算法之类的
//     if ((dest & netif->netmask) == (netif->ip_addr & netif->netmask)) {
//         return dest;  
//     }
//
//     return netif->gw;
// }
//
//
// static inline u16 mod2_checksum(void *hdr, int len) {
//     u16 *pos = (u16 *)hdr;
//     u32 sum = 0;
//
//     while (len > 1) {
//         sum += *pos++;
//         len -= 2;
//     }
//
//     // 处理奇数长度的剩余字节
//     if (len == 1) {
//         sum += *(uint8_t *)pos << 8;
//     }
//
//     while (sum >> 16) {
//         sum = (sum & 0xFFFF) + (sum >> 16);
//     }
//
//     return (u16)(~sum);
// }
//
//
// /*
// * 校验和 
// * usage:
// * - 作为检查ip数据报文 返回0代表正常
// * - 作为获取ip校验码，返回一个校验码
// */
// static inline void ipv4_hdr_print(Ipv4Head *h){
//     if (h == NULL) {
//         pr_cont_debug("IPv4 header: NULL\n");
//         return;
//     }
//
//     // Extract version and header length from ver_headlen
//     uint8_t version = (h->ver_headlen >> 4) & 0x0F;
//     uint8_t header_len = (h->ver_headlen & 0x0F) * 4;  // in bytes
//
//     // 先转换字节序，再提取标志和片偏移
//     u16 flag_off_host = ntohs(h->flag_off);
//     u16 flags = (flag_off_host >> 13) & 0x07;
//     u16 frag_offset = flag_off_host & 0x1FFF;
//
//     pr_cont_debug("========== IPv4 Header ==========\n");
//     pr_cont_debug("Version:            %u\n", version);
//     pr_cont_debug("Header Length:      %u bytes (%u words)\n", header_len, header_len / 4);
//     pr_cont_debug("TOS/DSCP+ECN:       0x%02X\n", h->tos);
//     pr_cont_debug("Total Length:       %u bytes\n", ntohs(h->total_len));
//     pr_cont_debug("Identification:     0x%04X (%u)\n", ntohs(h->id), ntohs(h->id));
//     pr_cont_debug("Flags:              %s%s%s (0x%X)\n",
//            (flags & 0x04) ? "Reserved " : "",
//            (flags & 0x02) ? "DF " : "",
//            (flags & 0x01) ? "MF" : "",
//            flags);
//     pr_cont_debug("Fragment Offset:    %u (in 8-byte units)\n", frag_offset);
//     pr_cont_debug("TTL:                %u\n", h->ttl);
//     pr_cont_debug("Protocol:           %u\n", h->protocol);
//     pr_cont_debug("Checksum:           0x%04X\n", ntohs(h->checksum));
//
//     // IP地址也需要转换（inet_ntoa 需要网络字节序）
//     struct in_addr src_addr, dst_addr;
//     src_addr.s_addr = h->src_addr;
//     dst_addr.s_addr = h->dst_addr;
//     pr_cont_debug("Source IP:          %s\n", inet_ntoa(src_addr));
//     pr_cont_debug("Destination IP:     %s\n", inet_ntoa(dst_addr));
//     pr_cont_debug("================================\n");
// }
//
// // 验证头部 return true or false
// bool ipv4_validate(Pbuffer *buf) {
//     // 1. 基础长度检查（至少能装下标准 20 字节 IP 头）
//     if (pbuffer_readable(buf) < sizeof(Ipv4Head)) {
//         pr_cont_debug("IPv4 packet too short");
//         return false;
//     }
//
//     Ipv4Head *h = (Ipv4Head *)(buf->data);
//
//     uint8_t ver = ipv4_hdr_ver(h);
//     if (ver != 4) {
//         pr_cont_debug("Packet version is not IPv4: %d\n", ver);
//         return false;
//     }
//
//     uint8_t ihl = ipv4_hdr_headlen(h);
//     if (ihl != 5) {
//         pr_cont_debug("IPv4 IHL error: %d (not 5)\n", ihl);
//         return false;
//     }
//
//     u16 header_len = ihl * IPV4HDR_HEADLEN_SIZE;
//     if (buf->len < header_len) {
//         pr_cont_debug("Buffer too short for IP options: %u < %u\n", buf->len, header_len);
//         return false;
//     }
//
//     u16 total_len = ntohs(h->total_len);
//     if (total_len < header_len) {
//         pr_cont_debug("IPv4 total_len error: %u < header_len %u\n", total_len, header_len);
//         return false;
//     }
//
//     if (h->ttl == 0) {
//         pr_cont_debug("IPv4 TTL is 0\n");
//         return false;
//     }
//
//     if (mod2_checksum(h, ipv4_hdr_headlen(h) * IPV4HDR_HEADLEN_SIZE) != 0) {
//         pr_cont_debug("IPv4 checksum error\n");
//         return false;
//     }
//
//     ipv4_hdr_print(h);
//     return true;    
// }
//
// static inline bool ipv4_remove_head(Pbuffer *buf){
//     Pbuffer *temp = buf;
//
//     u32 total_len = 0;
//     while (buf){
//         if (!buffer_remove_head(buf, sizeof(Ipv4Head))){
//             pr_cont_debug("buffer_remove_head function failed\n");
//             return false;
//         }
//         total_len += buf->len;
//         buf = buf->next;
//     }
//
//     buf = temp;
//     while (buf){
//         buf->tot_len = total_len;
//         buf = buf->next;
//     }
//
//     return true;
// }
//
// bool ipv4_input(Pbuffer *buf, NetInfo *netif){
//     if (!ipv4_validate(buf)){
//         pr_cont_debug("ipv4 packet head error\n");
//         return false;
//     }else{
//         pr_cont_debug("ipv4 packet head is ok\n");
//     }
//
//     Ipv4Head* h = (Ipv4Head*)(buf->data);
//
//     // 如果允许切片的话
//     int status = 0;
//     if (ipv4_hdr_DF(h) == 0){
//         status = ipv4_reassemble(&buf);
//
//         switch (status){
//             case IPV4_ERROR:
//                 pr_cont_debug("ipv4_reassemble failed\n");
//                 return false;
//             case IPV4_DOING:
//                 pr_cont_debug("ipv4_reassemble is doing for id[%u] now......\n", ntohs(h->id));
//                 break;
//             case IPV4_SUCCESS:
//                 pr_cont_debug("ipv4_reassemble finish id[%u]\n", ntohs(h->id));
//                 break;
//             default:
//                 pr_cont_debug("ipv4_reassemble unknow error\n");
//                 break;
//         }
//     }else{
//         pr_cont_debug("skip ipv4_reassemble\n");
//     }
//
//     // h = (Ipv4Head*)(buf->data);
//     ip4_addr_t sip = h->src_addr; 
//     ip4_addr_t dip = h->dst_addr;
//
//     if (!ipv4_remove_head(buf)){
//         pr_cont_debug("remove ipv4 head failed\n");
//         return false;
//     }
//
//     uint8_t protocol = h->protocol;
//     // switch (protocol){
//     //     case IP_PROTO_TCP:
//     //         return tcp_input(buf, netif, sip, dip);
//     //     case IP_PROTO_UDP:
//     //         return udp_input(buf, netif, sip, dip);
//     //     case IP_PROTO_ICMP:
//     //         return icmp_input(buf, netif);
//     //     default:
//     //         pr_cont_debug("unknow ipv4 protocol %d\n", protocol);
//     //         return false;
//     // } 
//
//     return true;
// }
//
// // 转发
// bool ipv4_forward(Pbuffer *buf, NetInfo *netif){
//
// }
//
// // 发送（自动选路）
// bool ipv4_output(
//     Pbuffer *buf, 
//     NetInfo *netif, 
//     ip4_addr_t dest, 
//     ip4_addr_t src, 
//     uint8_t ttl, 
//     uint8_t protocol){
//
//     return true;
// }
//
// // 发送到指定接口
// bool ipv4_output_if(
//     Pbuffer *buf, 
//     NetInfo *netif, 
//     ip4_addr_t dest, 
//     ip4_addr_t src, 
//     uint8_t ttl, 
//     uint8_t protocol){
//
//     return true;
// }
//
// bool ipv4_fragment(Pbuffer *buf, NetInfo *netif, ip4_addr_t dest){
//     return false;
// }


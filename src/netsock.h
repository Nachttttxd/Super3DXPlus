/* UDP sockets the same on Winsock and POSIX (net.c, vs_host.c, nat.c): the types and the few calls that differ. */
#ifndef NETSOCK_H
#define NETSOCK_H

#include <stdint.h>

#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
typedef SOCKET net_fd;
#define NET_NOFD INVALID_SOCKET
#define net_fd_ok(fd) ((fd) != INVALID_SOCKET)
static inline int net_sock_init(void) {
  static int done;
  if (!done) {
    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w) != 0) return -1;
    done = 1;
  }
  return 0;
}
static inline void net_fd_close(net_fd fd) { closesocket(fd); }
static inline void net_fd_nonblock(net_fd fd) {
  u_long on = 1;
  ioctlsocket(fd, FIONBIO, &on);
  /* and no "connection reset" from a UDP socket: Windows turns the ICMP answer to a packet sent to a closed port (a player whose game has gone,
   * still sent to until it times out) into an error on the next receive, which ended each frame's reading after one packet: every machine's
   * packets queued up behind it, seconds late, until the player was dropped */
#ifndef SIO_UDP_CONNRESET
#define SIO_UDP_CONNRESET _WSAIOW(IOC_VENDOR, 12)
#endif
  BOOL off = FALSE;
  DWORD got = 0;
  WSAIoctl(fd, SIO_UDP_CONNRESET, &off, sizeof off, NULL, 0, &got, NULL, NULL);
}
/* a UDP port taken by no other socket (Winsock's SO_REUSEADDR would let a second one share it, and the packets go to either) */
static inline void net_fd_exclusive(net_fd fd) {
  int one = 1;
  setsockopt(fd, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&one, sizeof one);
}
typedef int net_len;
typedef int net_ssize;

/* this machine's IPv4 networks (up, not the loopback): each one's address and mask (host order), at most max, the count back. A VPN's
 * adapter is one (Radmin's 26.x.x.x/8, Hamachi's 25.x.x.x/8): the LAN games are looked for and answered on it too (issue 107) */
static inline int net_ifs(uint32_t *ip, uint32_t *mask, int max) {
  int n = 0;
  if (net_sock_init() != 0) return 0;
  SOCKET s = socket(AF_INET, SOCK_DGRAM, 0);
  if (s == INVALID_SOCKET) return 0;
  INTERFACE_INFO l[32];
  DWORD got = 0;
  if (WSAIoctl(s, SIO_GET_INTERFACE_LIST, NULL, 0, l, sizeof l, &got, NULL, NULL) == 0)
    for (DWORD k = 0; k < got / sizeof l[0] && n < max; ++k) {
      if (!(l[k].iiFlags & IFF_UP) || (l[k].iiFlags & IFF_LOOPBACK) || l[k].iiAddress.Address.sa_family != AF_INET) continue;
      ip[n] = ntohl(l[k].iiAddress.AddressIn.sin_addr.s_addr), mask[n] = ntohl(l[k].iiNetmask.AddressIn.sin_addr.s_addr), ++n;
    }
  closesocket(s);
  return n;
}
#define NET_SOCKOPT(p) ((const char *)(p))
#else
#include <arpa/inet.h>
#include <fcntl.h>
#include <ifaddrs.h>
#ifdef __ANDROID__
#include <dlfcn.h>
#endif
#include <net/if.h>
#include <netdb.h>
#include <netinet/in.h>
#include <sys/select.h>
#include <sys/time.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>
typedef int net_fd;
#define NET_NOFD (-1)
#define net_fd_ok(fd) ((fd) >= 0)
static inline int net_sock_init(void) { return 0; }
static inline void net_fd_close(net_fd fd) { close(fd); }
static inline void net_fd_nonblock(net_fd fd) { fcntl(fd, F_SETFL, fcntl(fd, F_GETFL, 0) | O_NONBLOCK); }
static inline void net_fd_exclusive(net_fd fd) { (void)fd; } /* (a bound UDP port is refused to a second bind without SO_REUSEADDR) */
typedef socklen_t net_len;
typedef ssize_t net_ssize;
#define NET_SOCKOPT(p) (p)
/* (as the Winsock one above) */
static inline int net_ifs(uint32_t *ip, uint32_t *mask, int max) {
  struct ifaddrs *a, *i;
  int n = 0;
#if defined(__ANDROID__) && __ANDROID_API__ < 24
  /* (Lite, Android 5 to 6: getifaddrs came to the system's libc with 7, looked up there) */
  static int (*get_ifs)(struct ifaddrs **);
  static void (*free_ifs)(struct ifaddrs *);
  if (!get_ifs) get_ifs = (int (*)(struct ifaddrs **))dlsym(RTLD_DEFAULT, "getifaddrs"), free_ifs = (void (*)(struct ifaddrs *))dlsym(RTLD_DEFAULT, "freeifaddrs");
  if (!get_ifs || !free_ifs || get_ifs(&a) != 0) return 0;
#define freeifaddrs free_ifs
#else
  if (getifaddrs(&a) != 0) return 0;
#endif
  for (i = a; i && n < max; i = i->ifa_next) {
    if (!i->ifa_addr || !i->ifa_netmask || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK)) continue;
    ip[n] = ntohl(((struct sockaddr_in *)i->ifa_addr)->sin_addr.s_addr), mask[n] = ntohl(((struct sockaddr_in *)i->ifa_netmask)->sin_addr.s_addr), ++n;
  }
  freeifaddrs(a);
#undef freeifaddrs
  return n;
}
#endif

#endif

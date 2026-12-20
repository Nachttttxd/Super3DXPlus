/* The versus's network (net.c, vs_host.c: UDP sockets) left out: the Windows player has no LAN play yet, so every call
 * answers "no network". The calls' meanings are in net.h and vs_host.h. */
#include "net.h"
#include "vs_host.h"

#include <stdio.h>
#include <string.h>

int net_open(const char *host, int port, uint32_t id) { return (void)host, (void)port, (void)id, -1; }
void net_close(void) {}
int net_is_open(void) { return 0; }
void net_poll(double now, int status, const char *name, const unsigned char *profile, int profile_len) {
  (void)now, (void)status, (void)name, (void)profile, (void)profile_len;
}
const net_lobby *net_lobby_now(void) {
  static net_lobby none;
  return &none;
}
double net_silence(double now) { return (void)now, 1e9; }
void net_start(int ramp, int km, int song, int rules) { (void)ramp, (void)km, (void)song, (void)rules; }
int net_host_closed(void) { return 0; }
int net_take_go(net_go *go) { return (void)go, 0; }
void net_race_send(const unsigned char *packet, int len) { (void)packet, (void)len; }
int net_move(net_move_t *m) { (void)m; return 0; }
void net_send_code(int port, const char *code) { (void)port, (void)code; }
void net_race_receive(void) {}
void net_scan(double now, int on) { (void)now, (void)on; }
int net_found_list(net_found *out, int max) { return (void)out, (void)max, 0; }

int vs_host_open(uint32_t owner, int online) { return (void)owner, (void)online, -1; }
void vs_host_close(void) {}
int vs_host_is_open(void) { return 0; }
void vs_host_poll(double now, const char *name) { (void)now, (void)name; }
void vs_host_solo(int on) { (void)on; }
void vs_host_handoff(uint32_t to, const unsigned char *cfg, int cfg_len, double now) { (void)to, (void)cfg, (void)cfg_len, (void)now; }
int vs_host_handoff_state(char code[VS_HOST_MOVE_CODE], double *since) { (void)code, (void)since; return 0; }
int net_ping_ms(int pcb) { return (void)pcb, -1; }
void net_set_flash(int off) { (void)off; }
int net_flash_of(int pcb) { return (void)pcb, 0; }
void net_log_force(int on) { (void)on; }
int net_stats_text(char *out, int n) { return snprintf(out, (size_t)n, ""), 0; }
int log_scrub_file(const char *path) { return (void)path, -1; }
void log_mask_ip(const char *ip, char out[24]) { (void)ip, snprintf(out, 24, "[public ip hidden]"); }

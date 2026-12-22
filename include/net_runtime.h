
#ifndef YOLISH_NET_RUNTIME_H
#define YOLISH_NET_RUNTIME_H

#include "yolish.h"
#include <stdint.h>

/* shared last-error string, set by any ys_net_ or ys_tls_ failure and
   read by the y.net.last_error() builtin */
extern char g_net_err[256];
void ys_net_set_err(const char *msg);

/* y.net.* — TCP client/server sockets */
int64_t ys_net_connect(const char *host, int port);
int64_t ys_net_send(int64_t sock, const char *data, int len);
int64_t ys_net_recv(int64_t sock, char *buf, int maxlen);
void    ys_net_close(int64_t sock);
int64_t ys_net_listen(int port);
int64_t ys_net_accept(int64_t server_sock);
int     ys_net_set_timeout(int64_t sock, int ms);

/* y.net.udp_* — UDP datagram sockets */
int64_t ys_udp_socket(void);
int64_t ys_udp_bind(int port);
int64_t ys_udp_send(int64_t sock, const char *host, int port, const char *data, int len);
Val     ys_udp_recv(int64_t sock, int maxlen);

#ifdef YS_WITH_TLS
int64_t ys_tls_connect(const char *host, int port);
int64_t ys_tls_send(int64_t handle, const char *data, int len);
int64_t ys_tls_recv(int64_t handle, char *buf, int maxlen);
void    ys_tls_close(int64_t handle);
#endif

Val ys_http_request(const char *method, const char *url, const char *body, int body_len, const char *content_type);

typedef void (*ys_db_row_cb)(void *user_data, int ncol, char **colvals, char **colnames);

#ifdef YS_WITH_SQLITE
int64_t ys_db_sqlite_open(const char *path);
int     ys_db_sqlite_exec(int64_t handle, const char *sql);
void    ys_db_sqlite_close(int64_t handle);

int ys_db_sqlite_query(int64_t handle, const char *sql, int max_rows, ys_db_row_cb cb, void *user_data);
#endif

int64_t ys_db_pg_connect(const char *host, int port, const char *user, const char *password, const char *dbname);
int     ys_db_pg_exec(int64_t handle, const char *sql);
int     ys_db_pg_query(int64_t handle, const char *sql, int max_rows, ys_db_row_cb cb, void *user_data);
void    ys_db_pg_close(int64_t handle);

void ys_md5_hex(const void *data, size_t len, char out[33]);

/* y.map.* — hashmap engine (open addressing, linear probing) */
void ys_map_init(Val *m, int cap);
void ys_map_set(Val *m, Val k, Val v);
Val *ys_map_get(Val *m, Val k);
int  ys_map_delete(Val *m, Val k);
int  ys_map_count_live(Val *m);
int  ys_map_key_ok(Val *k);
int  ys_map_slot_empty(Val *k);
int  ys_map_slot_tomb(Val *k);

#endif
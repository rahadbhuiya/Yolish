#define _POSIX_C_SOURCE 200809L
#define _XOPEN_SOURCE 700
#include "yolish.h"
#include "net_runtime.h"
#include <string.h>
#include <stdlib.h>
#include <time.h>
#include <math.h>
#ifndef _WIN32
#  include <sys/stat.h>
#  include <dirent.h>
#  include <unistd.h>
#  include <sys/socket.h>
#  include <netinet/in.h>
#  include <netinet/tcp.h>
#  include <arpa/inet.h>
#  include <netdb.h>
#  include <fcntl.h>
#  include <errno.h>
#  include <poll.h>
#  include <signal.h>
#  include <sys/wait.h>
#  include <sys/time.h>
#  define YS_SOCK_INVALID (-1)
#else
#  ifndef WIN32_LEAN_AND_MEAN
#    define WIN32_LEAN_AND_MEAN
#  endif
#  include <winsock2.h>
#  include <ws2tcpip.h>
#  include <direct.h>
#  include <windows.h>
#  include <io.h>
  
#  define YS_SOCK_INVALID INVALID_SOCKET
#endif

#ifdef YS_WITH_TLS
#  include <openssl/ssl.h>
#  include <openssl/err.h>
#  include <openssl/x509v3.h>
#endif

#include "eval_internal.h"


Val ys_net_builtin(const char *name, Node **args, int argc, Env *env, int *handled) {
    *handled = 1;
    /* y.net.* — TCP client sockets (see ys_net_* helpers near top of file) */
    if(strcmp_u(name,"y.net.connect")==0){
        int s=(argc>1)?1:0;
        if(argc<s+2) return make_int(-1);
        Val hv=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val pv=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        const char *host=(hv.type==YS_STR)?hv.sval:"";
        int port=(int)val_int(pv);
        return make_int(ys_net_connect(host,port));
    }
    if(strcmp_u(name,"y.net.send")==0){
        int s=(argc>1)?1:0;
        if(argc<s+2) return make_int(-1);
        Val sv=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val dv=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        if(dv.type!=YS_STR) return make_int(-1);
        return make_int(ys_net_send(val_int(sv), dv.sval, dv.slen));
    }
    if(strcmp_u(name,"y.net.recv")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_str("");
        Val sv=eval_node(args[s],env); if(g_throwing) return make_nil();
        int maxlen=1024;
        if(argc>s+1){ Val mv=eval_node(args[s+1],env); if(g_throwing) return make_nil(); maxlen=(int)val_int(mv); }
        if(maxlen<=0) maxlen=1024;
        char *buf=gc_alloc_str(maxlen+1);
        int64_t n=ys_net_recv(val_int(sv), buf, maxlen);
        if(n<=0){ return make_str(""); }
        buf[n]=0;
        Val r=make_nil(); r.type=YS_STR; r.sval=buf; r.slen=(int)n;
        return r;
    }
    if(strcmp_u(name,"y.net.close")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_nil();
        Val sv=eval_node(args[s],env); if(g_throwing) return make_nil();
        ys_net_close(val_int(sv));
        return make_nil();
    }
    if(strcmp_u(name,"y.net.last_error")==0){
        return make_str(g_net_err);
    }
    if(strcmp_u(name,"y.net.listen")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_int(-1);
        Val pv=eval_node(args[s],env); if(g_throwing) return make_nil();
        return make_int(ys_net_listen((int)val_int(pv)));
    }
    if(strcmp_u(name,"y.net.accept")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_int(-1);
        Val sv=eval_node(args[s],env); if(g_throwing) return make_nil();
        return make_int(ys_net_accept(val_int(sv)));
    }
    if(strcmp_u(name,"y.net.set_timeout")==0){
        int s=(argc>1)?1:0;
        if(argc<s+2) return make_bool(0);
        Val sv=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val mv=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        return make_bool(ys_net_set_timeout(val_int(sv), (int)val_int(mv)));
    }

   
    if(strcmp_u(name,"y.net.udp_socket")==0){
        return make_int(ys_udp_socket());
    }
    if(strcmp_u(name,"y.net.udp_bind")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_int(-1);
        Val pv=eval_node(args[s],env); if(g_throwing) return make_nil();
        return make_int(ys_udp_bind((int)val_int(pv)));
    }
    if(strcmp_u(name,"y.net.udp_send")==0){
        int s=(argc>1)?1:0;
        if(argc<s+4) return make_int(-1);
        Val sv=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val hv=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        Val pv=eval_node(args[s+2],env); if(g_throwing) return make_nil();
        Val dv=eval_node(args[s+3],env); if(g_throwing) return make_nil();
        if(hv.type!=YS_STR || dv.type!=YS_STR) return make_int(-1);
        return make_int(ys_udp_send(val_int(sv), hv.sval, (int)val_int(pv), dv.sval, dv.slen));
    }
    if(strcmp_u(name,"y.net.udp_recv")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_nil();
        Val sv=eval_node(args[s],env); if(g_throwing) return make_nil();
        int maxlen=1024;
        if(argc>s+1){ Val mv=eval_node(args[s+1],env); if(g_throwing) return make_nil(); maxlen=(int)val_int(mv); }
        return ys_udp_recv(val_int(sv), maxlen);
    }
    if(strcmp_u(name,"y.net.udp_close")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_nil();
        Val sv=eval_node(args[s],env); if(g_throwing) return make_nil();
        ys_net_close(val_int(sv));
        return make_nil();
    }

   
    if(strcmp_u(name,"y.net.tls_connect")==0){
#ifdef YS_WITH_TLS
        int s=(argc>1)?1:0;
        if(argc<s+2) return make_int(-1);
        Val hv=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val pv=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        return make_int(ys_tls_connect(hv.type==YS_STR?hv.sval:"", (int)val_int(pv)));
#else
        ys_net_set_err("ys was built without TLS support (rebuild with -DYS_WITH_TLS -lssl -lcrypto)");
        return make_int(-1);
#endif
    }
    if(strcmp_u(name,"y.net.tls_send")==0){
#ifdef YS_WITH_TLS
        int s=(argc>1)?1:0;
        if(argc<s+2) return make_int(-1);
        Val sv=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val dv=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        if(dv.type!=YS_STR) return make_int(-1);
        return make_int(ys_tls_send(val_int(sv), dv.sval, dv.slen));
#else
        return make_int(-1);
#endif
    }
    if(strcmp_u(name,"y.net.tls_recv")==0){
#ifdef YS_WITH_TLS
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_str("");
        Val sv=eval_node(args[s],env); if(g_throwing) return make_nil();
        int maxlen=1024;
        if(argc>s+1){ Val mv=eval_node(args[s+1],env); if(g_throwing) return make_nil(); maxlen=(int)val_int(mv); }
        if(maxlen<=0) maxlen=1024;
        char *buf=gc_alloc_str(maxlen+1);
        int64_t n=ys_tls_recv(val_int(sv), buf, maxlen);
        if(n<=0) return make_str("");
        buf[n]=0;
        Val r=make_nil(); r.type=YS_STR; r.sval=buf; r.slen=(int)n;
        return r;
#else
        return make_str("");
#endif
    }
    if(strcmp_u(name,"y.net.tls_close")==0){
#ifdef YS_WITH_TLS
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_nil();
        Val sv=eval_node(args[s],env); if(g_throwing) return make_nil();
        ys_tls_close(val_int(sv));
        return make_nil();
#else
        return make_nil();
#endif
    }

   
    if(strcmp_u(name,"y.db.sqlite_open")==0){
#ifdef YS_WITH_SQLITE
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_int(-1);
        Val pv=eval_node(args[s],env); if(g_throwing) return make_nil();
        return make_int(ys_db_sqlite_open(pv.type==YS_STR?pv.sval:""));
#else
        ys_net_set_err("ys was built without SQLite support (rebuild with -DYS_WITH_SQLITE -lsqlite3)");
        return make_int(-1);
#endif
    }
    if(strcmp_u(name,"y.db.sqlite_exec")==0){
#ifdef YS_WITH_SQLITE
        int s=(argc>1)?1:0;
        if(argc<s+2) return make_int(-1);
        Val hv=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val qv=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        if(qv.type!=YS_STR) return make_int(-1);
        return make_int(ys_db_sqlite_exec(val_int(hv), qv.sval));
#else
        return make_int(-1);
#endif
    }
    if(strcmp_u(name,"y.db.sqlite_close")==0){
#ifdef YS_WITH_SQLITE
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_nil();
        Val hv=eval_node(args[s],env); if(g_throwing) return make_nil();
        ys_db_sqlite_close(val_int(hv));
        return make_nil();
#else
        return make_nil();
#endif
    }
    if(strcmp_u(name,"y.db.sqlite_query")==0){
#ifdef YS_WITH_SQLITE
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(256); result.arr_len=0;
        int s=(argc>1)?1:0;
        if(argc<s+2) return result;
        Val hv=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val qv=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        if(qv.type!=YS_STR) return result;
        ys_db_sqlite_query(val_int(hv), qv.sval, 255, ys_sqlite_query_row_cb, &result);
        return result;
#else
        ys_net_set_err("ys was built without SQLite support (rebuild with -DYS_WITH_SQLITE -lsqlite3)");
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(1); result.arr_len=0;
        return result;
#endif
    }

   
    if(strcmp_u(name,"y.db.pg_connect")==0){
        int s=(argc>1)?1:0;
        if(argc<s+5) return make_int(-1);
        Val hostv=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val portv=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        Val userv=eval_node(args[s+2],env); if(g_throwing) return make_nil();
        Val passv=eval_node(args[s+3],env); if(g_throwing) return make_nil();
        Val dbv=eval_node(args[s+4],env);   if(g_throwing) return make_nil();
        const char *host=(hostv.type==YS_STR)?hostv.sval:"";
        const char *user=(userv.type==YS_STR)?userv.sval:"";
        const char *pass=(passv.type==YS_STR)?passv.sval:"";
        const char *dbn =(dbv.type==YS_STR)?dbv.sval:"";
        return make_int(ys_db_pg_connect(host,(int)val_int(portv),user,pass,dbn));
    }
    if(strcmp_u(name,"y.db.pg_exec")==0){
        int s=(argc>1)?1:0;
        if(argc<s+2) return make_int(-1);
        Val hv=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val qv=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        if(qv.type!=YS_STR) return make_int(-1);
        return make_int(ys_db_pg_exec(val_int(hv), qv.sval));
    }
    if(strcmp_u(name,"y.db.pg_query")==0){
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(256); result.arr_len=0;
        int s=(argc>1)?1:0;
        if(argc<s+2) return result;
        Val hv=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val qv=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        if(qv.type!=YS_STR) return result;
        ys_db_pg_query(val_int(hv), qv.sval, 255, ys_sqlite_query_row_cb, &result);
        return result;
    }
    if(strcmp_u(name,"y.db.pg_close")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_nil();
        Val hv=eval_node(args[s],env); if(g_throwing) return make_nil();
        ys_db_pg_close(val_int(hv));
        return make_nil();
    }

    *handled = 0;
    return make_nil();
}

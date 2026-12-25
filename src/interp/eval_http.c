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

Val eval_http_builtin(const char *name, Node **args, int argc, Env *env){
    if(strcmp_u(name,"y.http.get")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_nil();
        Val uv=eval_node(args[s],env); if(g_throwing) return make_nil();
        if(uv.type!=YS_STR) return make_nil();
        return ys_http_request("GET", uv.sval, NULL, 0, NULL);
    }
    if(strcmp_u(name,"y.http.post")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_nil();
        Val uv=eval_node(args[s],env); if(g_throwing) return make_nil();
        if(uv.type!=YS_STR) return make_nil();
        Val bv=make_nil();
        if(argc>s+1){ bv=eval_node(args[s+1],env); if(g_throwing) return make_nil(); }
        const char *ctype="application/octet-stream";
        if(argc>s+2){
            Val cv=eval_node(args[s+2],env); if(g_throwing) return make_nil();
            if(cv.type==YS_STR) ctype=cv.sval;
        }
        const char *bdata = (bv.type==YS_STR) ? bv.sval : "";
        int blen = (bv.type==YS_STR) ? bv.slen : 0;
        return ys_http_request("POST", uv.sval, bdata, blen, ctype);
    }
    if(strcmp_u(name,"y.http.json")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_nil();
        Val v=eval_node(args[s],env); if(g_throwing) return make_nil();
        int64_t status=200;
        if(argc>s+1){
            Val sv=eval_node(args[s+1],env); if(g_throwing) return make_nil();
            if(sv.type==YS_INT) status=sv.ival;
        }
        static char jb[16384];
        int ji=0;
        #define HJ_CHR(c) do{ if(ji<16380) jb[ji++]=(c); }while(0)
        #define HJ_STR(p) do{ const char *_p=(p); while(*_p&&ji<16378) jb[ji++]=*_p++; }while(0)
        if(v.type==YS_MAP){
            HJ_CHR('{');
            int first=1;
            for(int i=0;i<v.map_obj->cap;i++){
                if(ys_map_slot_empty(&v.map_obj->keys[i])||ys_map_slot_tomb(&v.map_obj->keys[i])) continue;
                if(!first){ HJ_CHR(','); HJ_CHR(' '); }
                first=0;
                Val mk=v.map_obj->keys[i]; Val mv=v.map_obj->vals[i];
                if(mk.type==YS_STR){ HJ_CHR('"'); HJ_STR(mk.sval); HJ_CHR('"'); }
                else { char tmp[24]; int_to_str(mk.ival,tmp); HJ_CHR('"'); HJ_STR(tmp); HJ_CHR('"'); }
                HJ_CHR(':'); HJ_CHR(' ');
                if(mv.type==YS_STR){ HJ_CHR('"'); HJ_STR(mv.sval); HJ_CHR('"'); }
                else if(mv.type==YS_INT){ char tmp[24]; int_to_str(mv.ival,tmp); HJ_STR(tmp); }
                else if(mv.type==YS_FLOAT){ char tmp[32]; snprintf(tmp,sizeof(tmp),"%g",mv.fval); HJ_STR(tmp); }
                else if(mv.type==YS_BOOL){ HJ_STR(mv.bval?"true":"false"); }
                else HJ_STR("null");
            }
            HJ_CHR('}');
        } else if(v.type==YS_STRUCT){
            HJ_CHR('{');
            for(int i=0;i<v.st_obj->field_count;i++){
                if(i>0){ HJ_CHR(','); HJ_CHR(' '); }
                HJ_CHR('"'); HJ_STR(v.st_obj->field_names[i]); HJ_CHR('"'); HJ_CHR(':'); HJ_CHR(' ');
                Val fv=v.st_obj->field_vals[i];
                if(fv.type==YS_STR){ HJ_CHR('"'); HJ_STR(fv.sval); HJ_CHR('"'); }
                else if(fv.type==YS_INT){ char tmp[24]; int_to_str(fv.ival,tmp); HJ_STR(tmp); }
                else if(fv.type==YS_FLOAT){ char tmp[32]; snprintf(tmp,sizeof(tmp),"%g",fv.fval); HJ_STR(tmp); }
                else if(fv.type==YS_BOOL){ HJ_STR(fv.bval?"true":"false"); }
                else HJ_STR("null");
            }
            HJ_CHR('}');
        } else if(v.type==YS_ARR){
            HJ_CHR('[');
            for(int i=0;i<v.arr_len;i++){
                if(i>0){ HJ_CHR(','); HJ_CHR(' '); }
                Val el=v.arr_data[i];
                if(el.type==YS_STR){ HJ_CHR('"'); HJ_STR(el.sval); HJ_CHR('"'); }
                else if(el.type==YS_INT){ char tmp[24]; int_to_str(el.ival,tmp); HJ_STR(tmp); }
                else if(el.type==YS_FLOAT){ char tmp[32]; snprintf(tmp,sizeof(tmp),"%g",el.fval); HJ_STR(tmp); }
                else if(el.type==YS_BOOL){ HJ_STR(el.bval?"true":"false"); }
                else HJ_STR("null");
            }
            HJ_CHR(']');
        } else if(v.type==YS_STR){
            HJ_STR(v.sval);
        } else if(v.type==YS_INT){
            char tmp[24]; int_to_str(v.ival,tmp); HJ_STR(tmp);
        } else if(v.type==YS_BOOL){
            HJ_STR(v.bval?"true":"false");
        } else {
            HJ_STR("null");
        }
        #undef HJ_CHR
        #undef HJ_STR
        jb[ji]=0;
        Val resp=make_nil(); ys_map_init(&resp,8);
        ys_map_set(&resp,make_str("status"),make_int(status));
        ys_map_set(&resp,make_str("content_type"),make_str("application/json"));
        ys_map_set(&resp,make_str("body"),make_str(jb));
        return resp;
    }
    if(strcmp_u(name,"y.http.text")==0||strcmp_u(name,"y.http.html")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_nil();
        Val bv=eval_node(args[s],env); if(g_throwing) return make_nil();
        int64_t status=200;
        if(argc>s+1){
            Val sv=eval_node(args[s+1],env); if(g_throwing) return make_nil();
            if(sv.type==YS_INT) status=sv.ival;
        }
        const char *ct=(strcmp_u(name,"y.http.html")==0)?"text/html; charset=utf-8":"text/plain; charset=utf-8";
        Val resp=make_nil(); ys_map_init(&resp,8);
        ys_map_set(&resp,make_str("status"),make_int(status));
        ys_map_set(&resp,make_str("content_type"),make_str(ct));
        ys_map_set(&resp,make_str("body"),(bv.type==YS_STR)?bv:make_str(""));
        return resp;
    }
    if(strcmp_u(name,"y.http.serve")==0){
        int s=(argc>2)?1:0;
        if(argc<s+2) return make_nil();
        Val pv=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val fn=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        int64_t max_reqs=0;
        if(argc>s+2){
            Val mv=eval_node(args[s+2],env); if(g_throwing) return make_nil();
            if(mv.type==YS_INT) max_reqs=mv.ival;
        }
        if(fn.type!=YS_FN||!fn.fn_node) return make_bool(0);
        int64_t srv=ys_net_listen((int)val_int(pv));
        if(srv<0) return make_bool(0);
        int64_t handled=0;
        while(max_reqs==0||handled<max_reqs){
            int64_t cli=ys_net_accept(srv);
            if(cli<0) break;
            char reqbuf[65536];
            int64_t n=ys_net_recv(cli,reqbuf,(int)sizeof(reqbuf)-1);
            if(n>0){
                reqbuf[n]=0;
                char method[16]="GET";
                char raw_path[2048]="/";
                char *sp1=strchr(reqbuf,' ');
                if(sp1){
                    size_t mlen=(size_t)(sp1-reqbuf);
                    if(mlen>0&&mlen<sizeof(method)){ memcpy(method,reqbuf,mlen); method[mlen]=0; }
                    char *sp2=strchr(sp1+1,' ');
                    if(sp2){
                        size_t plen=(size_t)(sp2-(sp1+1));
                        if(plen>0&&plen<sizeof(raw_path)){ memcpy(raw_path,sp1+1,plen); raw_path[plen]=0; }
                    }
                }
                char path_only[2048];
                char query_str[2048]="";
                snprintf(path_only,sizeof(path_only),"%s",raw_path);
                char *qmark=strchr(path_only,'?');
                if(qmark){ *qmark=0; snprintf(query_str,sizeof(query_str),"%s",qmark+1); }
                const char *body_ptr="";
                char *hdr_end=strstr(reqbuf,"\r\n\r\n");
                if(hdr_end) body_ptr=hdr_end+4;

                Val req=make_nil(); ys_map_init(&req,8);
                ys_map_set(&req,make_str("method"),make_str(method));
                ys_map_set(&req,make_str("path"),make_str(path_only));
                ys_map_set(&req,make_str("query"),make_str(query_str));
                ys_map_set(&req,make_str("body"),make_str(body_ptr));

                Node *fd=fn.fn_node;
                Env *ce=(fn.fn_env)?((Env*)fn.fn_env):env;
                Env *fe=env_new(ce);
                if(fd->argc>0) env_def(fe,fd->field_names[0],req);
                g_returning=0;
                int saved=envidx;
                Val out=eval_block(fd->body,fe);
                env_restore(saved);
                if(g_returning){ memcpy(&out,&g_return_val,sizeof(Val)); g_returning=0; }

                int64_t status=200;
                const char *ctype="text/plain; charset=utf-8";
                const char *rbody="";
                int rlen=0;
                if(out.type==YS_MAP){
                    Val *sv=ys_map_get(&out,make_str("status"));
                    if(sv&&sv->type==YS_INT) status=sv->ival;
                    Val *cv=ys_map_get(&out,make_str("content_type"));
                    if(cv&&cv->type==YS_STR) ctype=cv->sval;
                    Val *bv=ys_map_get(&out,make_str("body"));
                    if(bv&&bv->type==YS_STR){ rbody=bv->sval; rlen=bv->slen; }
                } else if(out.type==YS_STR){
                    rbody=out.sval; rlen=out.slen;
                }
                const char *reason=(status==404)?"Not Found":(status==500)?"Internal Server Error":(status==201)?"Created":"OK";
                char hdr[512];
                int hlen=snprintf(hdr,sizeof(hdr),
                    "HTTP/1.1 %lld %s\r\nContent-Type: %s\r\nContent-Length: %d\r\nConnection: close\r\n\r\n",
                    (long long)status,reason,ctype,rlen);
                ys_net_send(cli,hdr,hlen);
                if(rlen>0) ys_net_send(cli,rbody,rlen);
                handled++;
            }
            ys_net_close(cli);
        }
        ys_net_close(srv);
        return make_int(handled);
    }

    /* y.map.* — hashmap (see ys_map_* engine near top of file) */
    return make_nil();
}

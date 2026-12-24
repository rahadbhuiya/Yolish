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


Val ys_math_str_builtin(const char *name, Node **args, int argc, Env *env, int *handled) {
    *handled = 1;
    /*  y.math  */
    if(strcmp_u(name,"y.math.sqrt")==0){
        int s0=(argc>1)?1:0; Val v=eval_node(args[s0],env);
        double d=val_float(v);
        if(d<0.0){ys_error(0,0,"sqrt of negative");return make_nil();}
        if(d==0.0) return v.type==YS_FLOAT?make_float(0.0):make_int(0);
        double x=d,y2=1.0;
        for(int _i=0;_i<60&&(x-y2)>0.000001;_i++){x=(x+y2)/2.0;y2=d/x;}
        if(v.type!=YS_FLOAT){int64_t ir=(int64_t)(x+0.5);return make_int(ir);}
        return make_float(x);
    }
    /* documented in README/DOCS.md alongside sqrt/pow/etc, but never
       actually implemented until now */
    if(strcmp_u(name,"y.math.sin")==0){
        int s0=(argc>1)?1:0; return make_float(sin(val_float(eval_node(args[s0],env))));
    }
    if(strcmp_u(name,"y.math.cos")==0){
        int s0=(argc>1)?1:0; return make_float(cos(val_float(eval_node(args[s0],env))));
    }
    if(strcmp_u(name,"y.math.tan")==0){
        int s0=(argc>1)?1:0; return make_float(tan(val_float(eval_node(args[s0],env))));
    }
    if(strcmp_u(name,"y.math.log")==0){
        int s0=(argc>1)?1:0; double d=val_float(eval_node(args[s0],env));
        if(d<=0.0){ys_error(0,0,"log of non-positive number");return make_nil();}
        return make_float(log(d));
    }
    if(strcmp_u(name,"y.math.pow")==0){
        int s0=(argc>1)?1:0;
        Val bv=eval_node(args[s0],env);
        Val ev=eval_node(args[s0+1],env);
        if(bv.type==YS_FLOAT||ev.type==YS_FLOAT){
            double res=1.0,base2=val_float(bv); int64_t e2=val_int(ev);
            for(int64_t i=0;i<(e2<0?-e2:e2);i++) res*=base2;
            if(e2<0) res=1.0/res;
            return make_float(res);
        }
        int64_t base=val_int(bv),exp2=val_int(ev),result=1;
        for(int64_t i=0;i<exp2;i++) result*=base;
        return make_int(result);
    }
    if(strcmp_u(name,"y.math.abs")==0){
        int s0=(argc>1)?1:0; Val v=eval_node(args[s0],env);
        if(v.type==YS_FLOAT) return make_float(v.fval<0.0?-v.fval:v.fval);
        int64_t iv=val_int(v); return make_int(iv<0?-iv:iv);
    }
    if(strcmp_u(name,"y.math.min")==0){
        int s0=(argc>1)?1:0;
        Val av=eval_node(args[s0],env);
        Val bv=eval_node(args[s0+1],env);
        if(av.type==YS_FLOAT||bv.type==YS_FLOAT)
            return val_float(av)<val_float(bv)?av:bv;
        return make_int(val_int(av)<val_int(bv)?val_int(av):val_int(bv));
    }
    if(strcmp_u(name,"y.math.max")==0){
        int s0=(argc>1)?1:0;
        Val av=eval_node(args[s0],env);
        Val bv=eval_node(args[s0+1],env);
        if(av.type==YS_FLOAT||bv.type==YS_FLOAT)
            return val_float(av)>val_float(bv)?av:bv;
        return make_int(val_int(av)>val_int(bv)?val_int(av):val_int(bv));
    }
    if(strcmp_u(name,"y.math.clamp")==0){
        int s0=(argc>1)?1:0;
        Val v=eval_node(args[s0],env);
        Val lv=eval_node(args[s0+1],env);
        Val hv=eval_node(args[s0+2],env);
        if(v.type==YS_FLOAT||lv.type==YS_FLOAT||hv.type==YS_FLOAT){
            double d=val_float(v),lo=val_float(lv),hi=val_float(hv);
            return make_float(d<lo?lo:d>hi?hi:d);
        }
        int64_t iv=val_int(v),lo=val_int(lv),hi=val_int(hv);
        return make_int(iv<lo?lo:iv>hi?hi:iv);
    }
    if(strcmp_u(name,"y.math.floor")==0){
        int s0=(argc>1)?1:0; Val v=eval_node(args[s0],env);
        if(v.type==YS_FLOAT){
            double d=v.fval; int64_t i=(int64_t)d;
            return make_int(d<0.0&&d!=(double)i?i-1:i);
        }
        return make_int(v.ival);
    }
    if(strcmp_u(name,"y.math.ceil")==0){
        int s0=(argc>1)?1:0; Val v=eval_node(args[s0],env);
        if(v.type==YS_FLOAT){
            double d=v.fval; int64_t i=(int64_t)d;
            return make_int(d>0.0&&d!=(double)i?i+1:i);
        }
        return make_int(v.ival);
    }
    if(strcmp_u(name,"y.math.round")==0){
        int s0=(argc>1)?1:0; Val v=eval_node(args[s0],env);
        if(v.type==YS_FLOAT) return make_int((int64_t)(v.fval>=0.0?v.fval+0.5:v.fval-0.5));
        return make_int(v.ival);
    }
    if(strcmp_u(name,"y.math.sign")==0){
        int s0=(argc>1)?1:0; int64_t v=val_int(eval_node(args[s0],env));
        return make_int(v>0?1:v<0?-1:0);
    }

    /*  y.string  */
   
    if(strcmp_u(name,"y.string.repeat")==0){
        int s0=(argc>1)?1:0;
        Val sv=eval_node(args[s0],env);
        int64_t n64=val_int(eval_node(args[s0+1],env));
        int slen=sv.slen;
        if(n64<0) n64=0;
        if(slen<0) slen=0;
        if(slen>0 && n64>YS_MAX_STR_BYTES/slen) return ys_throw_msg("string too large");
        int n2=(int)n64;
        int64_t total=(int64_t)slen*(int64_t)n2;
        char *buf=gc_alloc_str((int)total+1);
        int bi=0;
        for(int i=0;i<n2;i++)
            for(int j=0;j<slen;j++) buf[bi++]=sv.sval[j];
        buf[bi]=0;
        Val r=make_nil(); r.type=YS_STR; r.sval=buf; r.slen=bi;
        return r;
    }
    if(strcmp_u(name,"y.string.starts_with")==0){
        int s0=(argc>1)?1:0;
        Val sv=eval_node(args[s0],env);
        Val pv=eval_node(args[s0+1],env);
        int pl=str_len_u(pv.sval);
        int match=1; for(int i=0;i<pl;i++) if(sv.sval[i]!=pv.sval[i]){match=0;break;}
        return make_bool(match);
    }
    if(strcmp_u(name,"y.string.ends_with")==0){
        int s0=(argc>1)?1:0;
        Val sv=eval_node(args[s0],env);
        Val pv=eval_node(args[s0+1],env);
        int sl=str_len_u(sv.sval), pl=str_len_u(pv.sval);
        if(pl>sl) return make_bool(0);
        int match=1;
        for(int i=0;i<pl;i++) if(sv.sval[sl-pl+i]!=pv.sval[i]){match=0;break;}
        return make_bool(match);
    }
   
    if(strcmp_u(name,"y.string.replace")==0){
        int s0=(argc>1)?1:0;
        Val sv=eval_node(args[s0],env);
        Val from=eval_node(args[s0+1],env);
        Val to=eval_node(args[s0+2],env);
        int fl=from.slen, tl=to.slen, slen=sv.slen;
        /* pass 1: compute exact output length */
        int64_t outlen=0; int si=0;
        while(si<slen){
            int match=(fl>0);
            for(int i=0;i<fl&&match;i++) if(si+i>=slen||sv.sval[si+i]!=from.sval[i]) match=0;
            if(match){ outlen+=tl; si+=fl; }
            else { outlen+=1; si+=1; }
        }
        char *buf=gc_alloc_str((int)outlen+1);
        /* pass 2: fill */
        int bi=0; si=0;
        while(si<slen){
            int match=(fl>0);
            for(int i=0;i<fl&&match;i++) if(si+i>=slen||sv.sval[si+i]!=from.sval[i]) match=0;
            if(match){ for(int i=0;i<tl;i++) buf[bi++]=to.sval[i]; si+=fl; }
            else { buf[bi++]=sv.sval[si++]; }
        }
        buf[bi]=0;
        Val r=make_nil(); r.type=YS_STR; r.sval=buf; r.slen=bi;
        return r;
    }
    if(strcmp_u(name,"y.string.pad_left")==0){
        int s0=(argc>1)?1:0;
        Val sv=eval_node(args[s0],env);
        int width=(int)val_int(eval_node(args[s0+1],env));
        int sl=str_len_u(sv.sval);
        char buf[256]; int bi=0;
        for(int i=sl;i<width&&bi<254;i++) buf[bi++]=' ';
        for(int i=0;sv.sval[i]&&bi<254;i++) buf[bi++]=sv.sval[i];
        buf[bi]=0; return make_str(buf);
    }
    if(strcmp_u(name,"y.string.pad_right")==0){
        int s0=(argc>1)?1:0;
        Val sv=eval_node(args[s0],env);
        int width=(int)val_int(eval_node(args[s0+1],env));
        int sl=str_len_u(sv.sval);
        char buf[256]; int bi=0;
        for(int i=0;sv.sval[i]&&bi<254;i++) buf[bi++]=sv.sval[i];
        for(int i=sl;i<width&&bi<254;i++) buf[bi++]=' ';
        buf[bi]=0; return make_str(buf);
    }
    if(strcmp_u(name,"y.string.reverse")==0){
        int s0=(argc>1)?1:0;
        Val sv=eval_node(args[s0],env);
        int sl=str_len_u(sv.sval);
        char buf[256]; 
        for(int i=0;i<sl&&i<254;i++) buf[i]=sv.sval[sl-1-i];
        buf[sl<254?sl:254]=0; return make_str(buf);
    }

    *handled = 0;
    return make_nil();
}

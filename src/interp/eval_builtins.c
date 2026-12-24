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

/* ---- --sandbox: capability enforcement for builtins that touch the outside world.
   Without --sandbox nothing changes (backwards compatible). With it, every such
   builtin needs a capability given on the command line (--grant fs.read,net.connect);
   y.grant() is disabled so untrusted code cannot grant itself anything. */
int g_sandbox=0;
void ys_cap_grant(const char *name){
    if(!name||!name[0]||cap_is_granted(name)||g_granted_count>=MAX_GRANTED_CAPS) return;
    int gi=g_granted_count++; int i=0;
    while(name[i]&&i<63){ g_granted_caps[gi][i]=name[i]; i++; }
    g_granted_caps[gi][i]=0;
}
static const char *ys_sandbox_need(const char *n){
    if(!strncmp(n,"process.",8)) return "process.spawn";
    if(!strncmp(n,"y.fs.",5)){
        const char *f=n+5;
        if(!strcmp(f,"read")||!strcmp(f,"exists")||!strcmp(f,"list")||!strcmp(f,"size")||!strcmp(f,"is_dir")) return "fs.read";
        return "fs.write";                      /* default-deny for everything else in y.fs.* */
    }
    if(!strcmp(n,"y.bytes.read_file"))  return "fs.read";
    if(!strcmp(n,"y.bytes.write_file")) return "fs.write";
    if(!strncmp(n,"y.net.",6)){
        const char *f=n+6;
        if(!strcmp(f,"listen")||!strcmp(f,"accept")||!strcmp(f,"udp_bind")) return "net.listen";
        if(!strcmp(f,"close")||!strcmp(f,"last_error")||!strcmp(f,"set_timeout")||!strcmp(f,"udp_close")||!strcmp(f,"tls_close")) return NULL;
        return "net.connect";
    }
    if(!strncmp(n,"y.http.",7)){
        const char *f=n+7;
        if(!strcmp(f,"serve")) return "net.listen";
        if(!strcmp(f,"get")||!strcmp(f,"post")) return "net.connect";
        return NULL;
    }
    if(!strncmp(n,"y.db.",5)) return "db";
    if(!strncmp(n,"y.env.",6)) return (!strcmp(n+6,"get")||!strcmp(n+6,"get_or"))?"env.read":"env.write";
    return NULL;
}

Val call_builtin(const char *name,Node **args,int argc,Env *env){
    if(g_throwing) return make_nil();
    if(g_sandbox){
        if(!strcmp(name,"y.grant"))
            return ys_throw_msg("y.grant is disabled in --sandbox mode (use --grant on the command line)");
        const char *need=ys_sandbox_need(name);
        if(need && !cap_is_granted(need)){
            char em[200];
            snprintf(em,sizeof(em),"capability denied: '%.60s' requires '%s' (start with --grant %s)",name,need,need);
            return ys_throw_msg(em);
        }
    }

   
    if(strcmp_u(name,"y.replace")==0)
        return call_builtin("y.string.replace",args,argc,env);
    if(strcmp_u(name,"y.join")==0)
        return call_builtin("y.array.join",args,argc,env);
    if(strcmp_u(name,"y.repeat")==0)
        return call_builtin("y.string.repeat",args,argc,env);
    if(strcmp_u(name,"y.starts_with")==0)
        return call_builtin("y.string.starts_with",args,argc,env);
    if(strcmp_u(name,"y.ends_with")==0)
        return call_builtin("y.string.ends_with",args,argc,env);
    if(strcmp_u(name,"y.index_of")==0){
       
        int s0=(argc>1)?1:0;
        Val v0=eval_node(args[s0],env);
        if(g_throwing) return make_nil();
        if(v0.type==YS_STR){
            Val needle=make_nil(); if(argc>s0+1) needle=eval_node(args[s0+1],env);
            if(g_throwing) return make_nil();
            char *found=strstr(v0.sval, needle.sval?needle.sval:"");
            if(!found) return make_int(-1);
            return make_int((int64_t)(found - v0.sval));
        }
        /* array path: linear search for matching element */
        Val needle=make_nil(); if(argc>s0+1) needle=eval_node(args[s0+1],env);
        if(g_throwing) return make_nil();
        for(int i=0;i<v0.arr_len;i++){
            Val *el=&v0.arr_data[i];
            int eq=(el->type==needle.type);
            if(eq){
                if(el->type==YS_INT)        eq=(el->ival==needle.ival);
                else if(el->type==YS_FLOAT)  eq=(el->fval==needle.fval);
                else if(el->type==YS_BOOL)   eq=(el->bval==needle.bval);
                else if(el->type==YS_STR)    eq=(strcmp_u(el->sval,needle.sval)==0);
                else eq=0;
            }
            if(eq) return make_int(i);
        }
        return make_int(-1);
    }
    if(strcmp_u(name,"y.reverse")==0){
       
        int s0=(argc>1)?1:0;
        Val v0=eval_node(args[s0],env);
        if(g_throwing) return make_nil();
        if(v0.type==YS_STR){
            int sl=v0.slen;
            char *buf=gc_alloc_str(sl+1);
            for(int i=0;i<sl;i++) buf[i]=v0.sval[sl-1-i];
            buf[sl]=0;
            Val r=make_nil(); r.type=YS_STR; r.sval=buf; r.slen=sl;
            return r;
        }
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(v0.arr_len>0?v0.arr_len:1);
        result.arr_len=v0.arr_len; result.arr_cap=v0.arr_len;
        for(int i=0;i<v0.arr_len;i++) result.arr_data[i]=v0.arr_data[v0.arr_len-1-i];
        return result;
    }

    /* y.print */
    if(strcmp_u(name,"y.print")==0||strcmp_u(name,"print")==0){
        int s=(argc>1)?1:0;
        for(int i=s;i<argc;i++){
            Val _pv=eval_node(args[i],env);
            if(g_throwing) return make_nil();
            ys_print_val(_pv);
        }
        return make_nil();
    }
    /* y.println */
    if(strcmp_u(name,"y.println")==0||strcmp_u(name,"println")==0){
        int s=(argc>1)?1:0;
        for(int i=s;i<argc;i++){
            Val _pv=eval_node(args[i],env);
            if(g_throwing) return make_nil();
            ys_print_val(_pv);
        }
        puts("\n"); return make_nil();
    }
    /* y.input(prompt?) — print optional prompt then read a line from stdin */
    if(strcmp_u(name,"y.input")==0||strcmp_u(name,"input")==0){
        int s=(argc>1)?1:0;
        /* print prompt if given */
        if(argc>s){
            Val prompt=eval_node(args[s],env);
            if(prompt.type==YS_STR&&prompt.sval[0]){
                fputs(prompt.sval,stdout); fflush(stdout);
            }
        }
        static char ibuf[256]; int i=0; char c=0;
        while(i<255){if(fread(&c,1,1,stdin)!=1)break;if(c=='\n'||c=='\r')break;ibuf[i++]=c;}
        ibuf[i]=0; return make_str(ibuf);
    }
    /* y.input_int(prompt?) — read line and parse as int */
    if(strcmp_u(name,"y.input_int")==0){
        int s=(argc>1)?1:0;
        if(argc>s){
            Val prompt=eval_node(args[s],env);
            if(prompt.type==YS_STR&&prompt.sval[0]){fputs(prompt.sval,stdout);fflush(stdout);}
        }
        static char ibuf2[64]; int i=0; char c=0;
        while(i<63){if(fread(&c,1,1,stdin)!=1)break;if(c=='\n'||c=='\r')break;ibuf2[i++]=c;}
        ibuf2[i]=0;
        /* parse integer (handles negative) */
        int64_t v=0; int neg=0; int j=0;
        if(ibuf2[j]=='-'){neg=1;j++;}
        for(;ibuf2[j]>='0'&&ibuf2[j]<='9';j++) v=v*10+(ibuf2[j]-'0');
        return make_int(neg?-v:v);
    }
    /* y.input_float(prompt?) — read line and parse as float */
    if(strcmp_u(name,"y.input_float")==0){
        int s=(argc>1)?1:0;
        if(argc>s){
            Val prompt=eval_node(args[s],env);
            if(prompt.type==YS_STR&&prompt.sval[0]){fputs(prompt.sval,stdout);fflush(stdout);}
        }
        static char ibuf3[64]; int i=0; char c=0;
        while(i<63){if(fread(&c,1,1,stdin)!=1)break;if(c=='\n'||c=='\r')break;ibuf3[i++]=c;}
        ibuf3[i]=0;
        return make_float(strtod(ibuf3,NULL));
    }
    /* y.len */
    if(strcmp_u(name,"y.len")==0||strcmp_u(name,"len")==0){
        int s=(argc>1)?1:0;
        Val v=eval_node(args[s],env);
        if(v.type==YS_ARR) return make_int(v.arr_len);
        if(v.type==YS_MAP) return make_int(ys_map_count_live(&v));
        if(v.type==YS_BUF) return make_int(v.buf_len);
        if(v.type==YS_TENSOR) return make_int(v.ten_len);
        return make_int(str_len_u(v.sval));
    }
    /* y.abs */
    if(strcmp_u(name,"y.abs")==0||strcmp_u(name,"abs")==0){
        int s=(argc>1)?1:0;
        Val v=eval_node(args[s],env);
        if(v.type==YS_FLOAT) return make_float(v.fval<0.0?-v.fval:v.fval);
        return make_int(v.ival<0?-v.ival:v.ival);
    }
    /* y.str — convert any value to string */
    if(strcmp_u(name,"y.str")==0||strcmp_u(name,"str")==0){
        int s=(argc>1)?1:0;
        Val v=eval_node(args[s],env);
        static char b[8192];
        if(v.type==YS_STR)  return v;
        if(v.type==YS_FLOAT){
            snprintf(b,sizeof(b),"%.6f",v.fval);
            int dot=-1,last=0;
            for(int i=0;b[i];i++){if(b[i]=='.')dot=i;last=i;}
            if(dot>=0){while(last>dot+1&&b[last]=='0')last--;}
            b[last+1]=0;
            return make_str(b);
        }
        if(v.type==YS_BOOL) return make_str(v.ival?"true":"false");
        if(v.type==YS_NIL)  return make_str("nil");
        if(v.type==YS_ARR){
            int bi=0; b[bi++]='[';
            for(int i=0;i<v.arr_len&&bi<250;i++){
                if(i>0){b[bi++]=',';b[bi++]=' ';}
                Val item=v.arr_data[i];
                char tmp[64];
                if(item.type==YS_STR){ snprintf(tmp,sizeof(tmp),"%.62s",item.sval); }
                else { int_to_str(val_int(item),tmp); }
                int tl=(int)strlen(tmp);
                if(bi+tl<250){memcpy(b+bi,tmp,tl);bi+=tl;}
            }
            if(bi<254) b[bi++]=']';
            b[bi]=0; return make_str(b);
        }
        /* int / anything else */
        int_to_str(val_int(v),b); return make_str(b);
    }
    /* y.int — parse string to int, or truncate float */
    if(strcmp_u(name,"y.int")==0||strcmp_u(name,"int")==0){
        int s=(argc>1)?1:0;
        Val v=eval_node(args[s],env);
        if(v.type==YS_STR){
            int neg=0; int j=0;
            if(v.sval[j]=='-'){neg=1;j++;}
            int64_t r=0;
            for(;v.sval[j]>='0'&&v.sval[j]<='9';j++) r=r*10+(v.sval[j]-'0');
            return make_int(neg?-r:r);
        }
        if(v.type==YS_FLOAT) return make_int((int64_t)v.fval);
        if(v.type==YS_BOOL)  return make_int(v.ival?1:0);
        return make_int(val_int(v));
    }
    /* y.float — parse string to float, or convert int */
    if(strcmp_u(name,"y.float")==0||strcmp_u(name,"float")==0){
        int s=(argc>1)?1:0;
        Val v=eval_node(args[s],env);
        if(v.type==YS_FLOAT) return v;
        if(v.type==YS_STR){
            return make_float(strtod(v.sval,NULL));
        }
        return make_float((double)val_int(v));
    }
    /* y.bool — parse string/int to bool */
    if(strcmp_u(name,"y.bool")==0||strcmp_u(name,"bool")==0){
        int s=(argc>1)?1:0;
        Val v=eval_node(args[s],env);
        if(v.type==YS_BOOL) return v;
        if(v.type==YS_STR){
            int b2=(strcmp_u(v.sval,"true")==0
                  ||strcmp_u(v.sval,"1")==0
                  ||strcmp_u(v.sval,"yes")==0);
            return make_bool(b2);
        }
        return make_bool(val_int(v)!=0);
    }
    /* y.substr(s, start, len) */
    if(strcmp_u(name,"y.substr")==0||strcmp_u(name,"substr")==0){
        int s0=(argc>3)?1:0;
        Val sv=eval_node(args[s0],env);
        int start=(int)val_int(eval_node(args[s0+1],env));
        int slen2=(int)val_int(eval_node(args[s0+2],env));
        int total=str_len_u(sv.sval);
        if(start<0) start=0;
        if(start>total) start=total;
        if(slen2<0) slen2=0;
        if(start+slen2>total) slen2=total-start;
        char buf[256]; int bi=0;
        for(int i=start;i<start+slen2&&bi<254;i++) buf[bi++]=sv.sval[i];
        buf[bi]=0;
        return make_str(buf);
    }
    /* y.contains(s, sub) */
    if(strcmp_u(name,"y.contains")==0||strcmp_u(name,"contains")==0){
        int s0=(argc>2)?1:0;
        Val sv=eval_node(args[s0],env);
        Val sub=eval_node(args[s0+1],env);
        int slen2=str_len_u(sv.sval), sublen=str_len_u(sub.sval);
        if(sublen==0) return make_bool(1);
        for(int i=0;i<=slen2-sublen;i++){
            int match=1;
            for(int j=0;j<sublen;j++) if(sv.sval[i+j]!=sub.sval[j]){match=0;break;}
            if(match) return make_bool(1);
        }
        return make_bool(0);
    }
    /* y.upper(s) */
    if(strcmp_u(name,"y.upper")==0||strcmp_u(name,"upper")==0){
        int s0=(argc>1)?1:0;
        Val sv=eval_node(args[s0],env);
        char buf[256]; int i=0;
        while(sv.sval[i]&&i<254){
            char c=sv.sval[i];
            buf[i++]=(c>='a'&&c<='z')?(c-32):c;
        }
        buf[i]=0; return make_str(buf);
    }
    /* y.lower(s) */
    if(strcmp_u(name,"y.lower")==0||strcmp_u(name,"lower")==0){
        int s0=(argc>1)?1:0;
        Val sv=eval_node(args[s0],env);
        char buf[256]; int i=0;
        while(sv.sval[i]&&i<254){
            char c=sv.sval[i];
            buf[i++]=(c>='A'&&c<='Z')?(c+32):c;
        }
        buf[i]=0; return make_str(buf);
    }
    /* y.trim(s) */
    if(strcmp_u(name,"y.trim")==0||strcmp_u(name,"trim")==0){
        int s0=(argc>1)?1:0;
        Val sv=eval_node(args[s0],env);
        const char *p=sv.sval;
        while(*p==' '||*p=='\t'||*p=='\n'||*p=='\r') p++;
        int end=str_len_u(p);
        while(end>0&&(p[end-1]==' '||p[end-1]=='\t'||p[end-1]=='\n'||p[end-1]=='\r')) end--;
        char buf[256]; int i=0;
        while(i<end&&i<254){buf[i]=p[i];i++;}
        buf[i]=0; return make_str(buf);
    }
    /* y.split(s, sep) → array of strings */
    if(strcmp_u(name,"y.split")==0||strcmp_u(name,"split")==0){
        int s0=(argc>2)?1:0;
        Val sv=eval_node(args[s0],env);
        Val sep=eval_node(args[s0+1],env);
        int seplen=str_len_u(sep.sval);
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(32); result.arr_len=0;
        const char *cur2=sv.sval;
        if(seplen==0){
            result.arr_data[result.arr_len++]=make_str(sv.sval);
        } else {
            while(1){
                const char *found=0;
                int slen3=str_len_u(cur2);
                for(int i=0;i<=slen3-seplen;i++){
                    int m=1;
                    for(int j=0;j<seplen;j++) if(cur2[i+j]!=sep.sval[j]){m=0;break;}
                    if(m){found=cur2+i;break;}
                }
                if(!found){
                    if(result.arr_len<32) result.arr_data[result.arr_len++]=make_str(cur2);
                    break;
                }
                char chunk[256]; int ci=0;
                while(cur2+ci<found&&ci<254){chunk[ci]=cur2[ci];ci++;}
                chunk[ci]=0;
                if(result.arr_len<32) result.arr_data[result.arr_len++]=make_str(chunk);
                cur2=found+seplen;
            }
        }
        return result;
    }

    /* y.format("Hello {0}, age {1}", val1, val2) */
    if(strcmp_u(name,"y.format")==0||strcmp_u(name,"format")==0){
        int s0=(argc>1)?1:0;
        Val fmt=eval_node(args[s0],env);
        const char *f=fmt.sval;
        char buf[8192]; int bi=0;
        while(*f && bi<8190){
            if(*f=='{'){
                f++;
                /* parse index digit(s) */
                int idx=0;
                while(*f>='0'&&*f<='9'){idx=idx*10+(*f-'0');f++;}
                if(*f=='}') f++;
                int arg_idx=s0+1+idx;
                if(arg_idx<argc){
                    Val av=eval_node(args[arg_idx],env);
                    if(av.type==YS_INT){
                        int64_t v=av.ival; int neg=0;
                        if(v<0){neg=1;v=-v;}
                        char tb[32]; int ti=0;
                        do{tb[ti++]=(char)('0'+(v%10));v/=10;}while(v>0);
                        if(neg&&bi<8188) buf[bi++]='-';
                        while(ti>0&&bi<8188) buf[bi++]=tb[--ti];
                    } else if(av.type==YS_STR){
                        for(int i=0;av.sval[i]&&bi<8188;i++) buf[bi++]=av.sval[i];
                    } else if(av.type==YS_BOOL){
                        const char *bs=av.bval?"true":"false";
                        for(int i=0;bs[i]&&bi<8188;i++) buf[bi++]=bs[i];
                    } else if(av.type==YS_FLOAT){
                        char fb2[64];
                        snprintf(fb2,sizeof(fb2),"%.6f",av.fval);
                        int dot2=-1,last2=0;
                        for(int i=0;fb2[i];i++){if(fb2[i]=='.')dot2=i;last2=i;}
                        if(dot2>=0){while(last2>dot2+1&&fb2[last2]=='0')last2--;}
                        fb2[last2+1]=0;
                        for(int i=0;fb2[i]&&bi<8188;i++) buf[bi++]=fb2[i];
                    }
                }
            } else {
                buf[bi++]=*f++;
            }
        }
        buf[bi]=0;
        return make_str(buf);
    }

    /* y.map(arr, fn) → new array */
    {
        int handled = 0;
        Val res = ys_collections_builtin(name, args, argc, env, &handled);
        if (handled) return res;
    }
    /* y.typeof(val) → "int","float","str","bool","array","struct","fn","err","nil" */
    if(strcmp_u(name,"y.typeof")==0||strcmp_u(name,"typeof")==0){
        int s0=(argc>1)?1:0;
        Val v=eval_node(args[s0],env);
        const char *t="nil";
        if(v.type==YS_INT)    t="int";
        else if(v.type==YS_FLOAT)  t="float";
        else if(v.type==YS_STR)    t="str";
        else if(v.type==YS_BOOL)   t="bool";
        else if(v.type==YS_ARR)    t="array";
        else if(v.type==YS_STRUCT) t="struct";
        else if(v.type==YS_FN)     t="fn";
        else if(v.type==YS_CAP)    t="cap";
        else if(v.type==YS_ERR)    t="err";
        return make_str(t);
    }
    /* y.is_int / y.is_str / y.is_float / y.is_bool / y.is_array / y.is_fn / y.is_nil */
    if(strcmp_u(name,"y.is_int")==0)  { int s0=(argc>1)?1:0; return make_bool(eval_node(args[s0],env).type==YS_INT); }
    if(strcmp_u(name,"y.is_float")==0){ int s0=(argc>1)?1:0; return make_bool(eval_node(args[s0],env).type==YS_FLOAT); }
    if(strcmp_u(name,"y.is_str")==0)  { int s0=(argc>1)?1:0; return make_bool(eval_node(args[s0],env).type==YS_STR); }
    if(strcmp_u(name,"y.is_bool")==0) { int s0=(argc>1)?1:0; return make_bool(eval_node(args[s0],env).type==YS_BOOL); }
    if(strcmp_u(name,"y.is_array")==0){ int s0=(argc>1)?1:0; return make_bool(eval_node(args[s0],env).type==YS_ARR); }
    if(strcmp_u(name,"y.is_fn")==0)   { int s0=(argc>1)?1:0; return make_bool(eval_node(args[s0],env).type==YS_FN); }
    if(strcmp_u(name,"y.is_nil")==0)  { int s0=(argc>1)?1:0; return make_bool(eval_node(args[s0],env).type==YS_NIL); }
    if(strcmp_u(name,"y.is_err")==0)  {
        int s0=(argc>1)?1:0;
        Val v=eval_node(args[s0],env);
       
        int is_err = (v.type==YS_ERR) ||
                     (v.type==YS_STRUCT && strcmp_u(v.struct_name,"Error")==0);
        return make_bool(is_err);
    }

   
    if(strcmp_u(name,"y.grant")==0){
        int s0=(argc>1)?1:0;
        Val nv=eval_node(args[s0],env);
        if(nv.type==YS_STR && g_granted_count<MAX_GRANTED_CAPS && !cap_is_granted(nv.sval)){
            int gi=g_granted_count++;
            int i=0; while(nv.sval[i]&&i<63){g_granted_caps[gi][i]=nv.sval[i];i++;}
            g_granted_caps[gi][i]=0;
        }
        return make_nil();
    }
    /* y.capabilities() → array of currently-granted capability names */
    if(strcmp_u(name,"y.capabilities")==0){
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(g_granted_count>0?g_granted_count:1);
        result.arr_len=g_granted_count;
        for(int i=0;i<g_granted_count;i++) result.arr_data[i]=make_str(g_granted_caps[i]);
        return result;
    }
   
    if(strcmp_u(name,"y.has_cap")==0){
        int s0=(argc>2)?1:0;
        Val caps=eval_node(args[s0],env);
        Val nv=eval_node(args[s0+1],env);
        if(caps.type!=YS_ARR||nv.type!=YS_STR) return make_bool(0);
        for(int i=0;i<caps.arr_len;i++)
            if(caps.arr_data[i].type==YS_STR && strcmp_u(caps.arr_data[i].sval,nv.sval)==0)
                return make_bool(1);
        return make_bool(0);
    }

    /* y.error(message, code) → Error struct */
    if(strcmp_u(name,"y.error")==0||strcmp_u(name,"error")==0){
        int s0=(argc>1)?1:0;
        Val msg=eval_node(args[s0],env);
        Val code=make_int(0);
        if(argc>s0+1) code=eval_node(args[s0+1],env);
        /* build Error struct */
        Val v=make_nil(); v.type=YS_STRUCT;
        v.struct_name[0]='E';v.struct_name[1]='r';v.struct_name[2]='r';
        v.struct_name[3]='o';v.struct_name[4]='r';v.struct_name[5]=0;
        v.field_vals=alloc_fld(2); v.field_names=alloc_nm(2); v.field_count=2;
        /* field 0: message */
        const char *f0="message";
        for(int i=0;f0[i];i++) { v.field_names[0][i]=f0[i]; } v.field_names[0][7]=0;
        v.field_vals[0]=msg;
        /* field 1: code */
        const char *f1="code";
        for(int i=0;f1[i];i++) { v.field_names[1][i]=f1[i]; } v.field_names[1][4]=0;
        v.field_vals[1]=code;
        return v;
    }

    {
        int handled = 0;
        Val res = ys_math_str_builtin(name, args, argc, env, &handled);
        if (handled) return res;
    }
    /* y.exit */
    if(strcmp_u(name,"y.exit")==0||strcmp_u(name,"exit")==0){
        int s=(argc>1)?1:0;
        int code=argc>s?(int)val_int(eval_node(args[s],env)):0;
        exit(code);
    }

    /*  Capability  */
    if(strcmp_u(name,"cap.open")==0||strcmp_u(name,"open")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        int perm=CAP_READ;
        if(argc>s+1) perm=(int)val_int(eval_node(args[s+1],env));
        const char *mode=(perm&CAP_WRITE)?"w":"r";
        FILE *fp=fopen(path_v.sval,mode);
        if(!fp){puts("[cap] open failed: ");puts(path_v.sval);puts("\n");return make_int(-1);}
        return make_cap(path_v.sval,perm,(int64_t)(uintptr_t)fp);
    }
    if(strcmp_u(name,"cap.read")==0||strcmp_u(name,"read")==0){
        int s=(argc>1)?1:0;
        Val cap=eval_node(args[s],env);
        if(cap.type!=YS_CAP) return make_str("");
        FILE *fp=(FILE*)(uintptr_t)cap.cap_fd;
        static char rbuf[4096]; int n=(int)fread(rbuf,1,4095,fp);
        if(n<0) { n=0; } rbuf[n]=0; return make_str(rbuf);
    }
    if(strcmp_u(name,"cap.write")==0||strcmp_u(name,"write")==0){
        int s=(argc>2)?1:0;
        Val cap=eval_node(args[s],env);
        Val dat=eval_node(args[s+1],env);
        if(cap.type!=YS_CAP) return make_int(-1);
        FILE *fp=(FILE*)(uintptr_t)cap.cap_fd;
        int n=(int)fwrite(dat.sval,1,str_len_u(dat.sval),fp);
        fflush(fp); return make_int(n);
    }
    if(strcmp_u(name,"cap.close")==0||strcmp_u(name,"close")==0){
        int s=(argc>1)?1:0;
        Val cap=eval_node(args[s],env);
        if(cap.type==YS_CAP&&cap.cap_fd) fclose((FILE*)(uintptr_t)cap.cap_fd);
        return make_nil();
    }
    if(strcmp_u(name,"cap.perm")==0||strcmp_u(name,"perm")==0){
        int s=(argc>1)?1:0;
        Val cap=eval_node(args[s],env);
        return make_int(cap.type==YS_CAP?cap.cap_perm:0);
    }

   
    {
        int handled = 0;
        Val res = ys_sys_builtin(name, args, argc, env, &handled);
        if (handled) return res;
    }
    {
        int handled = 0;
        Val res = ys_net_builtin(name, args, argc, env, &handled);
        if (handled) return res;
    }
   
    if(strncmp(name,"chan.",5)==0 || strncmp(name,"y.chan.",7)==0){
        return ys_chan_builtin(name, args, argc, env);
    }

    if(strncmp(name,"y.http.",7)==0){
        return eval_http_builtin(name, args, argc, env);
    }

   
    if(strcmp_u(name,"y.bytes.new")==0){
        int s=(argc>1)?1:0;
        Val sz_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        int64_t sz=val_int(sz_v);
        if(sz<=0) sz=0;
        if(sz>1024*1024*16) sz=1024*1024*16; /* 16MB buffer guard */
        Val r=make_nil();
        r.type=YS_ARR;
        r.arr_data=alloc_arr((int)sz>0?(int)sz:1);
        r.arr_len=(int)sz;
        r.arr_cap=(int)sz>0?(int)sz:1;
        for(int i=0;i<(int)sz;i++) r.arr_data[i]=make_int(0);
        return r;
    }
    if(strcmp_u(name,"y.bytes.from_str")==0){
        int s=(argc>1)?1:0;
        Val sv=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(sv.type!=YS_STR) return make_nil();
        int len=sv.slen;
        Val r=make_nil();
        r.type=YS_ARR;
        r.arr_data=alloc_arr(len>0?len:1);
        r.arr_len=len;
        r.arr_cap=len>0?len:1;
        for(int i=0;i<len;i++) r.arr_data[i]=make_int((unsigned char)sv.sval[i]);
        return r;
    }
    if(strcmp_u(name,"y.bytes.to_str")==0){
        int s=(argc>1)?1:0;
        Val bv=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(bv.type==YS_STR) return bv;
        if(bv.type!=YS_ARR) return make_nil();
        int len=bv.arr_len;
        char *buf=gc_alloc_str(len+1);
        for(int i=0;i<len;i++){
            buf[i]=(char)(val_int(bv.arr_data[i]) & 0xFF);
        }
        buf[len]=0;
        Val r=make_nil();
        r.type=YS_STR;
        r.sval=buf;
        r.slen=len;
        return r;
    }
    if(strcmp_u(name,"y.bytes.len")==0){
        int s=(argc>1)?1:0;
        Val bv=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(bv.type==YS_ARR) return make_int(bv.arr_len);
        if(bv.type==YS_STR) return make_int(bv.slen);
        return make_int(0);
    }
    if(strcmp_u(name,"y.bytes.get")==0){
        int s=(argc>2)?1:0;
        Val bv=eval_node(args[s],env);
        Val iv=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
        int64_t idx=val_int(iv);
        if(bv.type==YS_ARR){
            if(idx<0 || idx>=bv.arr_len) return make_nil();
            return make_int(val_int(bv.arr_data[idx]) & 0xFF);
        }
        if(bv.type==YS_STR){
            if(idx<0 || idx>=bv.slen) return make_nil();
            return make_int((unsigned char)bv.sval[idx]);
        }
        return make_nil();
    }
    if(strcmp_u(name,"y.bytes.set")==0){
        int s=(argc>3)?1:0;
        Val bv=eval_node(args[s],env);
        Val iv=eval_node(args[s+1],env);
        Val vv=eval_node(args[s+2],env);
        if(g_throwing) return make_nil();
        int64_t idx=val_int(iv);
        int64_t bval=val_int(vv) & 0xFF;
        if(bv.type==YS_ARR){
            if(idx>=0 && idx<bv.arr_len){
                bv.arr_data[idx]=make_int(bval);
                return bv;
            }
        }
        if(bv.type==YS_STR){
            if(idx>=0 && idx<bv.slen){
                bv.sval[idx]=(char)bval;
                return bv;
            }
        }
        return make_nil();
    }
    if(strcmp_u(name,"y.bytes.slice")==0){
        int s=(argc>3)?1:0;
        Val bv=eval_node(args[s],env);
        Val s_v=eval_node(args[s+1],env);
        Val e_v=eval_node(args[s+2],env);
        if(g_throwing) return make_nil();
        int64_t st=val_int(s_v);
        int64_t en=val_int(e_v);
        int total=(bv.type==YS_ARR)?bv.arr_len:(bv.type==YS_STR?bv.slen:0);
        if(st<0) st=0;
        if(en>total) en=total;
        if(st>en) st=en;
        int count=(int)(en-st);
        if(bv.type==YS_ARR){
            Val r=make_nil();
            r.type=YS_ARR;
            r.arr_data=alloc_arr(count>0?count:1);
            r.arr_len=count;
            r.arr_cap=count>0?count:1;
            for(int i=0;i<count;i++) r.arr_data[i]=bv.arr_data[st+i];
            return r;
        }
        if(bv.type==YS_STR){
            char *buf=gc_alloc_str(count+1);
            if(count>0) memcpy(buf,bv.sval+st,(size_t)count);
            buf[count]=0;
            Val r=make_nil();
            r.type=YS_STR;
            r.sval=buf;
            r.slen=count;
            return r;
        }
        return make_nil();
    }
    if(strcmp_u(name,"y.bytes.concat")==0){
        int s=(argc>2)?1:0;
        Val b1=eval_node(args[s],env);
        Val b2=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
        if(b1.type==YS_ARR && b2.type==YS_ARR){
            int nlen=b1.arr_len+b2.arr_len;
            Val r=make_nil();
            r.type=YS_ARR;
            r.arr_data=alloc_arr(nlen>0?nlen:1);
            r.arr_len=nlen;
            r.arr_cap=nlen>0?nlen:1;
            for(int i=0;i<b1.arr_len;i++) r.arr_data[i]=b1.arr_data[i];
            for(int i=0;i<b2.arr_len;i++) r.arr_data[b1.arr_len+i]=b2.arr_data[i];
            return r;
        }
        int l1=(b1.type==YS_STR)?b1.slen:(b1.type==YS_ARR?b1.arr_len:0);
        int l2=(b2.type==YS_STR)?b2.slen:(b2.type==YS_ARR?b2.arr_len:0);
        char *buf=gc_alloc_str(l1+l2+1);
        int bi=0;
        if(b1.type==YS_STR){ memcpy(buf+bi,b1.sval,(size_t)l1); bi+=l1; }
        else if(b1.type==YS_ARR){ for(int i=0;i<l1;i++) buf[bi++]=(char)(val_int(b1.arr_data[i])&0xFF); }
        if(b2.type==YS_STR){ memcpy(buf+bi,b2.sval,(size_t)l2); bi+=l2; }
        else if(b2.type==YS_ARR){ for(int i=0;i<l2;i++) buf[bi++]=(char)(val_int(b2.arr_data[i])&0xFF); }
        buf[bi]=0;
        Val r=make_nil();
        r.type=YS_STR;
        r.sval=buf;
        r.slen=bi;
        return r;
    }
    if(strcmp_u(name,"y.bytes.to_hex")==0){
        int s=(argc>1)?1:0;
        Val bv=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        int len=(bv.type==YS_ARR)?bv.arr_len:(bv.type==YS_STR?bv.slen:0);
        char *buf=gc_alloc_str(len*2+1);
        static const char hexchars[]="0123456789abcdef";
        for(int i=0;i<len;i++){
            unsigned char byte=(bv.type==YS_ARR)?(unsigned char)(val_int(bv.arr_data[i])&0xFF):(unsigned char)bv.sval[i];
            buf[i*2]   = hexchars[(byte>>4)&0x0F];
            buf[i*2+1] = hexchars[byte&0x0F];
        }
        buf[len*2]=0;
        Val r=make_nil();
        r.type=YS_STR;
        r.sval=buf;
        r.slen=len*2;
        return r;
    }
    if(strcmp_u(name,"y.bytes.from_hex")==0){
        int s=(argc>1)?1:0;
        Val hv=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(hv.type!=YS_STR) return make_nil();
        const char *p=hv.sval;
        int plen=hv.slen;
        int valid_hex=0;
        for(int i=0;i<plen;i++){
            char c=p[i];
            if((c>='0'&&c<='9')||(c>='a'&&c<='f')||(c>='A'&&c<='F')) valid_hex++;
        }
        int byte_count=valid_hex/2;
        Val r=make_nil();
        r.type=YS_ARR;
        r.arr_data=alloc_arr(byte_count>0?byte_count:1);
        r.arr_len=byte_count;
        r.arr_cap=byte_count>0?byte_count:1;
        int out_idx=0;
        int hi=-1;
        for(int i=0;i<plen;i++){
            char c=p[i];
            int nibble=-1;
            if(c>='0'&&c<='9') nibble=c-'0';
            else if(c>='a'&&c<='f') nibble=10+(c-'a');
            else if(c>='A'&&c<='F') nibble=10+(c-'A');
            if(nibble>=0){
                if(hi<0){
                    hi=nibble;
                } else {
                    r.arr_data[out_idx++]=make_int((int64_t)((hi<<4)|nibble));
                    hi=-1;
                }
            }
        }
        return r;
    }
    if(strcmp_u(name,"y.bytes.read_file")==0){
        int s=(argc>1)?1:0;
        Val pv=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(pv.type!=YS_STR) return make_nil();
        FILE *fp=fopen(pv.sval,"rb");
        if(!fp && g_src_dir[0]){
            char rel[640]; snprintf(rel,sizeof(rel),"%s%s",g_src_dir,pv.sval);
            fp=fopen(rel,"rb");
        }
        if(!fp) return make_nil();
        fseek(fp,0,SEEK_END);
        long sz=ftell(fp);
        if(sz<0) sz=0;
        fseek(fp,0,SEEK_SET);
        Val r=make_nil();
        r.type=YS_ARR;
        r.arr_data=alloc_arr((int)sz>0?(int)sz:1);
        r.arr_len=(int)sz;
        r.arr_cap=(int)sz>0?(int)sz:1;
        unsigned char chunk[4096];
        int total=0;
        while(total<(int)sz){
            size_t to_read=(sizeof(chunk)<(size_t)(sz-total))?sizeof(chunk):(size_t)(sz-total);
            size_t n=fread(chunk,1,to_read,fp);
            if(n==0) break;
            for(size_t i=0;i<n;i++){
                r.arr_data[total++]=make_int(chunk[i]);
            }
        }
        r.arr_len=total;
        fclose(fp);
        return r;
    }
    if(strcmp_u(name,"y.bytes.write_file")==0){
        int s=(argc>2)?1:0;
        Val pv=eval_node(args[s],env);
        Val bv=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
        if(pv.type!=YS_STR) return make_int(-1);
        FILE *fp=fopen(pv.sval,"wb");
        if(!fp && g_src_dir[0]){
            char rel[640]; snprintf(rel,sizeof(rel),"%s%s",g_src_dir,pv.sval);
            fp=fopen(rel,"wb");
        }
        if(!fp) return make_int(-1);
        int written=0;
        if(bv.type==YS_ARR){
            unsigned char chunk[4096];
            int ci=0;
            for(int i=0;i<bv.arr_len;i++){
                chunk[ci++]=(unsigned char)(val_int(bv.arr_data[i])&0xFF);
                if(ci==(int)sizeof(chunk)){
                    size_t w=fwrite(chunk,1,(size_t)ci,fp);
                    written+=(int)w;
                    ci=0;
                }
            }
            if(ci>0){
                size_t w=fwrite(chunk,1,(size_t)ci,fp);
                written+=(int)w;
            }
        } else if(bv.type==YS_STR){
            size_t w=fwrite(bv.sval,1,(size_t)bv.slen,fp);
            written=(int)w;
        } else if(bv.type==YS_BUF && bv.buf_data && bv.buf_len>0){
            size_t w=fwrite(bv.buf_data,1,(size_t)bv.buf_len,fp);
            written=(int)w;
        }
        fclose(fp);
        return make_int(written);
    }

    {
        int handled = 0;
        Val r = ys_tensor_buf_builtin(name, args, argc, env, &handled);
        if (handled) return r;
    }

   
    if(strcmp_u(name,"y.or")==0||strcmp_u(name,"y.default")==0||strcmp_u(name,"or")==0||strcmp_u(name,"default")==0){
        int s=(argc>2)?1:0;
        Val val=eval_node(args[s],env);
        Val fallback=make_nil();
        if(argc>s+1) fallback=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
        int is_err = (val.type==YS_NIL) || (val.type==YS_ERR) ||
                     (val.type==YS_STRUCT && strcmp_u(val.struct_name,"Error")==0);
        return is_err ? fallback : val;
    }

    return make_nil();
}


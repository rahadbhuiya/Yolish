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

typedef struct {
    char *data;
    int   len;
    int   cap;
} YsStrBuf;

static void ys_sb_init(YsStrBuf *sb){
    sb->cap = 256;
    sb->len = 0;
    sb->data = (char*)malloc((size_t)sb->cap);
    if(sb->data) sb->data[0] = 0;
    else sb->cap = 0;
}

static void ys_sb_grow(YsStrBuf *sb, int need){
    if(need <= sb->cap || !sb->data) return;
    int nc = sb->cap;
    while(nc < need){
        if(nc > (1 << 29)) return;
        nc *= 2;
    }
    char *nb = (char*)realloc(sb->data, (size_t)nc);
    if(nb){ sb->data = nb; sb->cap = nc; }
}

static void ys_sb_chr(YsStrBuf *sb, char c){
    ys_sb_grow(sb, sb->len + 2);
    if(sb->data && sb->len + 1 < sb->cap){
        sb->data[sb->len++] = c;
        sb->data[sb->len] = 0;
    }
}

static void ys_sb_str(YsStrBuf *sb, const char *p){
    if(!p) return;
    int n = (int)strlen(p);
    ys_sb_grow(sb, sb->len + n + 1);
    if(sb->data && sb->len + n < sb->cap){
        memcpy(sb->data + sb->len, p, (size_t)n);
        sb->len += n;
        sb->data[sb->len] = 0;
    }
}

static void ys_sb_free(YsStrBuf *sb){
    free(sb->data);
    sb->data = NULL; sb->len = 0; sb->cap = 0;
}

static void json_write_escaped(YsStrBuf *sb, const char *s){
    ys_sb_chr(sb, '"');
    if(s){
        for(int i=0; s[i]; i++){
            unsigned char c = (unsigned char)s[i];
            if(c=='"'){ ys_sb_str(sb, "\\\""); }
            else if(c=='\\'){ ys_sb_str(sb, "\\\\"); }
            else if(c=='\n'){ ys_sb_str(sb, "\\n"); }
            else if(c=='\t'){ ys_sb_str(sb, "\\t"); }
            else if(c=='\r'){ ys_sb_str(sb, "\\r"); }
            else ys_sb_chr(sb, (char)c);
        }
    }
    ys_sb_chr(sb, '"');
}

static void json_write_val(YsStrBuf *sb, Val v, int depth){
    if(depth > 64){ ys_sb_str(sb, "null"); return; }
    if(v.type==YS_STR){
        json_write_escaped(sb, v.sval);
    } else if(v.type==YS_INT){
        char tmp[32]; snprintf(tmp, sizeof(tmp), "%lld", (long long)v.ival);
        ys_sb_str(sb, tmp);
    } else if(v.type==YS_FLOAT){
        char tmp[32]; snprintf(tmp, sizeof(tmp), "%g", v.fval);
        ys_sb_str(sb, tmp);
    } else if(v.type==YS_BOOL){
        ys_sb_str(sb, v.bval ? "true" : "false");
    } else if(v.type==YS_ARR){
        ys_sb_chr(sb, '[');
        for(int i=0; i<v.arr_len; i++){
            if(i>0) ys_sb_str(sb, ", ");
            json_write_val(sb, v.arr_data[i], depth+1);
        }
        ys_sb_chr(sb, ']');
    } else if(v.type==YS_STRUCT){
        ys_sb_chr(sb, '{');
        for(int i=0; i<v.field_count; i++){
            if(i>0) ys_sb_str(sb, ", ");
            json_write_escaped(sb, v.field_names[i]);
            ys_sb_str(sb, ": ");
            json_write_val(sb, v.field_vals[i], depth+1);
        }
        ys_sb_chr(sb, '}');
    } else if(v.type==YS_MAP){
        ys_sb_chr(sb, '{');
        for(int i=0; i<v.map_len; i++){
            if(i>0) ys_sb_str(sb, ", ");
            json_write_escaped(sb, v.map_keys[i].type==YS_STR ? v.map_keys[i].sval : "");
            ys_sb_str(sb, ": ");
            json_write_val(sb, v.map_vals[i], depth+1);
        }
        ys_sb_chr(sb, '}');
    } else {
        ys_sb_str(sb, "null");
    }
}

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
    if(strcmp_u(name,"y.map")==0||strcmp_u(name,"map")==0){
        int s0=(argc>2)?1:0;
        Val arr=eval_node(args[s0],env);
        Val fn =eval_node(args[s0+1],env);
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(arr.arr_len+1);
        result.arr_len=arr.arr_len;
        if(fn.type==YS_FN&&fn.fn_node){
            Node *fd=fn.fn_node;
            Env *ce=(fn.fn_env)?((Env*)fn.fn_env):env;
            for(int i=0;i<arr.arr_len;i++){
                Env *fe=env_new(ce);
                if(fd->argc>0) env_def(fe,fd->field_names[0],arr.arr_data[i]);
                if(fd->argc>1) env_def(fe,fd->field_names[1],make_int(i));
                g_returning=0;
                int saved=envidx;
                Val r=eval_block(fd->body,fe);
                env_restore(saved);
                if(g_returning){memcpy(&r,&g_return_val,sizeof(Val));g_returning=0;}
                result.arr_data[i]=r;
            }
        }
        return result;
    }
    /* y.filter(arr, fn) → filtered array */
    if(strcmp_u(name,"y.filter")==0||strcmp_u(name,"filter")==0){
        int s0=(argc>2)?1:0;
        Val arr=eval_node(args[s0],env);
        Val fn =eval_node(args[s0+1],env);
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(arr.arr_len+1);
        result.arr_len=0;
        if(fn.type==YS_FN&&fn.fn_node){
            Node *fd=fn.fn_node;
            Env *ce=(fn.fn_env)?((Env*)fn.fn_env):env;
            for(int i=0;i<arr.arr_len;i++){
                Env *fe=env_new(ce);
                if(fd->argc>0) env_def(fe,fd->field_names[0],arr.arr_data[i]);
                if(fd->argc>1) env_def(fe,fd->field_names[1],make_int(i));
                g_returning=0;
                int saved=envidx;
                Val r=eval_block(fd->body,fe);
                env_restore(saved);
                if(g_returning){memcpy(&r,&g_return_val,sizeof(Val));g_returning=0;}
                if(val_bool(r)) result.arr_data[result.arr_len++]=arr.arr_data[i];
            }
        }
        return result;
    }
    /* y.reduce(arr, fn, init) → single value */
    if(strcmp_u(name,"y.reduce")==0||strcmp_u(name,"reduce")==0){
        int s0=(argc>3)?1:0;
        Val arr=eval_node(args[s0],env);
        Val fn =eval_node(args[s0+1],env);
        Val acc=eval_node(args[s0+2],env);
        if(fn.type==YS_FN&&fn.fn_node){
            Node *fd=fn.fn_node;
            Env *ce=(fn.fn_env)?((Env*)fn.fn_env):env;
            for(int i=0;i<arr.arr_len;i++){
                Env *fe=env_new(ce);
                if(fd->argc>0) env_def(fe,fd->field_names[0],acc);
                if(fd->argc>1) env_def(fe,fd->field_names[1],arr.arr_data[i]);
                if(fd->argc>2) env_def(fe,fd->field_names[2],make_int(i));
                g_returning=0;
                int saved=envidx;
                Val r=eval_block(fd->body,fe);
                env_restore(saved);
                if(g_returning){memcpy(&r,&g_return_val,sizeof(Val));g_returning=0;}
                acc=r;
            }
        }
        return acc;
    }
    /* y.each(arr, fn) → run fn for side effects */
    if(strcmp_u(name,"y.each")==0||strcmp_u(name,"each")==0){
        int s0=(argc>2)?1:0;
        Val arr=eval_node(args[s0],env);
        Val fn =eval_node(args[s0+1],env);
        if(fn.type==YS_FN&&fn.fn_node){
            Node *fd=fn.fn_node;
            Env *ce=(fn.fn_env)?((Env*)fn.fn_env):env;
            for(int i=0;i<arr.arr_len;i++){
                Env *fe=env_new(ce);
                if(fd->argc>0) env_def(fe,fd->field_names[0],arr.arr_data[i]);
                if(fd->argc>1) env_def(fe,fd->field_names[1],make_int(i));
                g_returning=0;
                int saved=envidx;
                eval_block(fd->body,fe);
                env_restore(saved); g_returning=0;
            }
        }
        return make_nil();
    }
    /* y.sort(arr) or y.sort(arr, fn_comparator) → sorted copy */
    if(strcmp_u(name,"y.sort")==0||strcmp_u(name,"sort")==0||strcmp_u(name,"y.array.sort")==0){
        int s0=(argc>1)?1:0;
        Val arr=eval_node(args[s0],env);
        if(arr.type!=YS_ARR||arr.arr_len==0) return arr;
        /* copy into static scratch (safe from stack reuse) */
        Val *sort_scratch=alloc_arr(arr.arr_len+1);
        int slen=arr.arr_len;
        for(int i=0;i<slen;i++) sort_scratch[i]=arr.arr_data[i];
        /* optional comparator fn */
        Val cmp_fn=make_nil();
        if(argc>s0+1) cmp_fn=eval_node(args[s0+1],env);
        /* insertion sort */
        for(int i=1;i<slen;i++){
            Val key=sort_scratch[i]; int j=i-1;
            while(j>=0){
                int should_swap=0;
                if(cmp_fn.type==YS_FN&&cmp_fn.fn_node){
                    Node *fd=cmp_fn.fn_node;
                    Env *ce=(cmp_fn.fn_env)?((Env*)cmp_fn.fn_env):env;
                    Env *fe=env_new(ce);
                    if(fd->argc>0) env_def(fe,fd->field_names[0],key);
                    if(fd->argc>1) env_def(fe,fd->field_names[1],sort_scratch[j]);
                    g_returning=0;
                    int saved=envidx;
                    Val r=eval_block(fd->body,fe);
                    env_restore(saved);
                    if(g_returning){memcpy(&r,&g_return_val,sizeof(Val));g_returning=0;}
                    should_swap=val_bool(r);
                } else {
                    if(key.type==YS_STR&&sort_scratch[j].type==YS_STR)
                        should_swap=(strcmp(key.sval,sort_scratch[j].sval)<0);
                    else
                        should_swap=(val_int(key)<val_int(sort_scratch[j]));
                }
                if(!should_swap) break;
                sort_scratch[j+1]=sort_scratch[j]; j--;
            }
            sort_scratch[j+1]=key;
        }
        /* copy result via static out to avoid stack Val corruption */
        static Val sort_out;
        sort_out=make_nil(); sort_out.type=YS_ARR;
        sort_out.arr_data=alloc_arr(slen+1);
        sort_out.arr_len=slen;
        for(int i=0;i<slen;i++) sort_out.arr_data[i]=sort_scratch[i];
        return sort_out;
    }
    /* y.range(n) or y.range(start, end) or y.range(start, end, step) → array */
    if(strcmp_u(name,"y.range")==0||strcmp_u(name,"range")==0){
        int s0=(argc>1)?1:0;
        int64_t start=0,end2=0,step=1;
        if(argc-s0==1){
            end2=val_int(eval_node(args[s0],env));
        } else if(argc-s0==2){
            start=val_int(eval_node(args[s0],env));
            end2 =val_int(eval_node(args[s0+1],env));
        } else if(argc-s0>=3){
            start=val_int(eval_node(args[s0],env));
            end2 =val_int(eval_node(args[s0+1],env));
            step =val_int(eval_node(args[s0+2],env));
        }
        if(step==0) step=1;
        /* count elements (overflow-safe) */
        int64_t cnt2=0;
        if(step>0){ if(end2>start){ uint64_t span=(uint64_t)end2-(uint64_t)start; uint64_t st=(uint64_t)step;
                        uint64_t c=span/st+((span%st)?1:0); cnt2=c>(uint64_t)INT64_MAX?INT64_MAX:(int64_t)c; } }
        else      { if(start>end2){ uint64_t span=(uint64_t)start-(uint64_t)end2; uint64_t st=0-(uint64_t)step;
                        uint64_t c=span/st+((span%st)?1:0); cnt2=c>(uint64_t)INT64_MAX?INT64_MAX:(int64_t)c; } }
        if(cnt2>YS_MAX_ARRAY_ELEMS) return ys_throw_msg("range too large");
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr((int)cnt2+1);
        result.arr_len=(int)cnt2;
        int64_t v2=start;
        for(int i=0;i<(int)cnt2;i++,v2+=step) result.arr_data[i]=make_int(v2);
        return result;
    }
    /* y.zip(arr1, arr2) → array of Pair{first, second} structs */
    if(strcmp_u(name,"y.zip")==0||strcmp_u(name,"zip")==0){
        int s0=(argc>2)?1:0;
        Val a1=eval_node(args[s0],env);
        Val a2=eval_node(args[s0+1],env);
        int len=(a1.arr_len<a2.arr_len)?a1.arr_len:a2.arr_len;
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(len+1);
        result.arr_len=len;
        static char pair_names[2][32]={"first","second"};
        for(int i=0;i<len;i++){
            Val pair; memset(&pair,0,sizeof(Val));
            pair.type=YS_STRUCT;
            strcpy(pair.struct_name,"Pair");
            pair.field_count=2;
            pair.field_names=pair_names;
            pair.field_vals=alloc_arr(2);
            memcpy(&pair.field_vals[0],&a1.arr_data[i],sizeof(Val));
            memcpy(&pair.field_vals[1],&a2.arr_data[i],sizeof(Val));
            result.arr_data[i]=pair;
        }
        return result;
    }
    /* y.flatten(arr_of_arrs) → flat array */
    if(strcmp_u(name,"y.flatten")==0||strcmp_u(name,"flatten")==0){
        int s0=(argc>1)?1:0;
        Val arr=eval_node(args[s0],env);
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(arr.arr_len*4+1);
        result.arr_len=0;
        for(int i=0;i<arr.arr_len&&result.arr_len<64;i++){
            Val inner=arr.arr_data[i];
            if(inner.type==YS_ARR){
                for(int j=0;j<inner.arr_len&&result.arr_len<64;j++)
                    result.arr_data[result.arr_len++]=inner.arr_data[j];
            } else {
                result.arr_data[result.arr_len++]=inner;
            }
        }
        return result;
    }
    /* y.sum(arr) → sum of elements */
    if(strcmp_u(name,"y.sum")==0||strcmp_u(name,"sum")==0){
        int s0=(argc>1)?1:0;
        Val arr=eval_node(args[s0],env);
        int use_f=0;
        for(int i=0;i<arr.arr_len;i++) if(arr.arr_data[i].type==YS_FLOAT) use_f=1;
        if(use_f){
            double s=0.0; for(int i=0;i<arr.arr_len;i++) s+=val_float(arr.arr_data[i]);
            return make_float(s);
        }
        int64_t s=0; for(int i=0;i<arr.arr_len;i++) s+=val_int(arr.arr_data[i]);
        return make_int(s);
    }
    /* y.min(arr) / y.max(arr) → min or max element */
    if(strcmp_u(name,"y.min_arr")==0){
        int s0=(argc>1)?1:0;
        Val arr=eval_node(args[s0],env);
        if(arr.arr_len==0) return make_nil();
        Val m=arr.arr_data[0];
        for(int i=1;i<arr.arr_len;i++) if(val_int(arr.arr_data[i])<val_int(m)) m=arr.arr_data[i];
        return m;
    }
    if(strcmp_u(name,"y.max_arr")==0){
        int s0=(argc>1)?1:0;
        Val arr=eval_node(args[s0],env);
        if(arr.arr_len==0) return make_nil();
        Val m=arr.arr_data[0];
        for(int i=1;i<arr.arr_len;i++) if(val_int(arr.arr_data[i])>val_int(m)) m=arr.arr_data[i];
        return m;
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

    /*  y.array  */
    if(strcmp_u(name,"y.array.reverse")==0){
        int s0=(argc>1)?1:0; Val arr=eval_node(args[s0],env);
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(arr.arr_len+1); result.arr_len=arr.arr_len;
        for(int i=0;i<arr.arr_len;i++) result.arr_data[i]=arr.arr_data[arr.arr_len-1-i];
        return result;
    }
    if(strcmp_u(name,"y.array.join")==0){
        int s0=(argc>1)?1:0;
        Val arr=eval_node(args[s0],env);
        Val sep=make_str(""); if(argc>s0+1) sep=eval_node(args[s0+1],env);
        char buf[8192]; int bi=0;
        for(int i=0;i<arr.arr_len;i++){
            /* print element */
            Val el=arr.arr_data[i];
            if(el.type==YS_STR){ int j=0; while(el.sval[j]&&bi<8188) buf[bi++]=el.sval[j++]; }
            else if(el.type==YS_INT){
                int64_t v=el.ival; int neg=v<0; if(neg)v=-v;
                char tb[24]; int ti=0;
                do{tb[ti++]=(char)('0'+(v%10));v/=10;}while(v>0);
                if(neg&&bi<8188) buf[bi++]='-';
                while(ti>0&&bi<8188) buf[bi++]=tb[--ti];
            }
            if(i<arr.arr_len-1){ int j=0; while(sep.sval[j]&&bi<8188) buf[bi++]=sep.sval[j++]; }
        }
        buf[bi]=0; return make_str(buf);
    }
    if(strcmp_u(name,"y.array.slice")==0){
        int s0=(argc>1)?1:0;
        Val arr=eval_node(args[s0],env);
        int start=(int)val_int(eval_node(args[s0+1],env));
        int end2=(argc>s0+2)?(int)val_int(eval_node(args[s0+2],env)):arr.arr_len;
        if(start<0){start=0;} if(end2>arr.arr_len){end2=arr.arr_len;}
        Val result=make_nil(); result.type=YS_ARR;
        int len=end2-start; if(len<0)len=0;
        result.arr_data=alloc_arr(len+1); result.arr_len=len;
        for(int i=0;i<len;i++) result.arr_data[i]=arr.arr_data[start+i];
        return result;
    }
    if(strcmp_u(name,"y.array.find")==0){
        int s0=(argc>1)?1:0;
        Val arr=eval_node(args[s0],env);
        Val fn=eval_node(args[s0+1],env);
        if(fn.type==YS_FN&&fn.fn_node){
            Node *fd=fn.fn_node;
            Env *ce=(fn.fn_env)?((Env*)fn.fn_env):env;
            for(int i=0;i<arr.arr_len;i++){
                Env *fe=env_new(ce);
                if(fd->argc>0) env_def(fe,fd->field_names[0],arr.arr_data[i]);
                g_returning=0; int saved=envidx;
                Val r=eval_block(fd->body,fe);
                env_restore(saved); g_returning=0;
                if(val_bool(r)) return arr.arr_data[i];
            }
        }
        return make_nil();
    }
    if(strcmp_u(name,"y.array.index_of")==0){
        int s0=(argc>1)?1:0;
        Val arr=eval_node(args[s0],env);
        Val target=eval_node(args[s0+1],env);
        for(int i=0;i<arr.arr_len;i++){
            Val el=arr.arr_data[i];
            if(el.type==target.type){
                if(el.type==YS_INT&&el.ival==target.ival) return make_int(i);
                if(el.type==YS_STR&&strcmp_u(el.sval,target.sval)==0) return make_int(i);
                if(el.type==YS_BOOL&&el.bval==target.bval) return make_int(i);
            }
        }
        return make_int(-1);
    }
    if(strcmp_u(name,"y.array.contains")==0){
        int s0=(argc>1)?1:0;
        Val arr=eval_node(args[s0],env);
        Val target=eval_node(args[s0+1],env);
        for(int i=0;i<arr.arr_len;i++){
            Val el=arr.arr_data[i];
            if(el.type==target.type){
                if(el.type==YS_INT&&el.ival==target.ival) return make_bool(1);
                if(el.type==YS_STR&&strcmp_u(el.sval,target.sval)==0) return make_bool(1);
            }
        }
        return make_bool(0);
    }
    /* y.array.sort → redirect to y.sort (handled above) */

   
    if(strcmp_u(name,"y.push")==0||strcmp_u(name,"push")==0){
        int s=(argc>2)?1:0;
        Val arr=eval_node(args[s],env);
        Val el=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
        if(arr.type!=YS_ARR||!arr.arr_data){
            arr.type=YS_ARR; arr.arr_len=0; arr.arr_cap=0;
        }
        Val result=make_nil(); result.type=YS_ARR;
        int new_len=arr.arr_len+1;
        int new_cap=(arr.arr_cap>arr.arr_len)?arr.arr_cap:(arr.arr_len>0?arr.arr_len*2:4);
        if(new_cap<new_len) new_cap=new_len;
        result.arr_data=alloc_arr(new_cap);
        result.arr_len=new_len;
        result.arr_cap=new_cap;
        for(int i=0;i<arr.arr_len;i++) result.arr_data[i]=arr.arr_data[i];
        result.arr_data[arr.arr_len]=el;
        return result;
    }

   
    if(strcmp_u(name,"y.pop")==0||strcmp_u(name,"pop")==0){
        int s=(argc>1)?1:0;
        Val arr=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(arr.type!=YS_ARR||arr.arr_len==0) return make_nil();
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_len=arr.arr_len-1;
        result.arr_cap=result.arr_len;
        result.arr_data=alloc_arr(result.arr_len>0?result.arr_len:1);
        for(int i=0;i<result.arr_len;i++) result.arr_data[i]=arr.arr_data[i];
        return result;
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

   
    if(strcmp_u(name,"y.fs.read")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        FILE *fp=fopen(path_v.sval,"rb");
        if(!fp){ g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"y.fs.read: cannot open '%.100s'",path_v.sval); return make_nil(); }
        fseek(fp,0,SEEK_END);
        long sz=ftell(fp);
        if(sz<0) sz=0;
        fseek(fp,0,SEEK_SET);
        char *buf=gc_alloc_str((int)sz+1);
        long n=(long)fread(buf,1,(size_t)sz,fp);
        if(n<0) n=0;
        buf[n]=0; fclose(fp);
        Val r=make_nil(); r.type=YS_STR; r.sval=buf; r.slen=(int)n;
        return r;
    }

   
    if(strcmp_u(name,"y.fs.write")==0){
        int s=(argc>2)?1:0;
        Val path_v=eval_node(args[s],env);
        Val data_v=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
        FILE *fp=fopen(path_v.sval,"wb");
        if(!fp){ g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"y.fs.write: cannot open '%.100s'",path_v.sval); return make_nil(); }
        int n=(int)fwrite(data_v.sval,1,(size_t)data_v.slen,fp);
        fclose(fp); return make_int(n);
    }

    /* y.fs.append(path, data) → int — same binary-safety fix as y.fs.write */
    if(strcmp_u(name,"y.fs.append")==0){
        int s=(argc>2)?1:0;
        Val path_v=eval_node(args[s],env);
        Val data_v=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
        FILE *fp=fopen(path_v.sval,"ab");
        if(!fp) return make_int(-1);
        int n=(int)fwrite(data_v.sval,1,(size_t)data_v.slen,fp);
        fclose(fp); return make_int(n);
    }

    /* y.fs.exists(path) → bool */
    if(strcmp_u(name,"y.fs.exists")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
#ifndef _WIN32
        struct stat st; return make_bool(stat(path_v.sval,&st)==0);
#else
        return make_bool(_access(path_v.sval,0)==0);
#endif
    }

    /* y.fs.list(dir) → array of strings */
    if(strcmp_u(name,"y.fs.list")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(256); result.arr_len=0;
#ifndef _WIN32
        DIR *d=opendir(path_v.sval);
        if(!d) return result;
        struct dirent *entry;
        while((entry=readdir(d))!=NULL && result.arr_len<255){
            if(strcmp(entry->d_name,".")==0||strcmp(entry->d_name,"..")==0) continue;
            result.arr_data[result.arr_len++]=make_str(entry->d_name);
        }
        closedir(d);
#else
        WIN32_FIND_DATA fd; char pattern[512];
        snprintf(pattern,sizeof(pattern),"%s\\*",path_v.sval);
        HANDLE h=FindFirstFile(pattern,&fd);
        if(h==INVALID_HANDLE_VALUE) return result;
        do {
            if(strcmp(fd.cFileName,".")==0||strcmp(fd.cFileName,"..")==0) continue;
            if(result.arr_len<255) result.arr_data[result.arr_len++]=make_str(fd.cFileName);
        } while(FindNextFile(h,&fd));
        FindClose(h);
#endif
        return result;
    }

    /* y.fs.mkdir(path) → bool */
    if(strcmp_u(name,"y.fs.mkdir")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
#ifndef _WIN32
        return make_bool(mkdir(path_v.sval,0755)==0);
#else
        return make_bool(_mkdir(path_v.sval)==0);
#endif
    }

    /* y.fs.delete(path) → bool */
    if(strcmp_u(name,"y.fs.delete")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        return make_bool(remove(path_v.sval)==0);
    }

    /* y.fs.rename(old, new) → bool */
    if(strcmp_u(name,"y.fs.rename")==0){
        int s=(argc>2)?1:0;
        Val old_v=eval_node(args[s],env);
        Val new_v=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
        return make_bool(rename(old_v.sval,new_v.sval)==0);
    }

    /* y.fs.size(path) → int (bytes, -1 on error) */
    if(strcmp_u(name,"y.fs.size")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
#ifndef _WIN32
        struct stat st;
        if(stat(path_v.sval,&st)!=0) return make_int(-1);
        return make_int((int64_t)st.st_size);
#else
        HANDLE h=CreateFile(path_v.sval,GENERIC_READ,FILE_SHARE_READ,NULL,OPEN_EXISTING,0,NULL);
        if(h==INVALID_HANDLE_VALUE) return make_int(-1);
        LARGE_INTEGER sz; GetFileSizeEx(h,&sz); CloseHandle(h);
        return make_int((int64_t)sz.QuadPart);
#endif
    }

    /* y.fs.is_dir(path) → bool */
    if(strcmp_u(name,"y.fs.is_dir")==0){
        int s=(argc>1)?1:0;
        Val path_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
#ifndef _WIN32
        struct stat st;
        if(stat(path_v.sval,&st)!=0) return make_bool(0);
        return make_bool(S_ISDIR(st.st_mode));
#else
        DWORD attr=GetFileAttributes(path_v.sval);
        return make_bool(attr!=INVALID_FILE_ATTRIBUTES&&(attr&FILE_ATTRIBUTE_DIRECTORY));
#endif
    }

    /* process.spawn(cmd) → string (stdout captured, dynamic buffer) */
    if(strcmp_u(name,"process.spawn")==0){
        int s=(argc>1)?1:0;
        Val cmd_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(cmd_v.type!=YS_STR) return ys_throw_msg("process.spawn: command must be a string");
#ifndef _WIN32
        FILE *pp=popen(cmd_v.sval,"r");
#else
        FILE *pp=_popen(cmd_v.sval,"r");
#endif
        if(!pp){ g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"process.spawn: failed to run '%.100s'",cmd_v.sval); return make_nil(); }
        YsStrBuf sb; ys_sb_init(&sb);
        char chunk[4096]; size_t nr;
        while((nr=fread(chunk,1,sizeof(chunk),pp))>0){
            ys_sb_grow(&sb, sb.len + (int)nr + 1);
            if(sb.data && sb.len + (int)nr < sb.cap){
                memcpy(sb.data + sb.len, chunk, nr);
                sb.len += (int)nr;
                sb.data[sb.len] = 0;
            }
        }
#ifndef _WIN32
        pclose(pp);
#else
        _pclose(pp);
#endif
        Val out = make_str_n(sb.data ? sb.data : "", sb.len);
        ys_sb_free(&sb);
        return out;
    }

    /* process.spawn_exec(prog, args) → string (direct execvp without shell) */
    if(strcmp_u(name,"process.spawn_exec")==0){
        int s=(argc>2)?1:0;
        Val prog_v=eval_node(args[s],env);
        Val argv_v=(argc>s+1)?eval_node(args[s+1],env):make_nil();
        if(g_throwing) return make_nil();
        if(prog_v.type!=YS_STR) return ys_throw_msg("process.spawn_exec: program must be a string");
        if(argv_v.type!=YS_NIL && argv_v.type!=YS_ARR)
            return ys_throw_msg("process.spawn_exec: args must be an array of strings");
        int nargs = (argv_v.type==YS_ARR) ? argv_v.arr_len : 0;
#ifndef _WIN32
        int pfd[2];
        if(pipe(pfd)!=0) return ys_throw_msg("process.spawn_exec: pipe failed");
        char **av = (char**)calloc((size_t)(nargs+2), sizeof(char*));
        if(!av){ close(pfd[0]); close(pfd[1]); return ys_throw_msg("process.spawn_exec: oom"); }
        av[0] = prog_v.sval;
        for(int i=0;i<nargs;i++){
            if(argv_v.arr_data[i].type!=YS_STR){
                free(av); close(pfd[0]); close(pfd[1]);
                return ys_throw_msg("process.spawn_exec: every arg must be a string");
            }
            av[i+1] = argv_v.arr_data[i].sval;
        }
        pid_t pid = fork();
        if(pid < 0){
            free(av); close(pfd[0]); close(pfd[1]);
            return ys_throw_msg("process.spawn_exec: fork failed");
        }
        if(pid == 0){
            close(pfd[0]);
            dup2(pfd[1], STDOUT_FILENO);
            close(pfd[1]);
            execvp(prog_v.sval, av);
            _exit(127);
        }
        free(av);
        close(pfd[1]);
        YsStrBuf sb; ys_sb_init(&sb);
        char chunk[4096]; ssize_t nr;
        while((nr=read(pfd[0], chunk, sizeof(chunk)))>0){
            ys_sb_grow(&sb, sb.len + (int)nr + 1);
            if(sb.data && sb.len + (int)nr < sb.cap){
                memcpy(sb.data + sb.len, chunk, (size_t)nr);
                sb.len += (int)nr;
                sb.data[sb.len] = 0;
            }
        }
        close(pfd[0]);
        int st=0;
        waitpid(pid, &st, 0);
        if(WIFEXITED(st) && WEXITSTATUS(st)==127 && sb.len==0){
            ys_sb_free(&sb);
            return ys_throw_msg("process.spawn_exec: execvp failed");
        }
        Val out = make_str_n(sb.data ? sb.data : "", sb.len);
        ys_sb_free(&sb);
        return out;
#else
        (void)nargs;
        return ys_throw_msg("process.spawn_exec: not supported on Windows");
#endif
    }

    /* process.spawn_code(cmd) → int (exit code) */
    if(strcmp_u(name,"process.spawn_code")==0){
        int s=(argc>1)?1:0;
        Val cmd_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        int code=system(cmd_v.sval);
        return make_int(code);
    }

    /* process.env(key) → string or nil */
    if(strcmp_u(name,"process.env")==0){
        int s=(argc>1)?1:0;
        Val key_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        const char *val_ptr=getenv(key_v.sval);
        return val_ptr ? make_str(val_ptr) : make_nil();
    }

    /* process.pid() → int */
    if(strcmp_u(name,"process.pid")==0){
#ifndef _WIN32
        return make_int((int64_t)getpid());
#else
        return make_int((int64_t)GetCurrentProcessId());
#endif
    }

   
    if(strcmp_u(name,"process.fork")==0){
#ifndef _WIN32
        static int sigchld_ignored=0;
        if(!sigchld_ignored){ signal(SIGCHLD, SIG_IGN); sigchld_ignored=1; }
        pid_t pid=fork();
        if(pid<0) return make_int(-1);
        return make_int((int64_t)pid);
#else
        return make_int(-1); /* not supported on Windows */
#endif
    }

   
    if(strcmp_u(name,"process.wait")==0){
#ifndef _WIN32
        int s=(argc>1)?1:0;
        Val pv=eval_node(args[s],env); if(g_throwing) return make_nil();
        int status=0;
        pid_t r=waitpid((pid_t)val_int(pv), &status, 0);
        if(r<0) return make_int(-1);
        return make_int(WIFEXITED(status)?WEXITSTATUS(status):-1);
#else
        return make_int(-1);
#endif
    }

    /* sys.exit(code?) */
    if(strcmp_u(name,"sys.exit")==0){
        int s=(argc>1)?1:0;
        int code=argc>s?(int)val_int(eval_node(args[s],env)):0;
        exit(code);
    }

    /* sys.platform() → "linux" | "windows" | "macos" */
    if(strcmp_u(name,"sys.platform")==0){
#if defined(_WIN32)
        return make_str("windows");
#elif defined(__APPLE__)
        return make_str("macos");
#else
        return make_str("linux");
#endif
    }

    /* y.time.now() → int (milliseconds since epoch) */
    if(strcmp_u(name,"y.time.now")==0){
#ifndef _WIN32
        struct timespec ts;
        clock_gettime(CLOCK_REALTIME,&ts);
        return make_int((int64_t)ts.tv_sec*1000 + ts.tv_nsec/1000000);
#else
        FILETIME ft; GetSystemTimeAsFileTime(&ft);
        int64_t t=((int64_t)ft.dwHighDateTime<<32)|ft.dwLowDateTime;
        /* convert from 100ns intervals since 1601 to ms since 1970 */
        return make_int(t/10000 - 11644473600000LL);
#endif
    }

    /* y.time.sleep(ms) → nil */
    if(strcmp_u(name,"y.time.sleep")==0){
        int s=(argc>1)?1:0;
        int64_t ms=val_int(eval_node(args[s],env));
        if(g_throwing) return make_nil();
#ifndef _WIN32
        { struct timespec _ts; _ts.tv_sec=ms/1000; _ts.tv_nsec=(ms%1000)*1000000L; nanosleep(&_ts,NULL); }
#else
        Sleep((DWORD)ms);
#endif
        return make_nil();
    }

    /* y.time.format(ms, fmt?) → string */
    if(strcmp_u(name,"y.time.format")==0){
        int s=(argc>1)?1:0;
        int64_t ms=val_int(eval_node(args[s],env));
        if(g_throwing) return make_nil();
        const char *fmt="%Y-%m-%d %H:%M:%S";
        if(argc>s+1){ Val fv=eval_node(args[s+1],env); if(fv.type==YS_STR) fmt=fv.sval; }
        time_t t=(time_t)(ms/1000);
        struct tm *tm_info=localtime(&t);
        static char tbuf[128];
        strftime(tbuf,sizeof(tbuf),fmt,tm_info);
        return make_str(tbuf);
    }

    /* y.time.unix() → int (seconds since epoch) */
    if(strcmp_u(name,"y.time.unix")==0){
        return make_int((int64_t)time(NULL));
    }

    /* y.env.get(key) → string or nil */
    if(strcmp_u(name,"y.env.get")==0){
        int s=(argc>1)?1:0;
        Val k=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        const char *v=(k.type==YS_STR&&k.sval)?getenv(k.sval):NULL;
        return v ? make_str(v) : make_nil();
    }

    /* y.env.get_or(key, fallback) → string */
    if(strcmp_u(name,"y.env.get_or")==0){
        int s=(argc>2)?1:0;
        Val k=eval_node(args[s],env);
        Val fallback=make_nil();
        if(argc>s+1) fallback=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
        const char *v=(k.type==YS_STR&&k.sval)?getenv(k.sval):NULL;
        return (v && v[0]) ? make_str(v) : fallback;
    }

    /* y.env.set(key, val) → nil */
    if(strcmp_u(name,"y.env.set")==0){
        int s=(argc>2)?1:0;
        Val k=eval_node(args[s],env);
        Val v=eval_node(args[s+1],env);
        if(g_throwing) return make_nil();
#ifndef _WIN32
        setenv(k.sval,v.sval,1);
#else
        _putenv_s(k.sval,v.sval);
#endif
        return make_nil();
    }

    /* y.env.unset(key) → nil */
    if(strcmp_u(name,"y.env.unset")==0){
        int s=(argc>1)?1:0;
        Val k=eval_node(args[s],env);
        if(g_throwing) return make_nil();
#ifndef _WIN32
        unsetenv(k.sval);
#else
        _putenv_s(k.sval,"");
#endif
        return make_nil();
    }

    /* y.path.join(a, b, ...) → string */
    if(strcmp_u(name,"y.path.join")==0){
        int s=(argc>1)?1:0;
        static char pb[512]; int pi=0;
        for(int i=s;i<argc&&pi<508;i++){
            Val seg=eval_node(args[i],env);
            if(g_throwing) return make_nil();
            /* add separator if needed */
            if(pi>0 && pb[pi-1]!='/' && pb[pi-1]!='\\') pb[pi++]='/';
            for(int j=0;seg.sval[j]&&pi<508;j++) pb[pi++]=seg.sval[j];
        }
        pb[pi]=0;
        return make_str(pb);
    }

    /* y.path.basename(path) → string  e.g. "/a/b/file.y" → "file.y" */
    if(strcmp_u(name,"y.path.basename")==0){
        int s=(argc>1)?1:0;
        Val p=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        int len=str_len_u(p.sval), last=-1;
        for(int i=0;i<len;i++) if(p.sval[i]=='/'||p.sval[i]=='\\') last=i;
        return make_str(p.sval+last+1);
    }

    /* y.path.dirname(path) → string  e.g. "/a/b/file.y" → "/a/b" */
    if(strcmp_u(name,"y.path.dirname")==0){
        int s=(argc>1)?1:0;
        Val p=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        int len=str_len_u(p.sval), last=-1;
        for(int i=0;i<len;i++) if(p.sval[i]=='/'||p.sval[i]=='\\') last=i;
        if(last<0) return make_str(".");
        static char db[512]; int di=0;
        for(;di<last&&di<510;di++) db[di]=p.sval[di];
        db[di]=0; return make_str(db);
    }

    /* y.path.ext(path) → string  e.g. "file.y" → ".y" */
    if(strcmp_u(name,"y.path.ext")==0){
        int s=(argc>1)?1:0;
        Val p=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        int len=str_len_u(p.sval), last=-1;
        for(int i=0;i<len;i++) if(p.sval[i]=='.') last=i;
        if(last<0) return make_str("");
        return make_str(p.sval+last);
    }

    /* y.path.stem(path) → string  e.g. "file.y" → "file" */
    if(strcmp_u(name,"y.path.stem")==0){
        int s=(argc>1)?1:0;
        Val p=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        int len=str_len_u(p.sval);
        int last_slash=-1, last_dot=-1;
        for(int i=0;i<len;i++){
            if(p.sval[i]=='/'||p.sval[i]=='\\') last_slash=i;
            if(p.sval[i]=='.') last_dot=i;
        }
        int start=last_slash+1;
        int end=(last_dot>start)?last_dot:len;
        static char stb[256]; int si=0;
        for(int i=start;i<end&&si<254;i++) stb[si++]=p.sval[i];
        stb[si]=0; return make_str(stb);
    }

    /* y.path.abs(path) - string */
    if(strcmp_u(name,"y.path.abs")==0){
        int sv=(argc>1)?1:0;
        Val pv=eval_node(args[sv],env);
        if(g_throwing) return make_nil();
        static char absbuf[1024];
#ifndef _WIN32
        /* already absolute */
        if((unsigned char)pv.sval[0]==47u){
            snprintf(absbuf,sizeof(absbuf),"%.1000s",pv.sval);
            return make_str(absbuf);
        }
        /* "." -> cwd */
        { char cwd[512];
          if(getcwd(cwd,sizeof(cwd))){
            if(pv.sval[0]=='.'&&pv.sval[1]==0){ return make_str(cwd); }
            snprintf(absbuf,sizeof(absbuf),"%.400s/%.500s",cwd,pv.sval);
            return make_str(absbuf);
          }
        }
#else
        if(GetFullPathName(pv.sval,1024,absbuf,NULL)) return make_str(absbuf);
#endif
        return pv;
    }

    /* y.json.stringify(val) → string */
    if(strcmp_u(name,"y.json.stringify")==0){
        int s=(argc>1)?1:0;
        Val v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        YsStrBuf sb; ys_sb_init(&sb);
        json_write_val(&sb, v, 0);
        Val out = make_str_n(sb.data ? sb.data : "", sb.len);
        ys_sb_free(&sb);
        return out;
    }

    /* y.json.parse(str) → value */
    if(strcmp_u(name,"y.json.parse")==0){
        int s=(argc>1)?1:0;
        Val src_v=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        const char *js=src_v.sval; int jp=0;

        /* skip whitespace helper */
        #define JP_SKIP while(js[jp]==' '||js[jp]=='\t'||js[jp]=='\n'||js[jp]=='\r')jp++

        JP_SKIP;
        /* string */
        if(js[jp]=='"'){
            jp++;
            YsStrBuf sb; ys_sb_init(&sb);
            while(js[jp]&&js[jp]!='"'){
                if(js[jp]=='\\'&&js[jp+1]){
                    jp++;
                    if(js[jp]=='n') ys_sb_chr(&sb, '\n');
                    else if(js[jp]=='t') ys_sb_chr(&sb, '\t');
                    else if(js[jp]=='r') ys_sb_chr(&sb, '\r');
                    else ys_sb_chr(&sb, js[jp]);
                } else {
                    ys_sb_chr(&sb, js[jp]);
                }
                jp++;
            }
            Val out = make_str_n(sb.data ? sb.data : "", sb.len);
            ys_sb_free(&sb);
            return out;
        }
        /* boolean/null */
        if(js[jp]=='t'&&js[jp+1]=='r'&&js[jp+2]=='u'&&js[jp+3]=='e') return make_bool(1);
        if(js[jp]=='f'&&js[jp+1]=='a'&&js[jp+2]=='l'&&js[jp+3]=='s'&&js[jp+4]=='e') return make_bool(0);
        if(js[jp]=='n'&&js[jp+1]=='u'&&js[jp+2]=='l'&&js[jp+3]=='l') return make_nil();
        /* number */
        if(js[jp]=='-'||(js[jp]>='0'&&js[jp]<='9')){
            int neg=0; if(js[jp]=='-'){neg=1;jp++;}
            int64_t iv=0;
            while(js[jp]>='0'&&js[jp]<='9'){iv=iv*10+(js[jp]-'0');jp++;}
            if(js[jp]=='.'){
                jp++; double fv=(double)iv, div=1.0;
                while(js[jp]>='0'&&js[jp]<='9'){fv=fv*10+(js[jp]-'0');div*=10;jp++;}
                return make_float(neg?-fv/div:fv/div);
            }
            return make_int(neg?-iv:iv);
        }
        /* array */
        if(js[jp]=='['){
            jp++;
            Val result=make_nil(); result.type=YS_ARR;
            result.arr_data=alloc_arr(128); result.arr_len=0;
            while(js[jp]&&js[jp]!=']'&&result.arr_len<127){
                while(js[jp]==' '||js[jp]=='\t'||js[jp]=='\n'||js[jp]=='\r'){jp++;}
                if(js[jp]==']') break;
                if(js[jp]==','){jp++;continue;}
                Val el=make_nil();
                if(js[jp]=='"'){
                    jp++; static char jab[512]; int jai=0;
                    while(js[jp]&&js[jp]!='"'&&jai<510) jab[jai++]=js[jp++];
                    jab[jai]=0; if(js[jp]=='"') jp++;
                    el=make_str(jab);
                } else if(js[jp]=='-'||(js[jp]>='0'&&js[jp]<='9')){
                    int ng2=0; if(js[jp]=='-'){ng2=1;jp++;}
                    int64_t n2=0;
                    while(js[jp]>='0'&&js[jp]<='9'){n2=n2*10+(js[jp]-'0');jp++;}
                    el=make_int(ng2?-n2:n2);
                } else if(js[jp]=='t'){el=make_bool(1);jp+=4;}
                else if(js[jp]=='f'){el=make_bool(0);jp+=5;}
                else if(js[jp]=='n'){jp+=4;}
                else {jp++; continue;}
                result.arr_data[result.arr_len++]=el;
            }
            if(js[jp]==']') jp++;
            #undef JP_SKIP
            return result;
        }
        /* object → struct */
        if(js[jp]=='{'){
            jp++;
            Val result=make_nil(); result.type=YS_STRUCT;
            result.struct_name[0]=0; int fc=0;
            result.field_vals=alloc_fld(32);
            result.field_names=alloc_nm(32);
            while(js[jp]&&js[jp]!='}'&&fc<31){
                while(js[jp]==' '||js[jp]=='\t'||js[jp]=='\n'||js[jp]=='\r'){jp++;}
                if(js[jp]=='}') break;
                if(js[jp]==','||js[jp]==':'){jp++;continue;}
                if(js[jp]!='"'){jp++;continue;}
                /* key */
                jp++; char key[64]; int ki=0;
                while(js[jp]&&js[jp]!='"'&&ki<62) key[ki++]=js[jp++];
                key[ki]=0; if(js[jp]=='"') jp++;
                while(js[jp]==' '||js[jp]=='\t'||js[jp]=='\n'||js[jp]=='\r'){jp++;}
                if(js[jp]==':') jp++;
                while(js[jp]==' '||js[jp]=='\t'||js[jp]=='\n'||js[jp]=='\r')jp++;
                /* value */
                Val fval_v=make_nil();
                if(js[jp]=='"'){
                    jp++; static char fvb[512]; int fvi=0;
                    while(js[jp]&&js[jp]!='"'&&fvi<510) fvb[fvi++]=js[jp++];
                    fvb[fvi]=0; if(js[jp]=='"') jp++;
                    fval_v=make_str(fvb);
                } else if(js[jp]=='-'||(js[jp]>='0'&&js[jp]<='9')){
                    int fneg=0; if(js[jp]=='-'){fneg=1;jp++;}
                    int64_t fn=0;
                    while(js[jp]>='0'&&js[jp]<='9'){fn=fn*10+(js[jp]-'0');jp++;}
                    if(js[jp]=='.'){
                        jp++; double ff=(double)fn, fd=1.0;
                        while(js[jp]>='0'&&js[jp]<='9'){ff=ff*10+(js[jp]-'0');fd*=10;jp++;}
                        fval_v=make_float(fneg?-ff/fd:ff/fd);
                    } else fval_v=make_int(fneg?-fn:fn);
                } else if(js[jp]=='t'){fval_v=make_bool(1);jp+=4;}
                else if(js[jp]=='f'){fval_v=make_bool(0);jp+=5;}
                else if(js[jp]=='n'){jp+=4;}
                else jp++;
                for(int ki2=0;ki2<31;ki2++) result.field_names[fc][ki2]=key[ki2];
                result.field_names[fc][31]=0;
                result.field_vals[fc]=fval_v; fc++;
            }
            result.field_count=fc;
            #undef JP_SKIP
            return result;
        }
        #undef JP_SKIP
        return make_nil();
    }

    /* y.module.loaded() → array of imported module names */
    if(strcmp_u(name,"y.module.loaded")==0){
        /* import cache is maintained in eval_node ND_IMPORT;
           this returns a read-only snapshot as an array of strings */
        extern char g_imported_modules[64][512];
        extern int  g_nimported;
        Val result=make_nil(); result.type=YS_ARR;
        result.arr_data=alloc_arr(g_nimported+1); result.arr_len=g_nimported;
        for(int i=0;i<g_nimported;i++) result.arr_data[i]=make_str(g_imported_modules[i]);
        return result;
    }
   

    /* assert(cond, msg?) — throws if cond is false */
    if(strcmp_u(name,"assert")==0){
        int sv=0; /* no receiver arg */
        Val cond=eval_node(args[sv],env);
        if(g_throwing) return make_nil();
        if(!val_bool(cond)){
            char em[256]="assertion failed";
            if(argc>sv+1){
                Val mv=eval_node(args[sv+1],env);
                if(!g_throwing&&mv.type==YS_STR)
                    snprintf(em,sizeof(em),"assertion failed: %.200s",mv.sval);
            }
            g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"%s",em);
            return make_nil();
        }
        g_assert_count++;
        return make_bool(1);
    }

    /* assert_eq(a, b, msg?) — throws if a != b */
    if(strcmp_u(name,"assert_eq")==0){
        int sv=0; /* no receiver arg */
        Val a=eval_node(args[sv],env);
        Val b=eval_node(args[sv+1],env);
        if(g_throwing) return make_nil();
        int eq=ys_vals_equal(a,b);
        if(!eq){
            char em[512];
            /* format expected vs got */
            char sa[64]={0}, sb[64]={0};
            if(a.type==YS_INT){char t[32];int_to_str(a.ival,t);for(int i=0;t[i]&&i<62;i++)sa[i]=t[i];}
            else if(a.type==YS_STR){for(int i=0;a.sval[i]&&i<62;i++)sa[i]=a.sval[i];}
            else if(a.type==YS_BOOL){sa[0]=a.bval?'t':'f';}
            if(b.type==YS_INT){char t[32];int_to_str(b.ival,t);for(int i=0;t[i]&&i<62;i++)sb[i]=t[i];}
            else if(b.type==YS_STR){for(int i=0;b.sval[i]&&i<62;i++)sb[i]=b.sval[i];}
            else if(b.type==YS_BOOL){sb[0]=b.bval?'t':'f';}
            snprintf(em,sizeof(em),"assert_eq failed: expected [%s], got [%s]",sb,sa);
            g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"%s",em);
            return make_nil();
        }
        g_assert_count++;
        return make_bool(1);
    }

    /* assert_neq(a, b, msg?) */
    if(strcmp_u(name,"assert_neq")==0){
        int sv=0;
        Val a=eval_node(args[sv],env);
        Val b=eval_node(args[sv+1],env);
        if(g_throwing) return make_nil();
        int eq=(a.type==b.type);
        if(eq){
            if(a.type==YS_INT)  eq=(a.ival==b.ival);
            else if(a.type==YS_STR) eq=(strcmp_u(a.sval,b.sval)==0);
            else if(a.type==YS_BOOL) eq=(a.bval==b.bval);
        }
        if(eq){
            g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"assert_neq failed: values are equal");
            return make_nil();
        }
        g_assert_count++;
        return make_bool(1);
    }

    /* assert_nil(v) */
    if(strcmp_u(name,"assert_nil")==0){
        int sv=0;
        Val v=eval_node(args[sv],env);
        if(g_throwing) return make_nil();
        if(v.type!=YS_NIL){
            g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"assert_nil failed: value is not nil");
            return make_nil();
        }
        g_assert_count++;
        return make_bool(1);
    }

    /* assert_true(v) / assert_false(v) */
    if(strcmp_u(name,"assert_true")==0){
        int sv=0;
        Val v=eval_node(args[sv],env);
        if(g_throwing) return make_nil();
        if(!val_bool(v)){
            g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"assert_true failed");
            return make_nil();
        }
        g_assert_count++;
        return make_bool(1);
    }

    if(strcmp_u(name,"assert_false")==0){
        int sv=0;
        Val v=eval_node(args[sv],env);
        if(g_throwing) return make_nil();
        if(val_bool(v)){
            g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"assert_false failed");
            return make_nil();
        }
        g_assert_count++;
        return make_bool(1);
    }

   

    /* gc.collect() → nil  — force a full GC cycle */
    if(strcmp_u(name,"gc.collect")==0){
        gc_collect();
        return make_nil();
    }

    /* gc.stats() → struct { alloc, freed, live, threshold, cycle } */
    if(strcmp_u(name,"gc.stats")==0){
        Val r=make_nil(); r.type=YS_STRUCT;
        snprintf(r.struct_name,sizeof(r.struct_name),"%s","GCStats");
        r.field_count=5;
        r.field_vals  = alloc_fld(5);
        r.field_names = alloc_nm(5);
        /* count live (non-freed) GC nodes */
        int live=0; GCNode *gn=gc_head; while(gn){live++;gn=gn->next;}
        r.field_vals[0]=make_int(gc_total_alloc);
        r.field_vals[1]=make_int(gc_total_freed);
        r.field_vals[2]=make_int((int64_t)live);
        r.field_vals[3]=make_int(gc_threshold);
        r.field_vals[4]=make_int(gc_current_cycle);
        snprintf(r.field_names[0],32,"%s","alloc");
        snprintf(r.field_names[1],32,"%s","freed");
        snprintf(r.field_names[2],32,"%s","live");
        snprintf(r.field_names[3],32,"%s","threshold");
        snprintf(r.field_names[4],32,"%s","cycle");
        return r;
    }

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

   
    if(strncmp(name,"chan.",5)==0 || strncmp(name,"y.chan.",7)==0){
        return ys_chan_builtin(name, args, argc, env);
    }

    if(strncmp(name,"y.http.",7)==0){
        return eval_http_builtin(name, args, argc, env);
    }

    if(strcmp_u(name,"y.map.new")==0){
        Val m=make_nil(); ys_map_init(&m,8); return m;
    }
    if(strcmp_u(name,"y.map.set")==0){
        int s=(argc>1)?1:0;
        if(argc<s+3) return make_nil();
        Val m=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val k=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        Val v=eval_node(args[s+2],env); if(g_throwing) return make_nil();
        if(!ys_map_key_ok(&k)){ g_throwing=1; snprintf(g_throw_msg,sizeof(g_throw_msg),"y.map.set: key must be string, int, or bool"); return make_nil(); }
        ys_map_set(&m,k,v);
       
        if(args[s]->kind==ND_IDENT) env_set(env,args[s]->name,m);
        return m;
    }
    if(strcmp_u(name,"y.map.get")==0){
        int s=(argc>1)?1:0;
        if(argc<s+2) return make_nil();
        Val m=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val k=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        if(!ys_map_key_ok(&k)) return make_nil();
        Val *found=ys_map_get(&m,k);
        return found?*found:make_nil();
    }
    if(strcmp_u(name,"y.map.has")==0){
        int s=(argc>1)?1:0;
        if(argc<s+2) return make_bool(0);
        Val m=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val k=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        if(!ys_map_key_ok(&k)) return make_bool(0);
        return make_bool(ys_map_get(&m,k)!=NULL);
    }
    if(strcmp_u(name,"y.map.delete")==0){
        int s=(argc>1)?1:0;
        if(argc<s+2) return make_bool(0);
        Val m=eval_node(args[s],env);   if(g_throwing) return make_nil();
        Val k=eval_node(args[s+1],env); if(g_throwing) return make_nil();
        if(!ys_map_key_ok(&k)) return make_bool(0);
        int deleted=ys_map_delete(&m,k);
        if(args[s]->kind==ND_IDENT) env_set(env,args[s]->name,m);
        return make_bool(deleted);
    }
    if(strcmp_u(name,"y.map.len")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_int(0);
        Val m=eval_node(args[s],env); if(g_throwing) return make_nil();
        return make_int(ys_map_count_live(&m));
    }
    if(strcmp_u(name,"y.map.keys")==0||strcmp_u(name,"y.map.values")==0){
        int s=(argc>1)?1:0;
        if(argc<s+1) return make_nil();
        Val m=eval_node(args[s],env); if(g_throwing) return make_nil();
        Val result=make_nil(); result.type=YS_ARR;
        int n2=ys_map_count_live(&m);
        result.arr_data=alloc_arr(n2>0?n2:1);
        result.arr_len=0;
        int want_keys=(strcmp_u(name,"y.map.keys")==0);
        if(m.type==YS_MAP){
            for(int i=0;i<m.map_cap;i++){
                if(!ys_map_slot_empty(&m.map_keys[i]) && !ys_map_slot_tomb(&m.map_keys[i])){
                    result.arr_data[result.arr_len++]=want_keys?m.map_keys[i]:m.map_vals[i];
                }
            }
        }
        return result;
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

    /* Contiguous byte buffers: y.buf.* */
    if(strcmp_u(name,"y.buf.new")==0){
        int s=(argc>1)?1:0;
        Val lv=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        int64_t n=val_int(lv);
        if(n<0||n>YS_MAX_STR_BYTES) return ys_throw_msg("y.buf.new: size out of range");
        return make_buf((int)n);
    }
    if(strcmp_u(name,"y.buf.len")==0){
        int s=(argc>1)?1:0;
        Val bv=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(bv.type!=YS_BUF) return ys_throw_msg("y.buf.len: expected buffer");
        return make_int(bv.buf_len);
    }
    if(strcmp_u(name,"y.buf.get")==0){
        int s=(argc>2)?1:0;
        Val bv=eval_node(args[s],env);
        Val iv=(argc>s+1)?eval_node(args[s+1],env):make_int(-1);
        if(g_throwing) return make_nil();
        if(bv.type!=YS_BUF) return ys_throw_msg("y.buf.get: expected buffer");
        int64_t idx=val_int(iv);
        if(!bv.buf_data||idx<0||idx>=bv.buf_len) return ys_throw_msg("y.buf.get: index out of range");
        return make_int(bv.buf_data[idx]);
    }
    if(strcmp_u(name,"y.buf.set")==0){
        int s=(argc>3)?1:0;
        Val bv=eval_node(args[s],env);
        Val iv=(argc>s+1)?eval_node(args[s+1],env):make_int(-1);
        Val vv=(argc>s+2)?eval_node(args[s+2],env):make_int(0);
        if(g_throwing) return make_nil();
        if(bv.type!=YS_BUF) return ys_throw_msg("y.buf.set: expected buffer");
        int64_t idx=val_int(iv);
        if(!bv.buf_data||idx<0||idx>=bv.buf_len) return ys_throw_msg("y.buf.set: index out of range");
        bv.buf_data[idx]=(uint8_t)(val_int(vv)&0xFF);
        return make_nil();
    }
    if(strcmp_u(name,"y.buf.from_str")==0){
        int s=(argc>1)?1:0;
        Val sv=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(sv.type!=YS_STR) return ys_throw_msg("y.buf.from_str: expected string");
        Val b=make_buf(sv.slen);
        if(g_throwing) return make_nil();
        if(sv.slen>0 && b.buf_data) memcpy(b.buf_data, sv.sval, (size_t)sv.slen);
        return b;
    }
    if(strcmp_u(name,"y.buf.to_str")==0){
        int s=(argc>1)?1:0;
        Val bv=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(bv.type!=YS_BUF) return ys_throw_msg("y.buf.to_str: expected buffer");
        return make_str_n((const char*)bv.buf_data, bv.buf_len);
    }

    /* Contiguous f32 tensors for AI/numeric workloads: y.tensor.* */
    if(strcmp_u(name,"y.tensor.new")==0){
        int s=(argc>1)?1:0;
        Val lv=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        int64_t n=val_int(lv);
        if(n<0||n*(int64_t)sizeof(float)>YS_MAX_STR_BYTES)
            return ys_throw_msg("y.tensor.new: size out of range");
        return make_tensor((int)n);
    }
    if(strcmp_u(name,"y.tensor.from_array")==0){
        int s=(argc>1)?1:0;
        Val av=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(av.type!=YS_ARR) return ys_throw_msg("y.tensor.from_array: expected array");
        Val t=make_tensor(av.arr_len);
        if(g_throwing) return make_nil();
        for(int i=0;i<av.arr_len;i++) t.ten_data[i]=(float)val_float(av.arr_data[i]);
        return t;
    }
    if(strcmp_u(name,"y.tensor.len")==0){
        int s=(argc>1)?1:0;
        Val tv=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(tv.type!=YS_TENSOR) return ys_throw_msg("y.tensor.len: expected tensor");
        return make_int(tv.ten_len);
    }
    if(strcmp_u(name,"y.tensor.get")==0){
        int s=(argc>2)?1:0;
        Val tv=eval_node(args[s],env);
        Val iv=(argc>s+1)?eval_node(args[s+1],env):make_int(-1);
        if(g_throwing) return make_nil();
        if(tv.type!=YS_TENSOR) return ys_throw_msg("y.tensor.get: expected tensor");
        int64_t idx=val_int(iv);
        if(!tv.ten_data||idx<0||idx>=tv.ten_len) return ys_throw_msg("y.tensor.get: index out of range");
        return make_float((double)tv.ten_data[idx]);
    }
    if(strcmp_u(name,"y.tensor.set")==0){
        int s=(argc>3)?1:0;
        Val tv=eval_node(args[s],env);
        Val iv=(argc>s+1)?eval_node(args[s+1],env):make_int(-1);
        Val vv=(argc>s+2)?eval_node(args[s+2],env):make_float(0.0);
        if(g_throwing) return make_nil();
        if(tv.type!=YS_TENSOR) return ys_throw_msg("y.tensor.set: expected tensor");
        int64_t idx=val_int(iv);
        if(!tv.ten_data||idx<0||idx>=tv.ten_len) return ys_throw_msg("y.tensor.set: index out of range");
        tv.ten_data[idx]=(float)val_float(vv);
        return make_nil();
    }
    if(strcmp_u(name,"y.tensor.dot")==0){
        int s=(argc>2)?1:0;
        Val a=eval_node(args[s],env);
        Val b=(argc>s+1)?eval_node(args[s+1],env):make_nil();
        if(g_throwing) return make_nil();
        if(a.type!=YS_TENSOR||b.type!=YS_TENSOR) return ys_throw_msg("y.tensor.dot: expected tensors");
        if(a.ten_len!=b.ten_len) return ys_throw_msg("y.tensor.dot: length mismatch");
        double acc=0.0;
        for(int i=0;i<a.ten_len;i++) acc+=(double)a.ten_data[i]*(double)b.ten_data[i];
        return make_float(acc);
    }
    if(strcmp_u(name,"y.tensor.add")==0){
        int s=(argc>2)?1:0;
        Val a=eval_node(args[s],env);
        Val b=(argc>s+1)?eval_node(args[s+1],env):make_nil();
        if(g_throwing) return make_nil();
        if(a.type!=YS_TENSOR||b.type!=YS_TENSOR) return ys_throw_msg("y.tensor.add: expected tensors");
        if(a.ten_len!=b.ten_len) return ys_throw_msg("y.tensor.add: length mismatch");
        Val out=make_tensor(a.ten_len);
        if(g_throwing) return make_nil();
        for(int i=0;i<a.ten_len;i++) out.ten_data[i]=a.ten_data[i]+b.ten_data[i];
        return out;
    }
    if(strcmp_u(name,"y.tensor.scale")==0){
        int s=(argc>2)?1:0;
        Val a=eval_node(args[s],env);
        Val sv=(argc>s+1)?eval_node(args[s+1],env):make_float(1.0);
        if(g_throwing) return make_nil();
        if(a.type!=YS_TENSOR) return ys_throw_msg("y.tensor.scale: expected tensor");
        float sc=(float)val_float(sv);
        Val out=make_tensor(a.ten_len);
        if(g_throwing) return make_nil();
        for(int i=0;i<a.ten_len;i++) out.ten_data[i]=a.ten_data[i]*sc;
        return out;
    }
    if(strcmp_u(name,"y.tensor.relu")==0){
        int s=(argc>1)?1:0;
        Val a=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(a.type!=YS_TENSOR) return ys_throw_msg("y.tensor.relu: expected tensor");
        Val out=make_tensor(a.ten_len);
        if(g_throwing) return make_nil();
        for(int i=0;i<a.ten_len;i++){
            float v=a.ten_data[i];
            out.ten_data[i]=(v>0.0f)?v:0.0f;
        }
        return out;
    }
    if(strcmp_u(name,"y.tensor.sum")==0){
        int s=(argc>1)?1:0;
        Val a=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(a.type!=YS_TENSOR) return ys_throw_msg("y.tensor.sum: expected tensor");
        double acc=0.0;
        for(int i=0;i<a.ten_len;i++) acc+=(double)a.ten_data[i];
        return make_float(acc);
    }
    if(strcmp_u(name,"y.tensor.softmax")==0){
        int s=(argc>1)?1:0;
        Val a=eval_node(args[s],env);
        if(g_throwing) return make_nil();
        if(a.type!=YS_TENSOR) return ys_throw_msg("y.tensor.softmax: expected tensor");
        Val out=make_tensor(a.ten_len);
        if(g_throwing || a.ten_len==0) return out;
        float mx=a.ten_data[0];
        for(int i=1;i<a.ten_len;i++) if(a.ten_data[i]>mx) mx=a.ten_data[i];
        double denom=0.0;
        for(int i=0;i<a.ten_len;i++){
            float e=expf(a.ten_data[i]-mx);
            out.ten_data[i]=e;
            denom+=(double)e;
        }
        if(denom>0.0){
            for(int i=0;i<a.ten_len;i++) out.ten_data[i]=(float)((double)out.ten_data[i]/denom);
        }
        return out;
    }
    if(strcmp_u(name,"y.tensor.matmul")==0){
        /* y.tensor.matmul(a, b, m, k, n) -> flat (m*n) f32 tensor */
        int s=(argc>5)?1:0;
        Val a=eval_node(args[s],env);
        Val b=(argc>s+1)?eval_node(args[s+1],env):make_nil();
        int64_t m=(argc>s+2)?val_int(eval_node(args[s+2],env)):0;
        int64_t k=(argc>s+3)?val_int(eval_node(args[s+3],env)):0;
        int64_t n=(argc>s+4)?val_int(eval_node(args[s+4],env)):0;
        if(g_throwing) return make_nil();
        if(a.type!=YS_TENSOR||b.type!=YS_TENSOR) return ys_throw_msg("y.tensor.matmul: expected tensors");
        if(m<=0||k<=0||n<=0 || m*k!=a.ten_len || k*n!=b.ten_len)
            return ys_throw_msg("y.tensor.matmul: dimension mismatch");
        if(m*n*(int64_t)sizeof(float) > YS_MAX_STR_BYTES)
            return ys_throw_msg("y.tensor.matmul: output too large");
        Val out=make_tensor((int)(m*n));
        if(g_throwing) return make_nil();
        for(int64_t i=0;i<m;i++){
            for(int64_t p=0;p<k;p++){
                float aik=a.ten_data[i*k+p];
                for(int64_t j=0;j<n;j++){
                    out.ten_data[i*n+j]+=aik*b.ten_data[p*n+j];
                }
            }
        }
        return out;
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


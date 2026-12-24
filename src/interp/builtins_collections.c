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


Val ys_collections_builtin(const char *name, Node **args, int argc, Env *env, int *handled) {
    *handled = 1;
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

    *handled = 0;
    return make_nil();
}

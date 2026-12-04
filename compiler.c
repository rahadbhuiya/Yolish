

#include "yolish.h"
#include "net_runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/*  output buffer  */
#define CODE_MAX  (1 << 20)   /* 1 MB code */
#define DATA_MAX  (1 << 20)   /* 1 MB rodata */
#define RELOC_MAX 4096

static uint8_t  code_buf[CODE_MAX];
static int      code_len = 0;

static uint8_t  data_buf[DATA_MAX];
static int      data_len = 0;

/* emit helpers */
static void emit1(uint8_t b){ code_buf[code_len++]=b; }
static void emit2(uint8_t a,uint8_t b){ emit1(a);emit1(b); }
static void emit3(uint8_t a,uint8_t b,uint8_t c){ emit1(a);emit1(b);emit1(c); }
static void emit4(uint8_t a,uint8_t b,uint8_t c,uint8_t d){ emit1(a);emit1(b);emit1(c);emit1(d); }
static void emit5(uint8_t a,uint8_t b,uint8_t c,uint8_t d,uint8_t e){ emit1(a);emit1(b);emit1(c);emit1(d);emit1(e); }

static void emit_i32(int32_t v){
    emit1((uint8_t)(v    ));
    emit1((uint8_t)(v>> 8));
    emit1((uint8_t)(v>>16));
    emit1((uint8_t)(v>>24));
}
static void emit_i64(int64_t v){
    emit_i32((int32_t)(v));
    emit_i32((int32_t)(v>>32));
}

/* patch a 32-bit value at offset */
static void patch_i32(int offset, int32_t v){
    code_buf[offset  ]=(uint8_t)(v    );
    code_buf[offset+1]=(uint8_t)(v>> 8);
    code_buf[offset+2]=(uint8_t)(v>>16);
    code_buf[offset+3]=(uint8_t)(v>>24);
}

/* add string to rodata, return offset */
static int data_add_str(const char *s){
    int off=data_len;
    while(*s) data_buf[data_len++]=(uint8_t)*s++;
    data_buf[data_len++]=0;
    return off;
}

static int data_add_bytes(const uint8_t *b, int len){
    int off=data_len;
    for(int i=0;i<len;i++) data_buf[data_len++]=b[i];
    return off;
}

static int is_ipv4_literal(const char *s){
    if(!*s) return 0;
    for(const char *p=s; *p; p++){
        if(!((*p>='0'&&*p<='9') || *p=='.')) return 0;
    }
    return 1;
}

static int is_ipv6_literal(const char *s){
    return strchr(s,':') != NULL;
}

static int parse_ipv6_group_run(const char *s, uint16_t *out){
    if(*s=='\0') return 0;
    int n=0;
    const char *p=s;
    while(*p){
        const char *colon=strchr(p,':');
        int is_last_field = (colon==NULL);
        if(is_last_field && strchr(p,'.')){
            unsigned a,b,c,d; char extra;
            if(sscanf(p,"%u.%u.%u.%u%c",&a,&b,&c,&d,&extra)!=4) return -1;
            if(a>255||b>255||c>255||d>255) return -1;
            if(n+2>8) return -1;
            out[n++]=(uint16_t)((a<<8)|b);
            out[n++]=(uint16_t)((c<<8)|d);
            return n;
        }
        const char *field_end = colon ? colon : p+strlen(p);
        int flen = (int)(field_end-p);
        if(flen<1||flen>4) return -1;
        unsigned val=0;
        for(int i=0;i<flen;i++){
            char c=p[i]; int digit;
            if(c>='0'&&c<='9') digit=c-'0';
            else if(c>='a'&&c<='f') digit=c-'a'+10;
            else if(c>='A'&&c<='F') digit=c-'A'+10;
            else return -1;
            val = val*16 + (unsigned)digit;
        }
        if(n+1>8) return -1;
        out[n++]=(uint16_t)val;
        if(!colon) break;
        p = colon+1;
        if(*p=='\0') return -1; /* trailing ':' not part of "::" */
    }
    return n;
}

static int parse_ipv6_literal(const char *s, uint8_t out[16]){
    const char *dc = strstr(s,"::");
    uint16_t groups[8];
    int ngroups;
    if(dc){
        if(strstr(dc+2,"::")) return 0; /* at most one "::" is legal */
        char left[64], right[64];
        int llen=(int)(dc-s);
        if(llen<0||llen>=(int)sizeof(left)) return 0;
        memcpy(left,s,(size_t)llen); left[llen]=0;
        const char *rstart=dc+2;
        size_t rlen=strlen(rstart);
        if(rlen>=sizeof(right)) return 0;
        memcpy(right,rstart,rlen); right[rlen]=0;

        uint16_t lg[8], rg[8];
        int lc = parse_ipv6_group_run(left, lg);
        int rc = parse_ipv6_group_run(right, rg);
        if(lc<0||rc<0) return 0;
        int missing = 8-lc-rc;
        if(missing<0) return 0;
        ngroups=0;
        for(int i=0;i<lc;i++) groups[ngroups++]=lg[i];
        for(int i=0;i<missing;i++) groups[ngroups++]=0;
        for(int i=0;i<rc;i++) groups[ngroups++]=rg[i];
    } else {
        ngroups = parse_ipv6_group_run(s, groups);
    }
    if(ngroups!=8) return 0;
    for(int i=0;i<8;i++){
        out[i*2]   = (uint8_t)(groups[i]>>8);
        out[i*2+1] = (uint8_t)(groups[i]&0xFF);
    }
    return 1;
}

static int build_dns_query_aaaa(const char *host, uint8_t *out){
    int p=0;
    out[p++]=0x12; out[p++]=0x34;             /* transaction ID */
    out[p++]=0x01; out[p++]=0x00;             /* flags: RD=1 */
    out[p++]=0x00; out[p++]=0x01;             /* QDCOUNT=1 */
    out[p++]=0x00; out[p++]=0x00;             /* ANCOUNT=0 */
    out[p++]=0x00; out[p++]=0x00;             /* NSCOUNT=0 */
    out[p++]=0x00; out[p++]=0x00;             /* ARCOUNT=0 */
    const char *s=host;
    while(*s){
        const char *dot=strchr(s,'.');
        int len = dot ? (int)(dot-s) : (int)strlen(s);
        if(len<1||len>63) len = len<1?0:63;
        out[p++]=(uint8_t)len;
        memcpy(out+p,s,len); p+=len;
        s += len; if(*s=='.') s++;
    }
    out[p++]=0x00;             /* end of QNAME */
    out[p++]=0x00; out[p++]=0x1c; /* QTYPE=AAAA (28) */
    out[p++]=0x00; out[p++]=0x01; /* QCLASS=IN */
    return p;
}

static int g_dyn_enabled = 0;
#define MAX_DYN_IMPORTS 32
typedef struct { char name[64]; int got_off; } DynImport;
static DynImport g_dyn_imports[MAX_DYN_IMPORTS];
static int g_dyn_nimports = 0;
#define MAX_DYN_NEEDED 8
static char g_dyn_needed[MAX_DYN_NEEDED][64];
static int g_dyn_nneeded = 0;

static void dynlink_need_library(const char *libname){
    g_dyn_enabled = 1;
    for(int i=0;i<g_dyn_nneeded;i++) if(strcmp(g_dyn_needed[i],libname)==0) return;
    if(g_dyn_nneeded<MAX_DYN_NEEDED) snprintf(g_dyn_needed[g_dyn_nneeded++],64,"%s",libname);
}

static int dynlink_import(const char *symname){
    g_dyn_enabled = 1;
    for(int i=0;i<g_dyn_nimports;i++)
        if(strcmp(g_dyn_imports[i].name,symname)==0) return g_dyn_imports[i].got_off;
    static const uint8_t zero8[8] = {0,0,0,0,0,0,0,0};
    int off = data_add_bytes(zero8, 8);
    if(g_dyn_nimports<MAX_DYN_IMPORTS){
        snprintf(g_dyn_imports[g_dyn_nimports].name,64,"%s",symname);
        g_dyn_imports[g_dyn_nimports].got_off = off;
        g_dyn_nimports++;
    }
    return off;
}

static int build_dns_query(const char *host, uint8_t *out){
    int p=0;
    out[p++]=0x12; out[p++]=0x34;             /* transaction ID */
    out[p++]=0x01; out[p++]=0x00;             /* flags: RD=1 */
    out[p++]=0x00; out[p++]=0x01;             /* QDCOUNT=1 */
    out[p++]=0x00; out[p++]=0x00;             /* ANCOUNT=0 */
    out[p++]=0x00; out[p++]=0x00;             /* NSCOUNT=0 */
    out[p++]=0x00; out[p++]=0x00;             /* ARCOUNT=0 */
    const char *s=host;
    while(*s){
        const char *dot=strchr(s,'.');
        int len = dot ? (int)(dot-s) : (int)strlen(s);
        if(len<1||len>63) len = len<1?0:63; /* defensive clamp, not a validator */
        out[p++]=(uint8_t)len;
        memcpy(out+p,s,len); p+=len;
        s += len; if(*s=='.') s++;
    }
    out[p++]=0x00;             /* end of QNAME */
    out[p++]=0x00; out[p++]=0x01; /* QTYPE=A */
    out[p++]=0x00; out[p++]=0x01; /* QCLASS=IN */
    return p;
}

/*  relocations  */
typedef enum { RELOC_DATA, RELOC_CODE, RELOC_CODEADDR } RelocKind;
typedef struct { RelocKind kind; int code_off; int target_off; } Reloc;
static Reloc relocs[RELOC_MAX];
static int   nrelocs=0;

static void add_reloc(RelocKind k, int code_off, int target_off){
    relocs[nrelocs++]=(Reloc){k,code_off,target_off};
}

/* forward decl: g_target is defined further below, but the ABI helpers
   right after add_import_call() need to branch on it */
static Target g_target;

static void add_import_call(int import_idx){
    emit2(0xff,0x15);
    add_reloc(RELOC_CODE, code_len, import_idx);
    emit_i32(0);
}

static void x_arg1_from_rax(void){
    if(g_target==TARGET_WINDOWS) emit3(0x48,0x89,0xc1); /* mov rcx,rax */
    else                         emit3(0x48,0x89,0xc7); /* mov rdi,rax */
}
static void x_arg2_from_rax(void){
    if(g_target==TARGET_WINDOWS) emit3(0x48,0x89,0xc2); /* mov rdx,rax */
    else                         emit3(0x48,0x89,0xc6); /* mov rsi,rax */
}
/* lea <arg1-reg>, [rip+data_off]  (records the RELOC_DATA fixup) */
static void x_lea_arg1_data(int data_off){
    if(g_target==TARGET_WINDOWS) emit3(0x48,0x8d,0x0d); /* lea rcx,[rip+..] */
    else                         emit3(0x48,0x8d,0x3d); /* lea rdi,[rip+..] */
    add_reloc(RELOC_DATA,code_len,data_off);
    emit_i32(0);
}

/* symbol table */
#define SYM_MAX 256
typedef struct { char name[64]; int code_off; int is_extern; } Symbol;
static Symbol syms[SYM_MAX];
static int    nsyms=0;

static void sym_define(const char *name, int off){
    for(int i=0;i<nsyms;i++) if(strcmp(syms[i].name,name)==0){ syms[i].code_off=off; return; }
    strncpy(syms[nsyms].name,name,63);
    syms[nsyms].code_off=off;
    syms[nsyms].is_extern=0;
    nsyms++;
}
static int sym_find(const char *name){
    for(int i=0;i<nsyms;i++) if(strcmp(syms[i].name,name)==0) return syms[i].code_off;
    return -1;
}

#define NSTRUCT_MAX 32
typedef struct { char name[32]; char fields[8][32]; int nfields; } NStructDef;
static NStructDef nstruct_defs[NSTRUCT_MAX];
static int        n_nstruct_defs=0;

static NStructDef *nstruct_find(const char *name){
    for(int i=0;i<n_nstruct_defs;i++)
        if(strcmp(nstruct_defs[i].name,name)==0) return &nstruct_defs[i];
    return NULL;
}

static void nstruct_register(Node *n){
    if(n_nstruct_defs>=NSTRUCT_MAX) return;
    if(nstruct_find(n->name)) return; /* already registered */
    NStructDef *d=&nstruct_defs[n_nstruct_defs++];
   
    int nlen=(int)strlen(n->name); if(nlen>31) nlen=31;
    memcpy(d->name,n->name,nlen); d->name[nlen]=0;
    d->nfields=n->stmtc<8?n->stmtc:8;
    for(int i=0;i<d->nfields;i++){
        int flen=(int)strlen(n->stmts[i]->name); if(flen>31) flen=31;
        memcpy(d->fields[i],n->stmts[i]->name,flen); d->fields[i][flen]=0;
    }
}

/*  local variable table  */
#define LOCAL_MAX 64
typedef struct {
    char name[64];
    int  rbp_off;
    int  is_float;
   
    int  is_struct;
    char struct_type[32];
    int  field_is_float[8];
   
    int  is_ref;
   
    int  is_array;
    int  arr_nelems;
   
    int  arr_is_struct_ptr;
    char arr_struct_type[32];
   
    int  arr_is_array_ptr;
} Local;
static Local locals[LOCAL_MAX];
static int   nlocals=0;
static int   stack_size=0;  /* current frame size in bytes */

static void locals_clear(){ nlocals=0; stack_size=0; }

static int local_get(const char *name){
    for(int i=0;i<nlocals;i++) if(strcmp(locals[i].name,name)==0) return locals[i].rbp_off;
    return 0; /* 0 = not found */
}

static Local *local_find(const char *name){
    for(int i=0;i<nlocals;i++) if(strcmp(locals[i].name,name)==0) return &locals[i];
    return NULL;
}

static int local_alloc(const char *name){
    int existing=local_get(name);
    if(existing) return existing;
    stack_size+=8;
    locals[nlocals].rbp_off=-stack_size;
    locals[nlocals].is_struct=0;
    locals[nlocals].is_ref=0;
    locals[nlocals].is_array=0;
    strncpy(locals[nlocals].name,name,63);
    nlocals++;
    return -stack_size;
}

static Local *local_alloc_struct(const char *name, const char *struct_type){
    Local *existing=local_find(name);
    if(existing && existing->is_struct && !existing->is_ref && strcmp(existing->struct_type,struct_type)==0)
        return existing;
    NStructDef *def=nstruct_find(struct_type);
    int nfields=def?def->nfields:0;
    if(nfields<1) nfields=1; /* degrade to a single word rather than 0 bytes */
    int field0_off=0;
    for(int i=0;i<nfields;i++){ stack_size+=8; if(i==0) field0_off=-stack_size; }
   
    Local *L = existing ? existing : &locals[nlocals++];
    strncpy(L->name,name,63); L->name[63]=0;
    L->rbp_off=field0_off;
    L->is_float=0;
    L->is_struct=1;
    L->is_ref=0;
    L->is_array=0;
    strncpy(L->struct_type,struct_type,31); L->struct_type[31]=0;
    for(int i=0;i<8;i++) L->field_is_float[i]=0;
    return L;
}

static Local *local_alloc_struct_ref(const char *name, const char *struct_type){
    int off=local_alloc(name);
    Local *L=local_find(name);
    L->is_struct=1;
    L->is_ref=1;
    L->is_array=0;
    strncpy(L->struct_type,struct_type,31); L->struct_type[31]=0;
    for(int i=0;i<8;i++) L->field_is_float[i]=0;
    (void)off;
    return L;
}

static Local *local_alloc_array(const char *name, int nelems){
    Local *existing=local_find(name);
    if(existing && existing->is_array && existing->arr_nelems==nelems)
        return existing;
    if(nelems<1) nelems=1;
    int elem0_off=0;
    for(int i=0;i<nelems;i++){ stack_size+=8; if(i==0) elem0_off=-stack_size; }
   
    Local *L = existing ? existing : &locals[nlocals++];
    strncpy(L->name,name,63); L->name[63]=0;
    L->rbp_off=elem0_off;
    L->is_float=0;
    L->is_struct=0;
    L->is_ref=0;
    L->is_array=1;
    L->arr_nelems=nelems;
    L->arr_is_struct_ptr=0; /* set by compile_array_lit_into if elements turn out to be struct locals */
    L->arr_struct_type[0]=0;
    L->arr_is_array_ptr=0; /* set by compile_array_lit_into if elements turn out to be array locals */
    return L;
}

static int nstruct_field_offset(Local *L, const char *field_name, int *out_off, int *out_is_float){
    if(!L->is_struct) return 0;
    NStructDef *def=nstruct_find(L->struct_type);
    if(!def) return 0;
    for(int i=0;i<def->nfields;i++){
        if(strcmp(def->fields[i],field_name)==0){
            *out_off=L->rbp_off-i*8;
            *out_is_float=L->field_is_float[i];
            return 1;
        }
    }
    return 0;
}

static int nstruct_field_ptr_offset(Local *L, const char *field_name, int *out_off){
    if(!L->is_struct || !L->is_ref) return 0;
    NStructDef *def=nstruct_find(L->struct_type);
    if(!def) return 0;
    for(int i=0;i<def->nfields;i++){
        if(strcmp(def->fields[i],field_name)==0){ *out_off=-i*8; return 1; }
    }
    return 0;
}

static int nstruct_field_offset_by_type(const char *struct_type, const char *field_name, int *out_off){
    NStructDef *def=nstruct_find(struct_type);
    if(!def) return 0;
    for(int i=0;i<def->nfields;i++){
        if(strcmp(def->fields[i],field_name)==0){ *out_off=-i*8; return 1; }
    }
    return 0;
}

#define FN_STRUCT_MAX 32
typedef struct { char fn_name[64]; char struct_type[32]; } FnStructReturn;
static FnStructReturn fn_struct_returns[FN_STRUCT_MAX];
static int             n_fn_struct_returns=0;

static const char *fn_returns_struct(const char *fn_name){
    for(int i=0;i<n_fn_struct_returns;i++)
        if(strcmp(fn_struct_returns[i].fn_name,fn_name)==0) return fn_struct_returns[i].struct_type;
    return NULL;
}
static void fn_struct_return_register(const char *fn_name, const char *struct_type){
    if(n_fn_struct_returns>=FN_STRUCT_MAX) return;
    if(fn_returns_struct(fn_name)) return;
    FnStructReturn *r=&fn_struct_returns[n_fn_struct_returns++];
    int l1=(int)strlen(fn_name); if(l1>63) l1=63;
    memcpy(r->fn_name,fn_name,l1); r->fn_name[l1]=0;
    int l2=(int)strlen(struct_type); if(l2>31) l2=31;
    memcpy(r->struct_type,struct_type,l2); r->struct_type[l2]=0;
}

#define FN_PARAM_MAX 64
#define SCAN_LOCAL_MAX 16
typedef struct { char fn_name[64]; int param_idx; char struct_type[32]; } FnParamStruct;
static FnParamStruct fn_param_structs[FN_PARAM_MAX];
static int            n_fn_param_structs=0;

static const char *fn_param_struct_type(const char *fn_name, int idx){
    for(int i=0;i<n_fn_param_structs;i++)
        if(fn_param_structs[i].param_idx==idx && strcmp(fn_param_structs[i].fn_name,fn_name)==0)
            return fn_param_structs[i].struct_type;
    return NULL;
}
static void fn_param_struct_register(const char *fn_name, int idx, const char *struct_type){
    if(fn_param_struct_type(fn_name,idx)) return; /* first sighting wins */
    if(n_fn_param_structs>=FN_PARAM_MAX) return;
    FnParamStruct *r=&fn_param_structs[n_fn_param_structs++];
    int l1=(int)strlen(fn_name); if(l1>63) l1=63;
    memcpy(r->fn_name,fn_name,l1); r->fn_name[l1]=0;
    r->param_idx=idx;
    int l2=(int)strlen(struct_type); if(l2>31) l2=31;
    memcpy(r->struct_type,struct_type,l2); r->struct_type[l2]=0;
}

static void scan_call_args_for_struct_params(Node *call, char names[][64], char types[][32], int nlocal){
    if(!call || !call->name[0]) return;
    for(int ai=0; ai<call->argc && ai<4; ai++){
        Node *arg=call->args[ai];
        if(!arg || arg->kind!=ND_IDENT) continue;
        for(int j=0;j<nlocal;j++){
            if(strcmp(names[j],arg->name)==0){
                fn_param_struct_register(call->name, ai, types[j]);
                break;
            }
        }
    }
}

static void scan_fn_body_for_param_structs(Node *fn){
    Node *body=fn?fn->body:NULL;
    if(!body) return;
    char names[SCAN_LOCAL_MAX][64]; char types[SCAN_LOCAL_MAX][32]; int n=0;
    for(int pi=0; pi<fn->argc && pi<4 && n<SCAN_LOCAL_MAX; pi++){
        const char *pst=fn_param_struct_type(fn->name,pi);
        if(pst){
            int nl=(int)strlen(fn->field_names[pi]); if(nl>63) nl=63;
            memcpy(names[n],fn->field_names[pi],nl); names[n][nl]=0;
            int tl=(int)strlen(pst); if(tl>31) tl=31;
            memcpy(types[n],pst,tl); types[n][tl]=0;
            n++;
        }
    }
    for(int i=0;i<body->stmtc;i++){
        Node *s=body->stmts[i];
        if(!s) continue;
        if((s->kind==ND_LET||s->kind==ND_VAR) && s->right){
            if(s->right->kind==ND_STRUCT_LIT && n<SCAN_LOCAL_MAX){
                int nl=(int)strlen(s->name); if(nl>63) nl=63;
                memcpy(names[n],s->name,nl); names[n][nl]=0;
                int tl=(int)strlen(s->right->name); if(tl>31) tl=31;
                memcpy(types[n],s->right->name,tl); types[n][tl]=0;
                n++;
            } else if(s->right->kind==ND_CALL){
                scan_call_args_for_struct_params(s->right, names, types, n);
            }
        } else if(s->kind==ND_ASSIGN && s->right){
            const char *aname=(s->name[0])?s->name:(s->left&&s->left->name[0]?s->left->name:"");
            if(s->right->kind==ND_STRUCT_LIT){
                int found=0;
                for(int j=0;j<n;j++) if(strcmp(names[j],aname)==0){
                    int tl=(int)strlen(s->right->name); if(tl>31) tl=31;
                    memcpy(types[j],s->right->name,tl); types[j][tl]=0;
                    found=1; break;
                }
                if(!found && n<SCAN_LOCAL_MAX){
                    int nl=(int)strlen(aname); if(nl>63) nl=63;
                    memcpy(names[n],aname,nl); names[n][nl]=0;
                    int tl=(int)strlen(s->right->name); if(tl>31) tl=31;
                    memcpy(types[n],s->right->name,tl); types[n][tl]=0;
                    n++;
                }
            } else if(s->right->kind==ND_CALL){
                scan_call_args_for_struct_params(s->right, names, types, n);
            }
        } else if(s->kind==ND_CALL){
            scan_call_args_for_struct_params(s, names, types, n);
        } else if(s->kind==ND_RETURN && s->right && s->right->kind==ND_CALL){
            scan_call_args_for_struct_params(s->right, names, types, n);
        }
    }
}

static int scan_infer_return_struct(Node *body, char *out_type /* size 32 */){
    if(!body) return 0;
    char names[SCAN_LOCAL_MAX][64]; char types[SCAN_LOCAL_MAX][32]; int n=0;
    for(int i=0;i<body->stmtc;i++){
        Node *s=body->stmts[i];
        if(!s) continue;
        if((s->kind==ND_LET||s->kind==ND_VAR) && s->right && s->right->kind==ND_STRUCT_LIT){
            if(n<SCAN_LOCAL_MAX){
                int nl=(int)strlen(s->name); if(nl>63) nl=63;
                memcpy(names[n],s->name,nl); names[n][nl]=0;
                int tl=(int)strlen(s->right->name); if(tl>31) tl=31;
                memcpy(types[n],s->right->name,tl); types[n][tl]=0;
                n++;
            }
        } else if(s->kind==ND_ASSIGN && s->right && s->right->kind==ND_STRUCT_LIT){
            const char *aname=(s->name[0])?s->name:(s->left&&s->left->name[0]?s->left->name:"");
            int found=0;
            for(int j=0;j<n;j++) if(strcmp(names[j],aname)==0){
                int tl=(int)strlen(s->right->name); if(tl>31) tl=31;
                memcpy(types[j],s->right->name,tl); types[j][tl]=0;
                found=1; break;
            }
            if(!found && n<SCAN_LOCAL_MAX){
                int nl=(int)strlen(aname); if(nl>63) nl=63;
                memcpy(names[n],aname,nl); names[n][nl]=0;
                int tl=(int)strlen(s->right->name); if(tl>31) tl=31;
                memcpy(types[n],s->right->name,tl); types[n][tl]=0;
                n++;
            }
        } else if(s->kind==ND_RETURN && s->right && s->right->kind==ND_IDENT){
            for(int j=0;j<n;j++) if(strcmp(names[j],s->right->name)==0){
                memcpy(out_type,types[j],32);
                return 1;
            }
        }
    }
    return 0;
}

/*  call patches  */
#define CALL_PATCH_MAX 512
typedef struct { int code_off; char target[72]; } CallPatch;
static CallPatch call_patches[CALL_PATCH_MAX];
static int       ncall_patches=0;

static void add_call_patch(int off, const char *target){
    call_patches[ncall_patches].code_off=off;
    strncpy(call_patches[ncall_patches].target,target,71);
    ncall_patches++;
}

/*  target  */
/* Target typedef and ys_compile declaration moved to yolish.h */
static Target g_target=TARGET_LINUX;

/*  forward declarations  */
static void compile_node(Node *n);

static void compile_struct_arg_ptr(Local *AL);
static void compile_block(Node *b);

static void emit_net_helpers(void);
static int compile_net_call(Node *n, const char *fn, int is_y_net, int is_y_http, int is_y_db);

/*  x86-64 instruction helpers  */

/* push rax */
static void x_push_rax(){ emit1(0x50); }
/* pop rax */
static void x_pop_rax(){ emit1(0x58); }
/* pop rcx */
/* pop rdi */
/* pop rsi */
/* pop rdx */
/* push rbp */
static void x_push_rbp(){ emit1(0x55); }
/* pop rbp  */
static void x_pop_rbp(){ emit1(0x5d); }
/* mov rbp, rsp */
static void x_mov_rbp_rsp(){ emit3(0x48,0x89,0xe5); }
/* mov rsp, rbp */
static void x_mov_rsp_rbp(){ emit3(0x48,0x89,0xec); }
/* ret */
static void x_ret(){ emit1(0xc3); }
/* nop */

/* sub rsp, imm8 */
static void x_sub_rsp_i8(int8_t n){ emit4(0x48,0x83,0xec,(uint8_t)n); }
/* sub rsp, imm32 */

/* mov rax, imm64 */
static void x_mov_rax_imm64(int64_t v){ emit2(0x48,0xb8); emit_i64(v); }
/* mov rax, imm32 (sign-extended) */
static void x_mov_rax_imm32(int32_t v){ emit2(0x48,0xc7); emit1(0xc0); emit_i32(v); }

/* mov [rbp+off], rax */
static void x_mov_mem_rax(int off){
    if(off>=-128&&off<=127){ emit3(0x48,0x89,0x45); emit1((uint8_t)(int8_t)off); }
    else { emit3(0x48,0x89,0x85); emit_i32(off); }
}
/* mov rax, [rbp+off] */
static void x_mov_rax_mem(int off){
    if(off>=-128&&off<=127){ emit3(0x48,0x8b,0x45); emit1((uint8_t)(int8_t)off); }
    else { emit3(0x48,0x8b,0x85); emit_i32(off); }
}

/* mov r10, [rbp+off] */
static void x_mov_r10_mem(int off){
    if(off>=-128&&off<=127){ emit4(0x4c,0x8b,0x55,(uint8_t)(int8_t)off); }
    else { emit3(0x4c,0x8b,0x95); emit_i32(off); }
}
/* mov [r10+off], rax */
static void x_mov_r10off_rax(int off){
    if(off>=-128&&off<=127){ emit3(0x49,0x89,0x42); emit1((uint8_t)(int8_t)off); }
    else { emit3(0x49,0x89,0x82); emit_i32(off); }
}

static void x_mov_rax_r10off(int off){
    if(off>=-128&&off<=127){ emit4(0x49,0x8b,0x42,(uint8_t)(int8_t)off); }
    else { emit3(0x49,0x8b,0x82); emit_i32(off); }
}

static void x_lea_r10_mem(int off){
    if(off>=-128&&off<=127){ emit4(0x4c,0x8d,0x55,(uint8_t)(int8_t)off); }
    else { emit3(0x4c,0x8d,0x95); emit_i32(off); }
}

static void x_imul_rax_8(){ emit4(0x48,0x6b,0xc0,0x08); }

static void x_sub_r10_rax(){ emit3(0x49,0x29,0xc2); }

static void x_mov_r10_r10off(int off){
    if(off>=-128&&off<=127){ emit4(0x4d,0x8b,0x52,(uint8_t)(int8_t)off); }
    else { emit3(0x4d,0x8b,0x92); emit_i32(off); }
}

static void x_push_r10(){ emit2(0x41,0x52); }
static void x_pop_r10(){ emit2(0x41,0x5a); }

/* add rax, rcx */
static void x_add_rax_rcx(){ emit3(0x48,0x01,0xc8); }
/* sub rax, rcx  (rax = rax - rcx) */
static void x_sub_rax_rcx(){ emit3(0x48,0x29,0xc8); }
/* imul rax, rcx */
static void x_imul_rax_rcx(){ emit4(0x48,0x0f,0xaf,0xc1); }
/* idiv rcx — rax = rax/rcx, rdx = rax%rcx */
static void x_idiv_setup(){
    /* cqo (sign-extend rax into rdx) */
    emit2(0x48,0x99);
    /* idiv rcx */
    emit3(0x48,0xf7,0xf9);
}

/* cmp rax, rcx */
static void x_cmp_rax_rcx(){ emit3(0x48,0x39,0xc8); }
/* test rax, rax */
static void x_test_rax_rax(){ emit3(0x48,0x85,0xc0); }

/* setCC al + movzx rax,al */
static void x_set_bool(uint8_t cc){
    emit3(0x0f,cc,0xc0);           /* setCC al */
    emit4(0x48,0x0f,0xb6,0xc0);   /* movzx rax, al */
}

/* jmp rel32 — returns patch offset */
static int x_jmp_rel32(){ emit1(0xe9); int p=code_len; emit_i32(0); return p; }
/* jz rel32 */
static int x_jz_rel32(){  emit2(0x0f,0x84); int p=code_len; emit_i32(0); return p; }
/* jnz rel32 */
static int x_jnz_rel32(){ emit2(0x0f,0x85); int p=code_len; emit_i32(0); return p; }
/* jg rel32 (signed greater-than) */
static int x_jg_rel32(){  emit2(0x0f,0x8f); int p=code_len; emit_i32(0); return p; }
/* jl rel32 (signed less-than) */
static int x_jl_rel32(){  emit2(0x0f,0x8c); int p=code_len; emit_i32(0); return p; }
/* jge rel32 (signed greater-or-equal) */
static int x_jge_rel32(){ emit2(0x0f,0x8d); int p=code_len; emit_i32(0); return p; }
/* jle rel32 (signed less-or-equal) */
static int x_jle_rel32(){ emit2(0x0f,0x8e); int p=code_len; emit_i32(0); return p; }

static void x_mov_r64_rbpN(int reg, int8_t disp){
    emit2(0x48,0x8b); emit1((uint8_t)(0x45|(reg<<3))); emit1((uint8_t)disp);
}
static void x_mov_rbpN_r64(int8_t disp, int reg){
    emit2(0x48,0x89); emit1((uint8_t)(0x45|(reg<<3))); emit1((uint8_t)disp);
}
static void x_lea_r64_rbpN(int reg, int8_t disp){
    emit2(0x48,0x8d); emit1((uint8_t)(0x45|(reg<<3))); emit1((uint8_t)disp);
}
static void x_mov_r64_imm32(int reg, int32_t imm){
    emit2(0x48,0xc7); emit1((uint8_t)(0xc0|reg)); emit_i32(imm);
}
static void x_mov_qword_rbpN_imm32(int8_t disp, int32_t imm){
    emit2(0x48,0xc7); emit1((uint8_t)(0x45|0)); emit1((uint8_t)disp); emit_i32(imm);
}

static void x_lea_r10_rbpN(int8_t disp){
    emit2(0x4c,0x8d); emit1(0x55); emit1((uint8_t)disp); /* lea r10,[rbp+disp8] */
}
static void x_mov_r8d_imm32(int32_t imm){
    emit2(0x41,0xb8); emit_i32(imm); /* mov r8d,imm32 (zero-extends to r8) */
}
static void x_mov_r9d_imm32(int32_t imm){
    emit2(0x41,0xb9); emit_i32(imm); /* mov r9d,imm32 */
}
static void x_mov_r10d_imm32(int32_t imm){
    emit2(0x41,0xba); emit_i32(imm); /* mov r10d,imm32 */
}
static void x_lea_r8_rbpN32(int32_t disp){
    emit3(0x4c,0x8d,0x85); emit_i32(disp); /* lea r8,[rbp+disp32] */
}
static void x_lea_r9_rbpN32(int32_t disp){
    emit3(0x4c,0x8d,0x8d); emit_i32(disp); /* lea r9,[rbp+disp32] */
}
static void x_lea_r10_rbpN32(int32_t disp){
    emit3(0x4c,0x8d,0x95); emit_i32(disp); /* lea r10,[rbp+disp32] */
}

static void x_mov_r64_rbpN32(int reg, int32_t disp){
    emit2(0x48,0x8b); emit1((uint8_t)(0x85|(reg<<3))); emit_i32(disp);
}
static void x_mov_rbpN32_r64(int32_t disp, int reg){
    emit2(0x48,0x89); emit1((uint8_t)(0x85|(reg<<3))); emit_i32(disp);
}
static void x_lea_r64_rbpN32(int reg, int32_t disp){
    emit2(0x48,0x8d); emit1((uint8_t)(0x85|(reg<<3))); emit_i32(disp);
}
static void x_mov_qword_rbpN32_imm32(int32_t disp, int32_t imm){
    emit2(0x48,0xc7); emit1(0x85); emit_i32(disp); emit_i32(imm);
}
static void x_mov_byte_rbpN32_al(int32_t disp){
    emit1(0x88); emit1(0x85); emit_i32(disp); /* mov [rbp+disp32], al */
}

static void x_mov_al_rbx_idx(int idxreg){
    emit1(0x8a); emit1(0x04); emit1((uint8_t)(0x03|(idxreg<<3)));
}
static void x_mov_rbx_idx_dl(int idxreg){
    emit1(0x88); emit1(0x14); emit1((uint8_t)(0x03|(idxreg<<3)));
}

static void x_mov_r64_idx8(int dstreg, int basereg, int idxreg){
    emit1(0x48); emit1(0x8b);
    emit1((uint8_t)(0x04 | (dstreg<<3)));
    emit1((uint8_t)(0xc0 | (idxreg<<3) | basereg));
}

static void x_cmp_byte_idx1_imm8(int basereg, int idxreg, uint8_t imm){
    emit1(0x80); emit1(0x3c);
    emit1((uint8_t)((idxreg<<3)|basereg));
    emit1(imm);
}

static void x_movzx_r32_idx1(int dstreg, int basereg, int idxreg){
    emit1(0x0f); emit1(0xb6);
    emit1((uint8_t)(0x04|(dstreg<<3)));
    emit1((uint8_t)((idxreg<<3)|basereg));
}

static void x_mov_r64_from_data(int reg, int data_off){
    emit2(0x48,0x8b);
    emit1((uint8_t)((reg<<3)|0x05));
    add_reloc(RELOC_DATA,code_len,data_off);
    emit_i32(0);
}
static void x_mov_data_from_r64(int data_off, int reg){
    emit2(0x48,0x89);
    emit1((uint8_t)((reg<<3)|0x05));
    add_reloc(RELOC_DATA,code_len,data_off);
    emit_i32(0);
}

static void x_lea_rdx_codeaddr(int label_code_off){
    emit3(0x48,0x8d,0x15);
    add_reloc(RELOC_CODEADDR,code_len,label_code_off);
    emit_i32(0);
}

/* patch jump at patch_off to jump to here */
static void x_patch_here(int patch_off){
    patch_i32(patch_off, (int32_t)(code_len - (patch_off+4)));
}

/* call rel32 */
/* call rel32 — unresolved, returns offset to patch */
static int x_call_unresolved(){
    emit1(0xe8);
    int p=code_len;
    emit_i32(0);
    return p;
}

/* lea rax, [rip + off] — for data pointer */

/*  runtime helper stubs  */
/* We need print_str and print_int as runtime helpers.
   They're emitted once at the start of the code section. */

/* Helper offsets */
static int helper_print_str_off  = -1;
static int helper_print_int_off  = -1;
static int helper_print_nl_off   = -1;
static int helper_exit_off       = -1;
static int helper_print_float_off = -1;

static int g_last_float = 0;

static char g_cur_fn_struct_ret_type[32] = {0};
static int  g_cur_fn_struct_ret_ptr_off = 0;

/* SSE2 helpers */
static void x_movq_xmm0_rax(){ emit4(0x66,0x48,0x0f,0x6e); emit1(0xc0); }
static void x_movq_xmm1_rcx(){ emit4(0x66,0x48,0x0f,0x6e); emit1(0xc9); }
static void x_movq_rax_xmm0(){ emit4(0x66,0x48,0x0f,0x7e); emit1(0xc0); }
static void x_addsd(){ emit4(0xf2,0x0f,0x58,0xc1); }
static void x_subsd(){ emit4(0xf2,0x0f,0x5c,0xc1); }
static void x_mulsd(){ emit4(0xf2,0x0f,0x59,0xc1); }
static void x_divsd(){ emit4(0xf2,0x0f,0x5e,0xc1); }
static void x_ucomisd(){ emit4(0x66,0x0f,0x2e,0xc1); }
static void x_cvtsi2sd_xmm0_rax(){ emit4(0xf2,0x48,0x0f,0x2a); emit1(0xc0); }
static void x_cvtsi2sd_xmm1_rcx(){ emit4(0xf2,0x48,0x0f,0x2a); emit1(0xc9); }
static void x_cvtsi2sd_xmm1_rbx(){ emit4(0xf2,0x48,0x0f,0x2a); emit1(0xcb); }
static void x_cvttsd2si_rax_xmm0(){ emit4(0xf2,0x48,0x0f,0x2c); emit1(0xc0); }
static void x_cvttsd2si_rbx_xmm0(){ emit4(0xf2,0x48,0x0f,0x2c); emit1(0xd8); }

/* SYS_write on Linux = 1, macOS = 0x2000004 */
/* SYS_exit  on Linux = 60, macOS = 0x2000001 */

/*  helper emitters  */
/* Reset and use a clean approach */

static void emit_float_helper(void){
    int sn=(g_target==TARGET_LINUX)?1:0x2000004;
    helper_print_float_off=code_len;
    sym_define("__ys_print_float",code_len);
    x_push_rbp(); x_mov_rbp_rsp();
    emit1(0x53); emit4(0x48,0x83,0xec,0x28);
    /* movq xmm0,rdi (load double bits from rdi) */
    emit4(0x66,0x48,0x0f,0x6e); emit1(0xc7);
    /* save xmm0 → [rbp-16] */
    emit4(0xf2,0x0f,0x11,0x45); emit1(0xf0);
    /* check sign */
    x_movq_rax_xmm0();
    emit3(0x48,0xc1,0xe8); emit1(0x3f);
    x_test_rax_rax();
    int jns=code_len; emit2(0x74,0x00);
    /* print '-' */
    emit4(0x48,0x83,0xec,0x08); emit4(0xc6,0x04,0x24,0x2d);
    emit3(0x48,0x89,0xe6); x_mov_rax_imm32(1); emit3(0x48,0x89,0xc2);
    x_mov_rax_imm32(1); emit3(0x48,0x89,0xc7);
    x_mov_rax_imm32(sn); emit2(0x0f,0x05);
    emit4(0x48,0x83,0xc4,0x08);
    /* flip sign bit */
    emit4(0xf2,0x0f,0x10,0x45); emit1(0xf0);
    x_movq_rax_xmm0();
    emit2(0x48,0xb9); emit_i64((int64_t)((uint64_t)1<<63));
    emit3(0x48,0x31,0xc8); x_movq_xmm0_rax();
    emit4(0xf2,0x0f,0x11,0x45); emit1(0xf0);
    code_buf[jns+1]=(uint8_t)(code_len-(jns+2));
    /* integer part */
    emit4(0xf2,0x0f,0x10,0x45); emit1(0xf0);
    x_cvttsd2si_rbx_xmm0();
    emit3(0x48,0x89,0xdf); int pi=x_call_unresolved(); add_call_patch(pi,"__ys_print_int");
    /* print '.' */
    emit4(0x48,0x83,0xec,0x08); emit4(0xc6,0x04,0x24,0x2e);
    emit3(0x48,0x89,0xe6); x_mov_rax_imm32(1); emit3(0x48,0x89,0xc2);
    x_mov_rax_imm32(1); emit3(0x48,0x89,0xc7);
    x_mov_rax_imm32(sn); emit2(0x0f,0x05);
    emit4(0x48,0x83,0xc4,0x08);
    /* frac = xmm0 - float(rbx) */
    emit4(0xf2,0x0f,0x10,0x45); emit1(0xf0);
    x_cvtsi2sd_xmm1_rbx(); x_subsd();
    /* *1e6 */
    int c1e6=data_len;
    { double v=1000000.0; int64_t b; memcpy(&b,&v,8);
      for(int i=0;i<8;i++) data_buf[data_len++]=(uint8_t)(b>>(i*8)); }
    emit4(0xf2,0x0f,0x10,0x0d);
    add_reloc(RELOC_DATA,code_len,c1e6); emit_i32(0);
    x_mulsd(); x_cvttsd2si_rax_xmm0();
    emit3(0x48,0x89,0x45); emit1(0xf8);
    x_mov_rax_imm32(10); emit3(0x48,0x89,0xc3);
    emit3(0x48,0x8b,0x45); emit1(0xf8);
    { int8_t doff[6]={-6,-5,-4,-3,-2,-1};
      for(int di=0;di<6;di++){
        emit3(0x48,0x31,0xd2); emit3(0x48,0xf7,0xf3);
        emit3(0x80,0xc2,0x30);
        emit3(0x88,0x55,(uint8_t)(int8_t)doff[5-di]);
      }
    }
    emit3(0x48,0x8d,0x75); emit1(0xfa);
    x_mov_rax_imm32(6); emit3(0x48,0x89,0xc2);
    x_mov_rax_imm32(1); emit3(0x48,0x89,0xc7);
    x_mov_rax_imm32(sn); emit2(0x0f,0x05);
    emit4(0x48,0x83,0xc4,0x28); emit1(0x5b);
    x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
}

static void emit_helpers(void){
    /*  print_str(rdi=buf, rsi=len)  */
    /* SysV ABI: rdi=buf ptr, rsi=len */
    /* Linux/macOS syscall write(fd=1, buf, len): rax=nr, rdi=fd, rsi=buf, rdx=len */
    helper_print_str_off=code_len;
    sym_define("__ys_print_str",code_len);
    if(g_target==TARGET_LINUX||g_target==TARGET_MACOS||g_target==TARGET_EXPLOIDUS){
        int sn=(g_target==TARGET_LINUX)?1:(g_target==TARGET_EXPLOIDUS)?7:0x2000004;
        /* on entry: rdi=buf, rsi=len */
        emit3(0x48,0x89,0xf2); /* mov rdx, rsi  (len → rdx) */
        emit3(0x48,0x89,0xfe); /* mov rsi, rdi  (buf → rsi) */
        x_mov_rax_imm32(1);
        emit3(0x48,0x89,0xc7); /* mov rdi, rax  (1 → rdi = stdout fd) */
        x_mov_rax_imm32(sn);   /* rax = SYS_write */
        emit2(0x0f,0x05);      /* syscall */
        x_ret();
    } else {
        x_ret();
    }

    /*  print_int(rdi=val)  */
    /* Converts int64 to decimal string and writes to stdout */
    helper_print_int_off=code_len;
    sym_define("__ys_print_int",code_len);
    {
        /* push rbx (callee-saved), allocate 24-byte scratch on stack */
        emit1(0x53);             /* push rbx */
        x_sub_rsp_i8(24);        /* sub rsp, 24  (scratch buffer) */
        emit3(0x48,0x89,0xf8);   /* mov rax, rdi  (value) */

        /* handle sign: if rax < 0, write '-' and negate */
        x_test_rax_rax();
        int jns_off=code_len; emit2(0x79,0x00); /* jns +?? */
        /* negative: emit '-' to buf[23] conceptually; instead write sign separately */
        emit3(0x48,0xf7,0xd8);   /* neg rax */
        /* write '-' via syscall inline (1 byte) */
        emit4(0x48,0x83,0xec,0x08); /* sub rsp,8 (align + scratch for '-') */
        /* actually simpler: store '-' on stack */
        emit4(0xc6,0x04,0x24,0x2d); /* mov byte[rsp],'-' */
        /* write(1, rsp, 1) */
        int sn=(g_target==TARGET_LINUX)?1:(g_target==TARGET_EXPLOIDUS)?7:0x2000004;
        emit3(0x48,0x89,0xe6);   /* mov rsi,rsp */
        emit3(0x48,0xc7,0xc2); emit_i32(1); /* mov rdx,1 */
        x_mov_rax_imm32(1);
        emit3(0x48,0x89,0xc7);   /* mov rdi,1 */
        x_mov_rax_imm32(sn); emit2(0x0f,0x05);
        emit4(0x48,0x83,0xc4,0x08); /* add rsp,8 */
        /* patch jns */
        code_buf[jns_off+1]=(uint8_t)(code_len-(jns_off+2));

        /* digit extraction: rax=value, rbx=digit_count */
        emit3(0x48,0x31,0xdb);   /* xor rbx,rbx */
        int loop_start=code_len;
        emit3(0x48,0x31,0xd2);   /* xor rdx,rdx */
        emit2(0x48,0xb9); emit_i64(10);  /* mov rcx,10 */
        emit3(0x48,0xf7,0xf9);   /* div rcx  → rax=quot, rdx=rem */
        emit3(0x80,0xc2,0x30);   /* add dl,'0' */
        emit3(0x88,0x14,0x1c);   /* mov [rsp+rbx], dl */
        emit3(0x48,0xff,0xc3);   /* inc rbx */
        x_test_rax_rax();
        int jnz_off=code_len; emit2(0x75,0x00); /* jnz loop */
        code_buf[jnz_off+1]=(uint8_t)(loop_start-(jnz_off+2));

        /* reverse digits in [rsp..rsp+rbx-1] */
        emit3(0x48,0x31,0xf6);   /* xor rsi,rsi  (left=0) */
        emit4(0x48,0x8d,0x4b,0xff); /* lea rcx,[rbx-1]  (right) — 4 bytes */
        int rev_start=code_len;
        emit3(0x48,0x39,0xce);   /* cmp rsi,rcx */
        int rev_done=code_len; emit2(0x7d,0x00); /* jge done */
        emit3(0x8a,0x04,0x34);   /* mov al,[rsp+rsi] */
        emit3(0x8a,0x14,0x0c);   /* mov dl,[rsp+rcx] */
        emit3(0x88,0x14,0x34);   /* mov [rsp+rsi],dl */
        emit3(0x88,0x04,0x0c);   /* mov [rsp+rcx],al */
        emit3(0x48,0xff,0xc6);   /* inc rsi */
        emit3(0x48,0xff,0xc9);   /* dec rcx */
        emit2(0xeb,0x00);        /* jmp rev_start */
        code_buf[code_len-1]=(uint8_t)(rev_start-(code_len));
        code_buf[rev_done+1]=(uint8_t)(code_len-(rev_done+2));

        /* write(1, rsp, rbx) */
        int sn2=(g_target==TARGET_LINUX)?1:0x2000004;
        emit3(0x48,0x89,0xe6);   /* mov rsi,rsp */
        emit3(0x48,0x89,0xda);   /* mov rdx,rbx */
        x_mov_rax_imm32(1); emit3(0x48,0x89,0xc7);
        x_mov_rax_imm32(sn2); emit2(0x0f,0x05);

        emit4(0x48,0x83,0xc4,0x18); /* add rsp,24 */
        emit1(0x5b);             /* pop rbx */
        x_ret();
    }

        /*  print_nl()  */
    helper_print_nl_off=code_len;
    sym_define("__ys_print_nl",code_len);
    {
        int nl_data=data_len; data_buf[data_len++]='\n';
        x_push_rbp(); x_mov_rbp_rsp();
        int sn=(g_target==TARGET_LINUX)?1:(g_target==TARGET_EXPLOIDUS)?7:0x2000004;
        emit3(0x48,0x8d,0x35); /* lea rsi,[rip+rel] */
        add_reloc(RELOC_DATA,code_len,nl_data); emit_i32(0);
        x_mov_rax_imm32(1); emit3(0x48,0x89,0xc7);
        x_mov_rax_imm32(1); emit3(0x48,0x89,0xc2);
        x_mov_rax_imm32(sn); emit2(0x0f,0x05);
        x_pop_rbp(); x_ret();
    }

    /*  exit(rdi=code)  */
    helper_exit_off=code_len;
    sym_define("__ys_exit",code_len);
    {
        int sn=(g_target==TARGET_LINUX)?60:(g_target==TARGET_EXPLOIDUS)?0:0x2000001;
        x_mov_rax_imm32(sn);
        emit2(0x0f,0x05);
        x_ret();
    }

   
    emit_net_helpers();
    emit_float_helper();
}

/*  string length  */
static int ystrlen(const char *s){ int n=0; while(s[n])n++; return n; }

#include "compiler_net.c"

/*  loop/branch label stack  */
#define LABEL_MAX 64
static int break_stack[LABEL_MAX];   /* patch offsets for break */
static int bstack_top=0;
static int continue_stack[LABEL_MAX];
static int cstack_top=0;

/*  compile expression → result in rax  */

static void compile_expr(Node *n){
    if(!n){ x_mov_rax_imm32(0); return; }
    switch(n->kind){
    case ND_INT:
        if(n->ival>=-2147483648LL && n->ival<=2147483647LL) x_mov_rax_imm32((int32_t)n->ival);
        else x_mov_rax_imm64(n->ival);
        g_last_float=0; break;
    case ND_BOOL:
        x_mov_rax_imm32(n->ival?1:0); g_last_float=0; break;
    case ND_FLOAT:{
        int64_t bits; double v=n->fval; memcpy(&bits,&v,8);
        x_mov_rax_imm64(bits); g_last_float=1; break;
    }
    case ND_STR:{
        int off=data_add_str(n->sval);
        /* lea rax, [rip + data_off] */
        emit3(0x48,0x8d,0x05);
        add_reloc(RELOC_DATA,code_len,off); emit_i32(0);
        break;
    }
    case ND_IDENT:{
        int off=local_get(n->name);
        g_last_float=0;
        if(off){ x_mov_rax_mem(off);
            for(int _i=0;_i<nlocals;_i++) if(strcmp(locals[_i].name,n->name)==0){g_last_float=locals[_i].is_float;break;}
        } else x_mov_rax_imm32(0);
        break;
    }
    case ND_UNOP:
        compile_expr(n->right);
        if(n->op==TK_MINUS){
            if(g_last_float){ emit2(0x48,0xb9); emit_i64((int64_t)((uint64_t)1<<63)); emit3(0x48,0x31,0xc8); }
            else emit3(0x48,0xf7,0xd8);
        } else if(n->op==TK_NOT){ x_test_rax_rax(); x_set_bool(0x94); g_last_float=0; }
        break;
    case ND_BINOP:{
        /* short-circuit && and || */
        if(n->op==TK_AND){
            compile_expr(n->left); x_test_rax_rax();
            int jz=x_jz_rel32();
            compile_expr(n->right); x_test_rax_rax();
            x_set_bool(0x95); /* setne */
            int jend=x_jmp_rel32();
            x_patch_here(jz);
            x_mov_rax_imm32(0);
            x_patch_here(jend);
            break;
        }
        if(n->op==TK_OR){
            compile_expr(n->left); x_test_rax_rax();
            int jnz=x_jnz_rel32();
            compile_expr(n->right); x_test_rax_rax();
            x_set_bool(0x95);
            int jend=x_jmp_rel32();
            x_patch_here(jnz);
            x_mov_rax_imm32(1);
            x_patch_here(jend);
            break;
        }
        compile_expr(n->left); int _lf=g_last_float; x_push_rax();
        compile_expr(n->right); int _rf=g_last_float;
        emit3(0x48,0x89,0xc1); x_pop_rax();
        if(_lf||_rf||n->left->kind==ND_FLOAT||n->right->kind==ND_FLOAT){
            if(_lf) x_movq_xmm0_rax(); else x_cvtsi2sd_xmm0_rax();
            if(_rf) x_movq_xmm1_rcx(); else x_cvtsi2sd_xmm1_rcx();
            switch(n->op){
            case TK_PLUS:  x_addsd(); x_movq_rax_xmm0(); g_last_float=1; break;
            case TK_MINUS: x_subsd(); x_movq_rax_xmm0(); g_last_float=1; break;
            case TK_STAR:  x_mulsd(); x_movq_rax_xmm0(); g_last_float=1; break;
            case TK_SLASH: x_divsd(); x_movq_rax_xmm0(); g_last_float=1; break;
            case TK_EQEQ: x_ucomisd(); x_set_bool(0x94); g_last_float=0; break;
            case TK_NEQ:  x_ucomisd(); x_set_bool(0x95); g_last_float=0; break;
            case TK_LT:   x_ucomisd(); x_set_bool(0x92); g_last_float=0; break;
            case TK_LTE:  x_ucomisd(); x_set_bool(0x96); g_last_float=0; break;
            case TK_GT:   x_ucomisd(); x_set_bool(0x97); g_last_float=0; break;
            case TK_GTE:  x_ucomisd(); x_set_bool(0x93); g_last_float=0; break;
            default: x_mov_rax_imm32(0); g_last_float=0; break;
            }
        } else {
            g_last_float=0;
            switch(n->op){
            case TK_PLUS:    x_add_rax_rcx(); break;
            case TK_MINUS:   x_sub_rax_rcx(); break;
            case TK_STAR:    x_imul_rax_rcx(); break;
            case TK_SLASH:   x_idiv_setup(); break;
            case TK_PERCENT: x_idiv_setup(); emit3(0x48,0x89,0xd0); break;
            case TK_EQEQ:   x_cmp_rax_rcx(); x_set_bool(0x94); break;
            case TK_NEQ:    x_cmp_rax_rcx(); x_set_bool(0x95); break;
            case TK_LT:     x_cmp_rax_rcx(); x_set_bool(0x9c); break;
            case TK_LTE:    x_cmp_rax_rcx(); x_set_bool(0x9e); break;
            case TK_GT:     x_cmp_rax_rcx(); x_set_bool(0x9f); break;
            case TK_GTE:    x_cmp_rax_rcx(); x_set_bool(0x9d); break;
            default: x_mov_rax_imm32(0); break;
            }
        }
        break;
    }
    case ND_CALL:{
        /* handle builtins */
        const char *fn=n->name;
       
        int is_y_net = n->left && n->left->kind==ND_DOT
            && strcmp(n->left->name,"net")==0
            && n->left->left && n->left->left->kind==ND_IDENT
            && strcmp(n->left->left->name,"y")==0;
        int is_y_http = n->left && n->left->kind==ND_DOT
            && strcmp(n->left->name,"http")==0
            && n->left->left && n->left->left->kind==ND_IDENT
            && strcmp(n->left->left->name,"y")==0;
        int is_y_db = n->left && n->left->kind==ND_DOT
            && strcmp(n->left->name,"db")==0
            && n->left->left && n->left->left->kind==ND_IDENT
            && strcmp(n->left->left->name,"y")==0;
        /* y.println(val) */
        if(strcmp(fn,"println")==0||strcmp(fn,"y.println")==0){
            if(n->argc>0){
                Node *arg=(n->left)?n->args[1]:n->args[0];
                if(!arg){ /* no-arg println: just newline */
                    int p=x_call_unresolved(); add_call_patch(p,"__ys_print_nl"); break;
                }
                if(arg->kind==ND_STR){
                    /* string literal: print_str(ptr, len) */
                    int off=data_add_str(arg->sval);
                    int len=ystrlen(arg->sval);
                    x_lea_arg1_data(off);
                    x_mov_rax_imm32(len);
                    x_arg2_from_rax();
                    int p=x_call_unresolved(); add_call_patch(p,"__ys_print_str");
                } else {
                    compile_expr(arg); x_arg1_from_rax();
                    if(g_last_float){ int p=x_call_unresolved(); add_call_patch(p,"__ys_print_float"); }
                    else { int p=x_call_unresolved(); add_call_patch(p,"__ys_print_int"); }
                }
            }
            /* newline */
            int p2=x_call_unresolved(); add_call_patch(p2,"__ys_print_nl");
            x_mov_rax_imm32(0);
            break;
        }
        /* y.print(val) */
        if(strcmp(fn,"print")==0||strcmp(fn,"y.print")==0){
            if(n->argc>0){
                Node *arg=(n->left)?n->args[1]:n->args[0];
                if(arg&&arg->kind==ND_STR){
                    int off=data_add_str(arg->sval);
                    int len=ystrlen(arg->sval);
                    x_lea_arg1_data(off);
                    x_mov_rax_imm32(len); x_arg2_from_rax();
                    int p=x_call_unresolved(); add_call_patch(p,"__ys_print_str");
                } else if(arg){
                    compile_expr(arg); x_arg1_from_rax();
                    if(g_last_float){ int p=x_call_unresolved(); add_call_patch(p,"__ys_print_float"); }
                    else { int p=x_call_unresolved(); add_call_patch(p,"__ys_print_int"); }
                }
            }
            x_mov_rax_imm32(0);
            break;
        }
        /* y.exit(code) */
        if(strcmp(fn,"exit")==0||strcmp(fn,"y.exit")==0){
            Node *arg=(n->argc>0)?((n->left)?n->args[1]:n->args[0]):NULL;
            if(arg){ compile_expr(arg); x_arg1_from_rax(); }
            else { x_mov_rax_imm32(0); x_arg1_from_rax(); }
            int p=x_call_unresolved(); add_call_patch(p,"__ys_exit");
            break;
        }
       
        if(compile_net_call(n, fn, is_y_net, is_y_http, is_y_db)) break;
        char fn_call_name[68];
        if(strcmp(fn,"main")==0){ snprintf(fn_call_name,68,"__ys_main"); fn=fn_call_name; }
        /* save caller-saved registers we care about: none needed now */
        /* args: rdi, rsi, rdx, rcx, r8, r9 */
        static const uint8_t arg_regs[][3]={
            {0x48,0x89,0xc7}, /* mov rdi,rax */
            {0x48,0x89,0xc6}, /* mov rsi,rax */
            {0x48,0x89,0xc2}, /* mov rdx,rax */
            {0x48,0x89,0xc1}, /* mov rcx,rax */
        };
        int first=(n->left)?1:0; /* skip arg[0]=self for dot calls */
        int nargs=n->argc-first;
        if(nargs>4) nargs=4;
        /* push args in reverse then load */
        for(int i=first;i<n->argc&&i-first<4;i++){
           
            const char *pst=fn_param_struct_type(n->name,i);
            Local *AL = (pst && n->args[i] && n->args[i]->kind==ND_IDENT) ? local_find(n->args[i]->name) : NULL;
            if(AL && AL->is_struct) compile_struct_arg_ptr(AL);
            else compile_expr(n->args[i]);
            x_push_rax();
        }
        for(int i=nargs-1;i>=0;i--){
            x_pop_rax();
            emit3(arg_regs[i][0],arg_regs[i][1],arg_regs[i][2]);
        }
        /* call */
        int p=x_call_unresolved(); add_call_patch(p,fn);
        break;
    }
    case ND_DOT:{
       
        g_last_float=0;
        if(n->left && n->left->kind==ND_IDENT){
            Local *L=local_find(n->left->name);
            if(L && L->is_struct && L->is_ref){
               
                int off;
                if(nstruct_field_ptr_offset(L,n->name,&off)){
                    x_mov_r10_mem(L->rbp_off);
                    x_mov_rax_r10off(off);
                    break;
                }
            } else if(L && L->is_struct){
                int off, isf;
                if(nstruct_field_offset(L,n->name,&off,&isf)){
                    x_mov_rax_mem(off);
                    g_last_float=isf;
                    break;
                }
            }
        }
       
        if(n->left && n->left->kind==ND_INDEX && n->left->left && n->left->left->kind==ND_IDENT){
            Local *AL=local_find(n->left->left->name);
            if(AL && AL->is_array && AL->arr_is_struct_ptr){
                int foff;
                if(nstruct_field_offset_by_type(AL->arr_struct_type,n->name,&foff)){
                    compile_expr(n->left->right); /* index -> rax */
                    x_imul_rax_8();
                    x_lea_r10_mem(AL->rbp_off);
                    x_sub_r10_rax();        /* r10 = &elem[i] */
                    x_mov_r10_r10off(0);    /* r10 = elem[i] itself (the struct pointer) */
                    x_mov_rax_r10off(foff);
                    break;
                }
            }
        }
        x_mov_rax_imm32(0);
        break;
    }
    case ND_INDEX:{
       
        g_last_float=0;
        if(n->left && n->left->kind==ND_IDENT){
            Local *L=local_find(n->left->name);
            if(L && L->is_array){
                compile_expr(n->right); /* index -> rax */
                x_imul_rax_8();
                x_lea_r10_mem(L->rbp_off);
                x_sub_r10_rax();        /* r10 = &elem[i] */
                x_mov_rax_r10off(0);
                break;
            }
        }
       
        if(n->left && n->left->kind==ND_INDEX && n->left->left && n->left->left->kind==ND_IDENT){
            Local *L=local_find(n->left->left->name);
            if(L && L->is_array && L->arr_is_array_ptr){
                compile_expr(n->left->right); /* outer index i -> rax */
                x_imul_rax_8();
                x_lea_r10_mem(L->rbp_off);
                x_sub_r10_rax();         /* r10 = &outer_elem[i] */
                x_mov_r10_r10off(0);     /* r10 = outer_elem[i] itself (inner array's address) */
                x_push_r10();            /* save — n->right may itself use r10 as scratch */
                compile_expr(n->right);  /* inner index j -> rax */
                x_imul_rax_8();
                x_pop_r10();             /* restore inner array's address */
                x_sub_r10_rax();         /* r10 = &inner[j] */
                x_mov_rax_r10off(0);
                break;
            }
        }
        x_mov_rax_imm32(0);
        break;
    }
    default:
        x_mov_rax_imm32(0);
        break;
    }
}

static void compile_struct_lit_into(Node *lit, Local *L){
    NStructDef *def=nstruct_find(L->struct_type);
    if(!def) return;
    for(int fi=0; fi<def->nfields; fi++){
        for(int li=0; li<lit->argc; li++){
            if(strcmp(lit->field_names[li],def->fields[fi])==0){
                compile_expr(lit->args[li]);
                int off=L->rbp_off - fi*8;
                x_mov_mem_rax(off);
                L->field_is_float[fi]=g_last_float;
                break;
            }
        }
    }
}

static void compile_array_lit_into(Node *lit, Local *L){
    int nc = (lit->stmtc > 0) ? lit->stmtc : lit->argc;
    if(nc>L->arr_nelems) nc=L->arr_nelems;
    if(nc>0){
        Node *el0 = (lit->stmtc > 0) ? lit->stmts[0] : lit->args[0];
        if(el0 && el0->kind==ND_IDENT){
            Local *AL0=local_find(el0->name);
            if(AL0 && AL0->is_struct){
                L->arr_is_struct_ptr=1;
                strncpy(L->arr_struct_type,AL0->struct_type,31); L->arr_struct_type[31]=0;
            } else if(AL0 && AL0->is_array){
               
                L->arr_is_array_ptr=1;
            }
        }
    }
    for(int i=0;i<nc;i++){
        Node *el = (lit->stmtc > 0) ? lit->stmts[i] : lit->args[i];
        if(L->arr_is_struct_ptr && el && el->kind==ND_IDENT){
            Local *AL=local_find(el->name);
            if(AL && AL->is_struct){ compile_struct_arg_ptr(AL); x_mov_mem_rax(L->rbp_off - i*8); continue; }
        }
        if(L->arr_is_array_ptr && el && el->kind==ND_IDENT){
            Local *AL=local_find(el->name);
            if(AL && AL->is_array){
                /* address of AL's element 0 (lea rax,[rbp+AL->rbp_off]) */
                if(AL->rbp_off>=-128 && AL->rbp_off<=127){ emit3(0x48,0x8d,0x45); emit1((uint8_t)(int8_t)AL->rbp_off); }
                else { emit3(0x48,0x8d,0x85); emit_i32(AL->rbp_off); }
                x_mov_mem_rax(L->rbp_off - i*8);
                continue;
            }
        }
        compile_expr(el);
        x_mov_mem_rax(L->rbp_off - i*8);
    }
}

static void compile_struct_arg_ptr(Local *AL){
    if(AL->is_ref){
        x_mov_rax_mem(AL->rbp_off);
        return;
    }
    if(AL->rbp_off>=-128 && AL->rbp_off<=127){
        emit3(0x48,0x8d,0x45); emit1((uint8_t)(int8_t)AL->rbp_off);
    } else {
        emit3(0x48,0x8d,0x85); emit_i32(AL->rbp_off);
    }
}

static void compile_struct_returning_call(Node *call, Local *destL){
    static const uint8_t arg_regs[][3]={
        {0x48,0x89,0xc6}, /* mov rsi,rax */
        {0x48,0x89,0xc2}, /* mov rdx,rax */
        {0x48,0x89,0xc1}, /* mov rcx,rax */
    };
    int nargs=call->argc; if(nargs>3) nargs=3;
    for(int i=0;i<nargs;i++){
        const char *pst=fn_param_struct_type(call->name,i);
        Local *AL = (pst && call->args[i] && call->args[i]->kind==ND_IDENT) ? local_find(call->args[i]->name) : NULL;
        if(AL && AL->is_struct) compile_struct_arg_ptr(AL);
        else compile_expr(call->args[i]);
        x_push_rax();
    }
    for(int i=nargs-1;i>=0;i--){ x_pop_rax(); emit3(arg_regs[i][0],arg_regs[i][1],arg_regs[i][2]); }
    /* rdi = &destL (lea rdi,[rbp+destL->rbp_off]) */
    if(destL->rbp_off>=-128 && destL->rbp_off<=127){
        emit3(0x48,0x8d,0x7d); emit1((uint8_t)(int8_t)destL->rbp_off);
    } else {
        emit3(0x48,0x8d,0xbd); emit_i32(destL->rbp_off);
    }
    int p=x_call_unresolved(); add_call_patch(p,call->name);
}

/*  compile statement  */
static void compile_node(Node *n){
    if(!n) return;
    switch(n->kind){
    case ND_LET:
    case ND_VAR:{
       
        if(n->right && n->right->kind==ND_STRUCT_LIT){
            Local *L=local_alloc_struct(n->name, n->right->name);
            compile_struct_lit_into(n->right, L);
            break;
        }
       
        if(n->right && n->right->kind==ND_ARRAY){
            int nc = (n->right->stmtc > 0) ? n->right->stmtc : n->right->argc;
            Local *L=local_alloc_array(n->name, nc);
            compile_array_lit_into(n->right, L);
            break;
        }
       
        if(n->right && n->right->kind==ND_CALL){
            const char *rt=fn_returns_struct(n->right->name);
            if(rt){
                Local *L=local_alloc_struct(n->name, rt);
                compile_struct_returning_call(n->right, L);
                break;
            }
        }
        compile_expr(n->right);
        int off=local_alloc(n->name);
        for(int _i=0;_i<nlocals;_i++) if(strcmp(locals[_i].name,n->name)==0){locals[_i].is_float=g_last_float;break;}
        x_mov_mem_rax(off); break;
    }
    case ND_ASSIGN:{
        /* target name is in n->left->name (parser stores ident as left child) */
        const char *aname = (n->name[0]) ? n->name
                          : (n->left && n->left->name[0]) ? n->left->name : "";
       
        if(n->left && n->left->kind==ND_DOT && n->left->left && n->left->left->kind==ND_INDEX
           && n->left->left->left && n->left->left->left->kind==ND_IDENT){
            Local *AL=local_find(n->left->left->left->name);
            if(AL && AL->is_array && AL->arr_is_struct_ptr){
                int foff;
                if(nstruct_field_offset_by_type(AL->arr_struct_type,n->left->name,&foff)){
                    compile_expr(n->right);          /* value -> rax */
                    x_push_rax();
                    compile_expr(n->left->left->right); /* index -> rax */
                    x_imul_rax_8();
                    x_lea_r10_mem(AL->rbp_off);
                    x_sub_r10_rax();                 /* r10 = &elem[i] */
                    x_mov_r10_r10off(0);              /* r10 = elem[i] (struct pointer) */
                    x_pop_rax();                      /* restore value */
                    x_mov_r10off_rax(foff);
                }
                break;
            }
        }
       
        if(n->left && n->left->kind==ND_DOT && n->left->left && n->left->left->kind==ND_IDENT){
            Local *L=local_find(n->left->left->name);
            if(L && L->is_struct && L->is_ref){
               
                int off;
                if(nstruct_field_ptr_offset(L,n->left->name,&off)){
                    compile_expr(n->right);
                    x_mov_r10_mem(L->rbp_off);
                    x_mov_r10off_rax(off);
                }
                break;
            } else if(L && L->is_struct){
                NStructDef *def=nstruct_find(L->struct_type);
                if(def){
                    for(int fi=0; fi<def->nfields; fi++){
                        if(strcmp(def->fields[fi],n->left->name)==0){
                            compile_expr(n->right);
                            int off=L->rbp_off - fi*8;
                            x_mov_mem_rax(off);
                            L->field_is_float[fi]=g_last_float;
                            break;
                        }
                    }
                }
                break;
            }
        }
       
        if(n->left && n->left->kind==ND_INDEX && n->left->left && n->left->left->kind==ND_INDEX
           && n->left->left->left && n->left->left->left->kind==ND_IDENT){
            Local *L=local_find(n->left->left->left->name);
            if(L && L->is_array && L->arr_is_array_ptr){
                compile_expr(n->right);           /* value -> rax */
                x_push_rax();
                compile_expr(n->left->left->right); /* outer index i -> rax */
                x_imul_rax_8();
                x_lea_r10_mem(L->rbp_off);
                x_sub_r10_rax();                  /* r10 = &outer_elem[i] */
                x_mov_r10_r10off(0);              /* r10 = inner array's address */
                x_push_r10();
                compile_expr(n->left->right);     /* inner index j -> rax */
                x_imul_rax_8();
                x_pop_r10();
                x_sub_r10_rax();                  /* r10 = &inner[j] */
                x_pop_rax();                       /* restore value */
                x_mov_r10off_rax(0);
                break;
            }
        }
       
        if(n->left && n->left->kind==ND_INDEX && n->left->left && n->left->left->kind==ND_IDENT){
            Local *L=local_find(n->left->left->name);
            if(L && L->is_array){
                compile_expr(n->right);   /* value to store -> rax */
                x_push_rax();
                compile_expr(n->left->right); /* index -> rax */
                x_imul_rax_8();
                x_lea_r10_mem(L->rbp_off);
                x_sub_r10_rax();          /* r10 = &elem[i] */
                x_pop_rax();              /* restore value */
                x_mov_r10off_rax(0);
                break;
            }
        }
       
        if(n->right && n->right->kind==ND_STRUCT_LIT){
            Local *L=local_alloc_struct(aname, n->right->name);
            compile_struct_lit_into(n->right, L);
            break;
        }
       
        if(n->right && n->right->kind==ND_ARRAY){
            int nc = (n->right->stmtc > 0) ? n->right->stmtc : n->right->argc;
            Local *L=local_alloc_array(aname, nc);
            compile_array_lit_into(n->right, L);
            break;
        }
       
        if(n->right && n->right->kind==ND_CALL){
            const char *rt=fn_returns_struct(n->right->name);
            if(rt){
                Local *L=local_alloc_struct(aname, rt);
                compile_struct_returning_call(n->right, L);
                break;
            }
        }
        compile_expr(n->right);
        int off=local_get(aname); if(off==0) off=local_alloc(aname);
        for(int _i=0;_i<nlocals;_i++) if(strcmp(locals[_i].name,aname)==0){locals[_i].is_float=g_last_float;break;}
        x_mov_mem_rax(off); break;
    }
    case ND_STRUCT:
       
        break;
    case ND_RETURN:{
       
        if(g_cur_fn_struct_ret_type[0] && n->right && n->right->kind==ND_IDENT){
            Local *L=local_find(n->right->name);
            if(L && L->is_struct && strcmp(L->struct_type,g_cur_fn_struct_ret_type)==0){
                NStructDef *def=nstruct_find(L->struct_type);
                if(def){
                    x_mov_r10_mem(g_cur_fn_struct_ret_ptr_off);
                    for(int fi=0; fi<def->nfields; fi++){
                       
                        x_mov_rax_mem(L->rbp_off - fi*8);
                        x_mov_r10off_rax(-fi*8);
                    }
                    x_mov_rax_mem(g_cur_fn_struct_ret_ptr_off); /* rax=hidden ptr too, harmless extra courtesy for any caller that happens to check it */
                    x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
                    break;
                }
            }
        }
        if(n->right) compile_expr(n->right);
        else x_mov_rax_imm32(0);
        /* epilogue */
        x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        break;
    }
    case ND_IF:{
        compile_expr(n->cond);
        x_test_rax_rax();
        int jz=x_jz_rel32();
        /* parser stores if-body in n->then, not n->body */
        compile_block(n->then ? n->then : n->body);
        if(n->els){
            int jend=x_jmp_rel32();
            x_patch_here(jz);
            compile_node(n->els);
            x_patch_here(jend);
        } else {
            x_patch_here(jz);
        }
        break;
    }
    case ND_WHILE:{
        int loop_top=code_len;
        compile_expr(n->cond);
        x_test_rax_rax();
        int jz=x_jz_rel32();
        /* push break/continue targets */
        break_stack[bstack_top++]=jz; /* placeholder */
        continue_stack[cstack_top++]=loop_top;
        compile_block(n->body);
        int jback=x_jmp_rel32();
        patch_i32(jback,(int32_t)(loop_top-(jback+4)));
        x_patch_here(jz);
        bstack_top--; cstack_top--;
        break;
    }
    case ND_FOR:{
        /* for i in lo..hi  (exclusive upper bound) */
        if(n->cond && n->cond->kind==ND_BINOP && n->cond->op==TK_DOTDOT){
            /* allocate loop var and hi bound on stack */
            compile_expr(n->cond->left);
            int i_off  = local_alloc(n->name);
            x_mov_mem_rax(i_off);              /* i = lo */
            compile_expr(n->cond->right);
            int hi_off = local_alloc("__for_hi");
            x_mov_mem_rax(hi_off);             /* hi = upper */

            int loop_top = code_len;
            /* cmp i, hi  (both in memory) */
            x_mov_rax_mem(i_off);              /* rax = i */
            emit3(0x48,0x89,0xc1);             /* mov rcx,rax */
            x_mov_rax_mem(hi_off);             /* rax = hi */
            x_cmp_rax_rcx();                   /* cmp hi, i  → flags: hi-i */
            /* jle exit  (i >= hi → hi <= i → hi-i <= 0) */
           
            emit2(0x0f,0x8e); int jle=code_len; emit_i32(0); /* jle exit */

            continue_stack[cstack_top++] = loop_top;
            break_stack[bstack_top++]    = jle;
            compile_block(n->body);

            /* i++ */
            x_mov_rax_mem(i_off);
            emit3(0x48,0xff,0xc0);             /* inc rax */
            x_mov_mem_rax(i_off);
            int jback = x_jmp_rel32();
            patch_i32(jback,(int32_t)(loop_top-(jback+4)));
            x_patch_here(jle);
            bstack_top--; cstack_top--;
        }
        break;
    }
    case ND_BREAK:{
        /* jmp to end of loop — add to break patches */
        if(bstack_top>0){
            int p=x_jmp_rel32();
            /* save patch to resolve later */
            break_stack[bstack_top-1]=p; /* overwrite with actual jmp */
        }
        break;
    }
    case ND_CONTINUE:{
        if(cstack_top>0){
            int target=continue_stack[cstack_top-1];
            int p=x_jmp_rel32();
            patch_i32(p,(int32_t)(target-(p+4)));
        }
        break;
    }
    case ND_FN:{
        /* function definition — compile body */
        /* rename "main" to "__ys_main" to avoid clash with ELF entry "main" */
        const char *fn_label=n->name;
        char fn_label_buf[72];
        if(strcmp(n->name,"main")==0){
            snprintf(fn_label_buf,sizeof(fn_label_buf),"__ys_%s",n->name);
            fn_label=fn_label_buf;
        }
        int fn_start=code_len;
        sym_define(fn_label,fn_start);
        Local saved_locals[LOCAL_MAX];
        int saved_nlocals=nlocals, saved_ss=stack_size;
        memcpy(saved_locals,locals,sizeof(Local)*nlocals);
        locals_clear();
        x_push_rbp(); x_mov_rbp_rsp();
        int sub_patch=code_len;
        emit3(0x48,0x81,0xec); emit_i32(0); /* sub rsp, frame — patched later */
       
        const char *ret_struct_type=fn_returns_struct(n->name);
        if(ret_struct_type){
            g_cur_fn_struct_ret_ptr_off=local_alloc("__struct_ret_ptr__");
        }
        memcpy(g_cur_fn_struct_ret_type, ret_struct_type?ret_struct_type:"", ret_struct_type?strlen(ret_struct_type)+1:1);
        /* allocate parameters as locals */
        /* SysV ABI: args in rdi, rsi, rdx, rcx, r8, r9 */
        /* We store each arg onto the stack: mov [rbp+off], reg */
        /* ModRM bytes for mov [rbp+disp8], rdi/rsi/rdx/rcx */
        {
            static const uint8_t modrm[]={0x7d,0x75,0x55,0x4d};
           
            if(ret_struct_type){
               
                if(g_cur_fn_struct_ret_ptr_off>=-128 && g_cur_fn_struct_ret_ptr_off<=127){
                    emit4(0x48,0x89,(uint8_t)(modrm[0]|0x40),(uint8_t)(int8_t)g_cur_fn_struct_ret_ptr_off);
                } else {
                    emit3(0x48,0x89,(uint8_t)(modrm[0]|0x80)); emit_i32(g_cur_fn_struct_ret_ptr_off);
                }
                for(int pi=0; pi<n->argc && pi<3; pi++){
                    const char *pst=fn_param_struct_type(n->name,pi);
                    int poff = pst ? local_alloc_struct_ref(n->field_names[pi],pst)->rbp_off
                                   : local_alloc(n->field_names[pi]);
                    int mi=pi+1; /* rsi,rdx,rcx */
                    if(poff>=-128&&poff<=127){
                        emit4(0x48,0x89,(uint8_t)(modrm[mi]|0x40),(uint8_t)(int8_t)poff);
                    } else {
                        emit3(0x48,0x89,(uint8_t)(modrm[mi]|0x80)); emit_i32(poff);
                    }
                }
            } else {
                for(int pi=0; pi<n->argc && pi<4; pi++){
                    const char *pst=fn_param_struct_type(n->name,pi);
                    int poff = pst ? local_alloc_struct_ref(n->field_names[pi],pst)->rbp_off
                                   : local_alloc(n->field_names[pi]);
                    if(poff>=-128&&poff<=127){
                        emit4(0x48,0x89,(uint8_t)(modrm[pi]|0x40),(uint8_t)(int8_t)poff);
                    } else {
                        emit3(0x48,0x89,(uint8_t)(modrm[pi]|0x80)); emit_i32(poff);
                    }
                }
            }
        }
        /* compile body */
        compile_block(n->body);
        g_cur_fn_struct_ret_type[0]=0;
        /* default return 0 if no return stmt */
        x_mov_rax_imm32(0);
        x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        /* patch sub rsp */
        int frame=(stack_size+15)&~15; /* align to 16 */
        patch_i32(sub_patch+3,frame);
        /* restore outer locals */
        memcpy(locals,saved_locals,sizeof(Local)*saved_nlocals);
        nlocals=saved_nlocals; stack_size=saved_ss;
        break;
    }
    case ND_BLOCK:
        compile_block(n);
        break;
    case ND_ARRAY: /* fallthrough */
    default:
        compile_expr(n);
        break;
    }
}

static void compile_block(Node *b){
    if(!b) return;
    for(int i=0;i<b->stmtc;i++) compile_node(b->stmts[i]);
}

/*  main entry  */

static int resolve_calls(void){
    int nfail=0;
    for(int i=0;i<ncall_patches;i++){
        int target=sym_find(call_patches[i].target);
        if(target<0){
            fprintf(stderr,"ys: unresolved symbol: %s\n",call_patches[i].target);
            nfail++;
            continue;
        }
        int off=call_patches[i].code_off;
        patch_i32(off,(int32_t)(target-(off+4)));
    }
    return nfail;
}

/*  public compile function  */

/*  output format declarations  */
extern int elf_write(const char *path,
    uint8_t *code, int code_len,
    uint8_t *data, int data_len,
    int *reloc_code, int *reloc_data, int nrelocs,
    int entry_off,
    int *ca_code, int *ca_target, int n_ca);

extern int elf_write_dynamic(const char *path,
    uint8_t *code, int code_len,
    uint8_t *data, int data_len,
    int *reloc_code, int *reloc_data, int nrelocs,
    int entry_off,
    const char **needed_libs, int nneeded,
    const char **import_names, int *import_got_offs, int nimports,
    int *ca_code, int *ca_target, int n_ca);

extern int macho_write(const char *path,
    uint8_t *code, int code_len,
    uint8_t *data, int data_len,
    int *reloc_code, int *reloc_data, int nrelocs,
    int entry_off);

extern int pe_write(const char *path,
    uint8_t *code, int code_len,
    uint8_t *data, int data_len,
    int *reloc_code, int *reloc_data, int nrelocs,
    int entry_off,
    int *icall_off, int *icall_idx, int n_icalls);

/*  win32 helpers (emitted when target=windows)  */
static void emit_win32_helpers(void){
   

    /* __ys_print_str(rcx=buf, rdx=len) */
    sym_define("__ys_print_str", code_len);
    helper_print_str_off=code_len;
    x_push_rbp(); x_mov_rbp_rsp();
    x_sub_rsp_i8(0x48); /* 72 bytes: 32 shadow + locals */
    /* WriteFile(handle, buf, len, &written, NULL) */
    /* Windows ABI on entry: rcx=buf, rdx=len (this helper's own proto) */
    /* Save buf/len first, before either register gets clobbered */
    emit3(0x48,0x89,0x4d); emit1(0xe0); /* mov [rbp-32], rcx (buf) */
    emit3(0x48,0x89,0x55); emit1(0xe8); /* mov [rbp-24], rdx (len) */
    /* GetStdHandle(-11) → rax = stdout handle */
    emit3(0x48,0xc7,0xc1); emit_i32(-11); /* mov rcx,-11 */
    add_import_call(0); /* call [rip+GetStdHandle_IAT] */
    /* WriteFile(handle, buf, len, &written, NULL) */
    emit3(0x48,0x89,0xc1); /* mov rcx,rax (handle) */
    emit3(0x48,0x8b,0x55); emit1(0xe0); /* mov rdx,[rbp-32] (buf) */
    emit3(0x4c,0x8b,0x45); emit1(0xe8); /* mov r8,[rbp-24] (len) */
    /* r9 = &written = rsp+0x28 */
    emit4(0x4c,0x8d,0x4c,0x24); emit1(0x28);
   
    emit4(0x48,0xc7,0x44,0x24); emit1(0x20); emit_i32(0);
    add_import_call(1); /* call [rip+WriteFile_IAT] */
    x_mov_rsp_rbp(); x_pop_rbp(); x_ret();

    /* __ys_print_int(rcx=val) */
    sym_define("__ys_print_int", code_len);
    helper_print_int_off=code_len;
    /* Convert int to string (same algorithm as Linux but using rcx ABI) */
    x_push_rbp(); x_mov_rbp_rsp();
    emit1(0x53); /* push rbx */
    x_sub_rsp_i8(48);
    emit3(0x48,0x89,0xc8); /* mov rax,rcx */
    /* rest identical to Linux version */
    int loop_t=code_len;
    emit3(0x48,0x31,0xd2); emit2(0x48,0xb9); emit_i64(10);
    emit3(0x48,0xf7,0xf9); emit3(0x80,0xc2,0x30);
    emit3(0x88,0x14,0x1c); emit3(0x48,0xff,0xc3);
    x_test_rax_rax();
    int jnz3=x_jnz_rel32(); patch_i32(jnz3,(int32_t)(loop_t-(jnz3+4)));
    x_patch_here(jnz3);
    /* reverse */
    emit3(0x48,0x31,0xf6); emit3(0x48,0x89,0xd9); emit3(0x48,0xff,0xc9);
    int rev_t=code_len;
    emit3(0x48,0x39,0xce);
    int rev_d=x_jz_rel32(); code_buf[rev_d-2]=0x8d;
    emit3(0x8a,0x04,0x34); emit3(0x8a,0x14,0x0c);
    emit3(0x88,0x14,0x34); emit3(0x88,0x04,0x0c);
    emit3(0x48,0xff,0xc6); emit3(0x48,0xff,0xc9);
    int jb=x_jmp_rel32(); patch_i32(jb,(int32_t)(rev_t-(jb+4)));
    x_patch_here(rev_d);
    /* call __ys_print_str(rcx=rsp, rdx=rbx) */
    emit3(0x48,0x89,0xe1); /* mov rcx,rsp */
    emit3(0x48,0x89,0xda); /* mov rdx,rbx */
    int p=x_call_unresolved(); add_call_patch(p,"__ys_print_str");
    emit1(0x5b);
    x_mov_rsp_rbp(); x_pop_rbp(); x_ret();

    /* __ys_print_nl() */
    sym_define("__ys_print_nl", code_len);
    helper_print_nl_off=code_len;
    {
        int nl_data=data_len; data_buf[data_len++]='\n';
        x_push_rbp(); x_mov_rbp_rsp();
        emit3(0x48,0x8d,0x0d); /* lea rcx,[rip+nl] */
        add_reloc(RELOC_DATA,code_len,nl_data); emit_i32(0);
        x_mov_rax_imm32(1); emit3(0x48,0x89,0xc2); /* rdx=1 */
        int p2=x_call_unresolved(); add_call_patch(p2,"__ys_print_str");
        x_pop_rbp(); x_ret();
    }

    /* __ys_exit(rcx=code) */
    sym_define("__ys_exit", code_len);
    helper_exit_off=code_len;
    add_import_call(2); /* call [rip+ExitProcess_IAT] */
    x_ret();

   
    sym_define("__ys_win_maybe_pause", code_len);
    x_push_rbp(); x_mov_rbp_rsp();
    x_sub_rsp_i8(0x60); /* 32 shadow + pid buf(8) + read buf/count locals */

    /* GetConsoleProcessList(&pids, 2) -> eax = attached process count */
    emit3(0x48,0x8d,0x4d); emit1(0xf0);   /* lea rcx,[rbp-0x10] (pid buffer) */
    emit1(0xba); emit_i32(2);             /* mov edx,2 */
    add_import_call(3);                   /* call [rip+GetConsoleProcessList_IAT] */
    emit3(0x83,0xf8,0x01);                /* cmp eax,1 */
    int jg_skip=x_jg_rel32();             /* if count>1: skip pause entirely */

    /* print "\nPress Enter to continue . . . " */
    {
        static const char *msg="\nPress Enter to continue . . . ";
        int moff=data_add_str(msg);
        int mlen=ystrlen(msg);
        x_lea_arg1_data(moff);
        x_mov_rax_imm32(mlen); x_arg2_from_rax();
        int pp=x_call_unresolved(); add_call_patch(pp,"__ys_print_str");
    }

    /* GetStdHandle(STD_INPUT_HANDLE = -10) -> rax = console input handle */
    emit3(0x48,0xc7,0xc1); emit_i32(-10); /* mov rcx,-10 */
    add_import_call(0);                   /* call [rip+GetStdHandle_IAT] */

   
    emit3(0x48,0x89,0xc1);                /* mov rcx,rax (handle) */
    emit3(0x48,0x8d,0x55); emit1(0xe0);   /* lea rdx,[rbp-0x20] (buf) */
    emit2(0x41,0xb8); emit_i32(1);        /* mov r8d,1 (nNumberOfBytesToRead) */
    emit3(0x4c,0x8d,0x4d); emit1(0xd0);   /* lea r9,[rbp-0x30] (&bytesRead) */
    emit4(0x48,0xc7,0x44,0x24); emit1(0x20); emit_i32(0); /* [rsp+0x20]=NULL (full 8 bytes) */
    add_import_call(4);                   /* call [rip+ReadFile_IAT] */

    x_patch_here(jg_skip); /* skip_pause: */
    x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
}

/*  compile_program  */
int ys_compile(Node *prog, Target target, const char *outfile){
    if(!prog){ fprintf(stderr,"ys: no AST to compile\n"); return 1; }
    g_target=target;

    code_len=0; data_len=0; nrelocs=0;
    g_dyn_enabled=0; g_dyn_nimports=0; g_dyn_nneeded=0;
    nlocals=0; stack_size=0;
    nsyms=0; ncall_patches=0;

    /* emit runtime helpers */
    if(target==TARGET_WINDOWS) emit_win32_helpers();
    else emit_helpers();

   
    n_nstruct_defs=0;
    for(int i=0;i<prog->stmtc;i++){
        Node *n=prog->stmts[i];
        if(n && n->kind==ND_STRUCT) nstruct_register(n);
    }

   
    n_fn_struct_returns=0;
    for(int i=0;i<prog->stmtc;i++){
        Node *n=prog->stmts[i];
        if(n && n->kind==ND_FN){
            char rt[32];
            if(scan_infer_return_struct(n->body, rt)) fn_struct_return_register(n->name, rt);
        }
    }

   
    n_fn_param_structs=0;
    for(int round=0; round<8; round++){
        int before=n_fn_param_structs;
        for(int i=0;i<prog->stmtc;i++){
            Node *n=prog->stmts[i];
            if(n && n->kind==ND_FN) scan_fn_body_for_param_structs(n);
        }
        if(n_fn_param_structs==before) break; /* no new signatures learned this round */
    }

    /* scan top-level for function definitions first */
    for(int i=0;i<prog->stmtc;i++){
        Node *n=prog->stmts[i];
        if(n && n->kind==ND_FN) compile_node(n);
    }

    /* emit _start / main entry */
    int entry_off=code_len;
    sym_define("_start",entry_off);
    sym_define("main",entry_off);

    x_push_rbp(); x_mov_rbp_rsp();
    int sub_patch=code_len;
    emit3(0x48,0x81,0xec); emit_i32(0); /* sub rsp, frame */

    /* compile top-level statements (non-fn) */
    locals_clear();
    for(int i=0;i<prog->stmtc;i++){
        Node *n=prog->stmts[i];
        if(!n) continue;
        if(n->kind==ND_FN) continue; /* already compiled */
        if(n->kind==ND_CALL&&
           (strcmp(n->name,"main")==0||strcmp(n->name,"fn")==0)) continue;
        /* if there's a main() fn, call it */
        compile_node(n);
    }

    /* call __ys_main() if user defined a main() function */
    if(sym_find("__ys_main")>=0){
        int pm=x_call_unresolved(); add_call_patch(pm,"__ys_main");
    }

   
    if(target==TARGET_WINDOWS){
        int pp=x_call_unresolved(); add_call_patch(pp,"__ys_win_maybe_pause");
    }

    /* exit(0) */
    x_mov_rax_imm32(0);
    x_arg1_from_rax();
    int ep=x_call_unresolved(); add_call_patch(ep,"__ys_exit");

    x_mov_rsp_rbp(); x_pop_rbp(); x_ret();

    /* patch frame size */
    int frame=(stack_size+15)&~15;
    if(frame==0) frame=16;
    patch_i32(sub_patch+3,frame);

    /* resolve all calls */
    int unresolved=resolve_calls();
    if(unresolved>0){
        fprintf(stderr,"ys: compile failed — %d unresolved symbol(s) "
                        "(likely a builtin not yet supported for native "
                        "compilation on this target); no file written.\n",
                        unresolved);
        return 1;
    }

    /* collect reloc arrays */
    static int rc[RELOC_MAX], rd[RELOC_MAX]; int nr=0;
    static int ic_off[RELOC_MAX], ic_idx[RELOC_MAX]; int n_ic=0;
    static int ca_off[RELOC_MAX], ca_target[RELOC_MAX]; int n_ca=0;
    for(int i=0;i<nrelocs;i++){
        if(relocs[i].kind==RELOC_DATA){
            rc[nr]=relocs[i].code_off;
            rd[nr]=relocs[i].target_off;
            nr++;
        } else if(relocs[i].kind==RELOC_CODE){
            ic_off[n_ic]=relocs[i].code_off;
            ic_idx[n_ic]=relocs[i].target_off; /* import index */
            n_ic++;
        } else if(relocs[i].kind==RELOC_CODEADDR){
            ca_off[n_ca]=relocs[i].code_off;
            ca_target[n_ca]=relocs[i].target_off; /* code offset of the referenced label */
            n_ca++;
        }
    }

    /* write output */
    int ret=0;
    switch(target){
    case TARGET_LINUX:
    case TARGET_EXPLOIDUS:
        if(g_dyn_enabled){
            static const char *inames[MAX_DYN_IMPORTS];
            static int igots[MAX_DYN_IMPORTS];
            for(int i=0;i<g_dyn_nimports;i++){ inames[i]=g_dyn_imports[i].name; igots[i]=g_dyn_imports[i].got_off; }
            dynlink_need_library("libc.so.6"); /* always present: puts/exit for dynlink_test, and a safe default */
            static const char *lnames[MAX_DYN_NEEDED];
            for(int i=0;i<g_dyn_nneeded;i++) lnames[i]=g_dyn_needed[i];
            ret=elf_write_dynamic(outfile,code_buf,code_len,data_buf,data_len,rc,rd,nr,entry_off,
                                   lnames,g_dyn_nneeded,inames,igots,g_dyn_nimports,ca_off,ca_target,n_ca);
        } else {
            ret=elf_write(outfile,code_buf,code_len,data_buf,data_len,rc,rd,nr,entry_off,ca_off,ca_target,n_ca);
        }
        break;
    case TARGET_MACOS:
        ret=macho_write(outfile,code_buf,code_len,data_buf,data_len,rc,rd,nr,entry_off);
        break;
    case TARGET_WINDOWS:
        ret=pe_write(outfile,code_buf,code_len,data_buf,data_len,rc,rd,nr,entry_off,ic_off,ic_idx,n_ic);
        break;
    }
    if(ret==0) fprintf(stdout,"ys: compiled → %s\n",outfile);
    return ret;
}
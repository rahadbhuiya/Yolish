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


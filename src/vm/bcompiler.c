

#include "bcompiler.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

/*  compiler state  */

#define MAX_LOCALS 256
#define MAX_LOOP_DEPTH 32
#define MAX_BREAKS_PER_LOOP 64

typedef struct {
    char name[64];
} LocalSlot;

typedef struct {
    int break_jumps[MAX_BREAKS_PER_LOOP];
    int break_count;
    int continue_jumps[MAX_BREAKS_PER_LOOP];
    int continue_count;
    int body_base_locals;
} LoopCtx;

typedef struct BCompiler {
    Chunk            *chunk;
    LocalSlot         locals[MAX_LOCALS];
    int               local_count;
    int               in_function;   /* 0 = top-level globals, 1 = function body locals */
    struct BCompiler *enclosing;
    int               had_error;
    LoopCtx           loop_stack[MAX_LOOP_DEPTH];
    int               loop_depth;
} BCompiler;

static BCompiler *CUR = NULL;

static int g_temp_counter = 0;

/*  low-level emitters  */

static void emit_byte(unsigned char b, int line){ chunk_write(CUR->chunk, b, line); }

static void emit_u16(int v, int line){
    emit_byte((unsigned char)((v>>8)&0xFF), line);
    emit_byte((unsigned char)(v&0xFF), line);
}

static int emit_const(Val v, int line){
    int idx = chunk_add_const(CUR->chunk, v);
    emit_byte(OP_CONST, line);
    emit_u16(idx, line);
    return idx;
}

static int emit_jump(unsigned char op, int line){
    emit_byte(op, line);
    int at = CUR->chunk->count;
    emit_u16(0, line); /* placeholder, patched later */
    return at;
}

static void patch_jump_here(int at){
    chunk_patch_jump(CUR->chunk, at, CUR->chunk->count);
}

static int resolve_local(const char *name);
static int add_local(const char *name);
static Val bc_str(const char *s,int len);

static void emit_declare(const char *name, int line){
   
    if(CUR->in_function){
        (void)add_local(name);
    } else {
        int idx=chunk_add_const(CUR->chunk, bc_str(name,(int)strlen(name)));
        emit_byte(OP_DEFINE_GLOBAL,line); emit_u16(idx,line);
    }
}
static void emit_load(const char *name, int line){
    int slot=CUR->in_function?resolve_local(name):-1;
    if(slot>=0){ emit_byte(OP_GET_LOCAL,line); emit_u16(slot,line); }
    else {
        int idx=chunk_add_const(CUR->chunk, bc_str(name,(int)strlen(name)));
        emit_byte(OP_GET_GLOBAL,line); emit_u16(idx,line);
    }
}
static void emit_store_and_pop(const char *name, int line){
    /* Value on top of stack -> write into the existing slot, then
       discard the peeked-back copy (SET_LOCAL/SET_GLOBAL don't pop). */
    int slot=CUR->in_function?resolve_local(name):-1;
    if(slot>=0){ emit_byte(OP_SET_LOCAL,line); emit_u16(slot,line); }
    else {
        int idx=chunk_add_const(CUR->chunk, bc_str(name,(int)strlen(name)));
        emit_byte(OP_SET_GLOBAL,line); emit_u16(idx,line);
    }
    emit_byte(OP_POP,line);
}

static void emit_pop_locals_to(int target, int line){
    if(!CUR->in_function) return;
    while(CUR->local_count>target){
        emit_byte(OP_POP,line);
        CUR->local_count--;
    }
}

static void emit_collapse_scope(int base, int line){
    if(!CUR->in_function) return;
    if(CUR->local_count<=base) return;
    emit_byte(OP_SET_LOCAL,line); emit_u16(base,line);
    int npops=CUR->local_count-base;
    for(int i=0;i<npops;i++) emit_byte(OP_POP,line);
    CUR->local_count=base;
}

#define MAX_CAPTURES 32
typedef struct { char names[MAX_CAPTURES][64]; int count; } NameSet;

static void nameset_add(NameSet *s, const char *name){
    if(!name || !name[0]) return;
    if(name[0]=='_' && name[1]==0) return; /* wildcard, never a real var */
    for(int i=0;i<s->count;i++) if(strcmp(s->names[i],name)==0) return;
    if(s->count<MAX_CAPTURES) snprintf(s->names[s->count++],64,"%s",name);
}

static void scan_free_idents(Node *n, NameSet *out){
    if(!n) return;
    if(n->kind==ND_IDENT) nameset_add(out, n->name);
    else if(n->kind==ND_CALL && !n->left) nameset_add(out, n->name); /* plain call's callee */
    scan_free_idents(n->left,out);
    scan_free_idents(n->right,out);
    scan_free_idents(n->cond,out);
    scan_free_idents(n->then,out);
    scan_free_idents(n->els,out);
    scan_free_idents(n->body,out);
    for(int i=0;i<16 && n->arg_data[i];i++) scan_free_idents(n->arg_data[i],out);
    if(n->args)  for(int i=0;i<n->argc;i++)  scan_free_idents(n->args[i],out);
    if(n->stmts) for(int i=0;i<n->stmtc;i++) scan_free_idents(n->stmts[i],out);
}

static Val bc_nil(void){
    Val r; r.type=YS_NIL; r.ival=0; r.fval=0; r.bval=0;
    r.sval=""; r.slen=0; r.fn_node=0; r.fn_env=0; r.cap_fd=-1; r.cap_perm=0;
    r.cap_path[0]=0; r.arr_data=0; r.arr_len=0; r.arr_cap=0;
    r.struct_name[0]=0; r.field_vals=0; r.field_names=0; r.field_count=0;
    return r;
}
static Val bc_int(int64_t v){ Val r=bc_nil(); r.type=YS_INT; r.ival=v; return r; }
static Val bc_float(double v){ Val r=bc_nil(); r.type=YS_FLOAT; r.fval=v; return r; }
__attribute__((unused))
static Val bc_bool(int v){ Val r=bc_nil(); r.type=YS_BOOL; r.bval=v; r.ival=v; return r; }
static Val bc_str(const char *s,int len){
    Val r=bc_nil(); r.type=YS_STR;
    char *buf=(char*)malloc((size_t)len+1);
    memcpy(buf,s,(size_t)len); buf[len]=0;
    r.sval=buf; r.slen=len;
    return r;
}

#define MAX_BC_IMPORTS 64
static char g_bc_imported[MAX_BC_IMPORTS][512];
static int  g_bc_nimported=0;
#define MAX_BC_IMPORT_DEPTH 32
static int  g_bc_import_depth=0;

static void bc_resolve_import(const char *raw, char *out, int sz){
    const char *base = g_src_dir[0] ? g_src_dir : ".";
    char tmp[1024];
    int blen=(int)strlen(base); if(blen>400) blen=400;
    int rlen=(int)strlen(raw);  if(rlen>500) rlen=500;
    int rel=(raw[0]=='.' && (raw[1]=='/'||raw[1]=='.'));
    if(rel){
        snprintf(tmp,sizeof(tmp),"%.*s/%.*s",blen,base,rlen,raw);
    } else {
        snprintf(tmp,sizeof(tmp),"%.*s/%.*s",blen,base,rlen,raw);
        FILE *f2=fopen(tmp,"r");
        if(f2) fclose(f2);
        else snprintf(tmp,sizeof(tmp),"%.*s",rlen,raw);
    }
    int tl=(int)strlen(tmp);
    if(tl>=sz) tl=sz-1;
    memcpy(out,tmp,(size_t)tl); out[tl]=0;
    int l=(int)strlen(out);
    if(l>1 && !(out[l-2]=='.'&&out[l-1]=='y') && l+2<sz){ out[l]='.'; out[l+1]='y'; out[l+2]=0; }
}
static int bc_import_cached(const char *p){
    for(int i=0;i<g_bc_nimported;i++) if(strcmp(g_bc_imported[i],p)==0) return 1;
    return 0;
}

/*  local variable table  */

static int resolve_local(const char *name){
    for(int i=CUR->local_count-1;i>=0;i--)
        if(strcmp(CUR->locals[i].name,name)==0) return i;
    return -1;
}
static int add_local(const char *name){
    if(CUR->local_count>=MAX_LOCALS){
        fprintf(stderr,"[ys vm] too many locals in one function (max %d)\n",MAX_LOCALS);
        CUR->had_error=1;
        return 0;
    }
    int slot=CUR->local_count++;
    snprintf(CUR->locals[slot].name,64,"%s",name);
    return slot;
}

/*  forward decls  */

static void compile_node(Node *n);
static void compile_stmt_list(Node **stmts, int count);
static void compile_tail(Node *n);

/*  builtin name table for OP_BUILTIN  */

/* call_builtin_public() is declared in yolish.h */

/*  expression / statement compilation  */

static void compile_binop(Node *n){
    compile_node(n->left);
    compile_node(n->right);
    int line=n->line;
    switch(n->op){
        case TK_PLUS:  emit_byte(OP_ADD,line); break;
        case TK_MINUS: emit_byte(OP_SUB,line); break;
        case TK_STAR:  emit_byte(OP_MUL,line); break;
        case TK_SLASH: emit_byte(OP_DIV,line); break;
        case TK_PERCENT: emit_byte(OP_MOD,line); break;
        case TK_EQEQ:  emit_byte(OP_EQ,line); break;
        case TK_NEQ:   emit_byte(OP_NEQ,line); break;
        case TK_LT:    emit_byte(OP_LT,line); break;
        case TK_GT:    emit_byte(OP_GT,line); break;
        case TK_LTE:   emit_byte(OP_LE,line); break;
        case TK_GTE:   emit_byte(OP_GE,line); break;
        case TK_AND:   emit_byte(OP_AND,line); break;
        case TK_OR:    emit_byte(OP_OR,line); break;
        case TK_AMP:   emit_byte(OP_BAND,line); break;
        case TK_PIPE:  emit_byte(OP_BOR,line); break;
        case TK_CARET: emit_byte(OP_BXOR,line); break;
        case TK_SHL:   emit_byte(OP_SHL,line); break;
        case TK_SHR:   emit_byte(OP_SHR,line); break;
        default:
            fprintf(stderr,"[ys vm] unsupported binary operator at line %d\n",line);
            CUR->had_error=1;
    }
}

static void compile_unop(Node *n){
    compile_node(n->left ? n->left : n->right);
    if(n->op==TK_MINUS) emit_byte(OP_NEG,n->line);
    else if(n->op==TK_BANG||n->op==TK_NOT) emit_byte(OP_NOT,n->line);
    else if(n->op==TK_TILDE) emit_byte(OP_BNOT,n->line);
    else { fprintf(stderr,"[ys vm] unsupported unary operator at line %d\n",n->line); CUR->had_error=1; }
}

static int try_build_qname(Node *n, char *out, int outsz){
    /* Shape 1: already-combined name from the parser. */
    if(strncmp(n->name,"y.",2)==0 || strncmp(n->name,"process.",8)==0
       || strncmp(n->name,"sys.",4)==0 || strncmp(n->name,"gc.",3)==0
       || strncmp(n->name,"cap.",4)==0
       || n->name[0]=='@'){
        snprintf(out,outsz,"%s",n->name);
        return 1;
    }
   
    if(n->left){
        char parts[8][64]; int pc=0;
        Node *chain[8]; int depth=0;
        Node *cur2=n->left;
        while(cur2 && depth<8){
            chain[depth++]=cur2;
            if(cur2->kind==ND_DOT) cur2=cur2->left;
            else break;
        }
        for(int ci=depth-1;ci>=0;ci--){ snprintf(parts[pc],64,"%s",chain[ci]->name); pc++; if(pc>=8) break; }
        if(pc<8) { snprintf(parts[pc],64,"%s",n->name); pc++; }
        out[0]=0; int len=0;
        for(int i=0;i<pc;i++){
            int l=(int)strlen(parts[i]);
            if(len+l+1>=outsz) return 0;
            if(len>0) out[len++]='.';
            memcpy(out+len,parts[i],(size_t)l); len+=l;
        }
        out[len]=0;
        if(strncmp(out,"y.",2)==0 || strncmp(out,"process.",8)==0
           || strncmp(out,"sys.",4)==0 || strncmp(out,"gc.",3)==0
           || strncmp(out,"cap.",4)==0)
            return 1;
        return 0; /* struct method call etc — not a builtin, unsupported in this VM subset */
    }
   
    static const char *bare_builtins[]={
        "print","println","input","input_int","input_float","len",
        "push","pop","sort","range","filter","map","reduce","each",
        "exit","assert","assert_eq","assert_neq","assert_true",
        "assert_false","assert_nil","or","default",NULL
    };
    for(int i=0;bare_builtins[i];i++)
        if(strcmp(n->name,bare_builtins[i])==0){ snprintf(out,outsz,"%s",n->name); return 1; }
    return 0;
}

static void compile_call(Node *n){
    char qname[256];
   
    int s = n->left ? 1 : 0;
    int real_argc = n->argc - s;
    if(real_argc<0) real_argc=0;
    if(try_build_qname(n,qname,sizeof(qname))){
        /* builtin / namespaced call: y.println(...), y.string.replace(...), gc.collect(), ... */
        if(strcmp(qname,"y.print")==0 || strcmp(qname,"print")==0){
            for(int i=0;i<real_argc;i++){ compile_node(n->args[s+i]); emit_byte(OP_PRINT,n->line); }
            emit_byte(OP_NIL,n->line); /* print returns nil in the AST interpreter too */
            return;
        }
        if(strcmp(qname,"y.println")==0 || strcmp(qname,"println")==0){
            for(int i=0;i<real_argc;i++){ compile_node(n->args[s+i]); emit_byte(OP_PRINTLN,n->line); }
            if(real_argc==0) emit_byte(OP_PRINTLN,n->line); /* bare println() → blank line */
            emit_byte(OP_NIL,n->line);
            return;
        }
        for(int i=0;i<real_argc;i++) compile_node(n->args[s+i]);
        int nameidx = chunk_add_const(CUR->chunk, bc_str(qname,(int)strlen(qname)));
        emit_byte(OP_BUILTIN,n->line);
        emit_u16(nameidx,n->line);
        emit_byte((unsigned char)real_argc,n->line);
        return;
    }
    if(n->left){
       
        compile_node(n->left);
        for(int i=0;i<real_argc;i++) compile_node(n->args[s+i]);
        int nameidx = chunk_add_const(CUR->chunk, bc_str(n->name,(int)strlen(n->name)));
        emit_byte(OP_CALL_METHOD,n->line);
        emit_u16(nameidx,n->line);
        emit_byte((unsigned char)real_argc,n->line);
        return;
    }
   
    Node fake_ident; memset(&fake_ident,0,sizeof(Node));
    fake_ident.kind=ND_IDENT;
    snprintf(fake_ident.name,64,"%s",n->name);
    compile_node(&fake_ident);
    for(int i=0;i<n->argc;i++) compile_node(n->args[i]);
    emit_byte(OP_CALL,n->line);
    emit_byte((unsigned char)n->argc,n->line);
}

static int g_bcompile_depth = 0;
static void compile_node_inner(Node *n);
static void compile_node(Node *n){
    if(!n) return;
    if(++g_bcompile_depth > 512){
        if(CUR) CUR->had_error = 1;
        g_bcompile_depth--;
        return;
    }
    compile_node_inner(n);
    g_bcompile_depth--;
}
static void compile_node_inner(Node *n){
    int line=n->line;
    switch(n->kind){
    case ND_INT:   emit_const(bc_int(n->ival),line); break;
    case ND_FLOAT: emit_const(bc_float(n->fval),line); break;
    case ND_BOOL:  emit_byte(n->ival?OP_TRUE:OP_FALSE,line); break;
    case ND_STR: {
       
        const char *s=n->sval?n->sval:"";
        int is_raw=(s[0]=='\x01');
        if(is_raw) s++;
        if(!is_raw){
            for(int i=0;s[i];i++){
                if(s[i]!='{') continue;
               
                int j=i+1, all_digits=1, len=0;
                while(s[j] && s[j]!='}'){
                    if(s[j]<'0'||s[j]>'9') all_digits=0;
                    j++; len++;
                }
                if(s[j] != '}') break;
                if(len==0 || !all_digits){
                    fprintf(stderr,"[ys vm] string interpolation not yet supported at line %d — falling back\n",line);
                    CUR->had_error=1;
                    break;
                }
                i=j; /* skip past this placeholder, keep scanning */
            }
        }
        emit_const(bc_str(s,(int)strlen(s)),line);
        break;
    }
    case ND_IDENT: {
        if(strcmp(n->name,"nil")==0 || strcmp(n->name,"null")==0){
            emit_byte(OP_NIL,line);
            break;
        }
        int slot=CUR->in_function?resolve_local(n->name):-1;
        if(slot>=0){ emit_byte(OP_GET_LOCAL,line); emit_u16(slot,line); }
        else {
            int idx=chunk_add_const(CUR->chunk, bc_str(n->name,(int)strlen(n->name)));
            emit_byte(OP_GET_GLOBAL,line); emit_u16(idx,line);
        }
        break;
    }
    case ND_BINOP: compile_binop(n); break;
    case ND_UNOP:  compile_unop(n); break;
    case ND_ASSIGN: {
        if(n->left && n->left->kind==ND_IDENT){
            compile_node(n->right);
            int slot=CUR->in_function?resolve_local(n->left->name):-1;
            if(slot>=0){ emit_byte(OP_SET_LOCAL,line); emit_u16(slot,line); }
            else {
                int idx=chunk_add_const(CUR->chunk, bc_str(n->left->name,(int)strlen(n->left->name)));
                emit_byte(OP_SET_GLOBAL,line); emit_u16(idx,line);
            }
        } else if(n->left && n->left->kind==ND_DOT){
           
            compile_node(n->left->left); /* push the struct (gets field_vals ptr) */
            compile_node(n->right);       /* push new value */
            int fidx = chunk_add_const(CUR->chunk,
                           bc_str(n->left->name,(int)strlen(n->left->name)));
            emit_byte(OP_SET_FIELD,line); emit_u16(fidx,line);
        } else if(n->left && n->left->kind==ND_INDEX){
            /* arr[i] = value — OP_INDEX_SET expects array, index, value
               on the stack (bottom to top), so push in that order. */
            compile_node(n->left->left);  /* array */
            compile_node(n->left->right); /* index */
            compile_node(n->right);       /* value */
            emit_byte(OP_INDEX_SET,line);
        } else {
            fprintf(stderr,"[ys vm] unsupported assignment target at line %d\n",line);
            CUR->had_error=1;
        }
        break;
    }
    case ND_INDEX_SET: {
       
        compile_node(n->left->left);  /* array */
        compile_node(n->left->right); /* index */
        compile_node(n->right);       /* value */
        emit_byte(OP_INDEX_SET,line);
        break;
    }
    case ND_LET: case ND_VAR: {
        if(n->right) compile_node(n->right);
        else emit_byte(OP_NIL,line);
        if(CUR->in_function){
           
            (void)add_local(n->name);
        } else {
            int idx=chunk_add_const(CUR->chunk, bc_str(n->name,(int)strlen(n->name)));
            emit_byte(OP_DEFINE_GLOBAL,line); emit_u16(idx,line);
        }
        break;
    }
    case ND_BLOCK:
        compile_stmt_list(n->stmts, n->stmtc);
        break;
    case ND_IF: {
        compile_node(n->cond);
        int else_jump=emit_jump(OP_JUMP_IF_FALSE,line);
        emit_byte(OP_POP,line); /* discard the (true) condition */
        compile_node(n->then);
        int end_jump=emit_jump(OP_JUMP,line);
        patch_jump_here(else_jump);
        emit_byte(OP_POP,line); /* discard the (false) condition */
        if(n->els) compile_node(n->els);
        patch_jump_here(end_jump);
        break;
    }
    case ND_WHILE: {
        if(CUR->loop_depth>=MAX_LOOP_DEPTH){
            fprintf(stderr,"[ys vm] loops nested too deeply (max %d) at line %d\n",MAX_LOOP_DEPTH,line);
            CUR->had_error=1;
            break;
        }
        LoopCtx *lc=&CUR->loop_stack[CUR->loop_depth++];
        lc->break_count=0;
        lc->continue_count=0;
        int loop_start=CUR->chunk->count;
        compile_node(n->cond);
        int exit_jump=emit_jump(OP_JUMP_IF_FALSE,line);
        emit_byte(OP_POP,line);
        lc->body_base_locals=CUR->in_function?CUR->local_count:0;
        compile_node(n->body);
        for(int i=0;i<lc->continue_count;i++)
            chunk_patch_jump(CUR->chunk, lc->continue_jumps[i], loop_start);
       
        emit_pop_locals_to(lc->body_base_locals,line);
        emit_byte(OP_LOOP,line);
        int back_at=CUR->chunk->count;
        emit_u16(0,line);
        chunk_patch_jump(CUR->chunk, back_at, loop_start);
        patch_jump_here(exit_jump);
        emit_byte(OP_POP,line);
        /* break targets land here — past the condition's cleanup POP,
           so the stack depth matches the loop's own natural exit. */
        int break_target=CUR->chunk->count;
        for(int i=0;i<lc->break_count;i++)
            chunk_patch_jump(CUR->chunk, lc->break_jumps[i], break_target);
        CUR->loop_depth--;
        break;
    }
    case ND_BREAK: {
        if(CUR->loop_depth<=0){
            fprintf(stderr,"[ys vm] 'break' used outside of a loop at line %d\n",line);
            CUR->had_error=1;
            break;
        }
        LoopCtx *lc=&CUR->loop_stack[CUR->loop_depth-1];
        if(lc->break_count>=MAX_BREAKS_PER_LOOP){
            fprintf(stderr,"[ys vm] too many break statements in one loop (max %d) at line %d\n",MAX_BREAKS_PER_LOOP,line);
            CUR->had_error=1;
            break;
        }
       
        emit_pop_locals_to(lc->body_base_locals,line);
        lc->break_jumps[lc->break_count++]=emit_jump(OP_JUMP,line);
        break;
    }
    case ND_CONTINUE: {
        if(CUR->loop_depth<=0){
            fprintf(stderr,"[ys vm] 'continue' used outside of a loop at line %d\n",line);
            CUR->had_error=1;
            break;
        }
        LoopCtx *lc=&CUR->loop_stack[CUR->loop_depth-1];
        if(lc->continue_count>=MAX_BREAKS_PER_LOOP){
            fprintf(stderr,"[ys vm] too many continue statements in one loop (max %d) at line %d\n",MAX_BREAKS_PER_LOOP,line);
            CUR->had_error=1;
            break;
        }
       
        emit_pop_locals_to(lc->body_base_locals,line);
        lc->continue_jumps[lc->continue_count++]=emit_jump(OP_JUMP,line);
        break;
    }
    case ND_FOR: {
       
        if(CUR->loop_depth>=MAX_LOOP_DEPTH){
            fprintf(stderr,"[ys vm] loops nested too deeply (max %d) at line %d\n",MAX_LOOP_DEPTH,line);
            CUR->had_error=1;
            break;
        }
        int tid=g_temp_counter++;
        char hivar[80], idxvar[80], arrvar[80];
        LoopCtx *lc=&CUR->loop_stack[CUR->loop_depth++];
        lc->break_count=0;
        lc->continue_count=0;
        int loop_base_locals=CUR->in_function?CUR->local_count:0;

        if(n->cond && n->cond->kind==ND_BINOP && n->cond->op==TK_DOTDOT){
            /* range form: for x in lo..hi */
            snprintf(hivar,sizeof(hivar),"$for_hi%d",tid);
            compile_node(n->cond->left);          /* lo */
            emit_declare(n->name,line);           /* loop var := lo, slot reserved */
            compile_node(n->cond->right);         /* hi */
            emit_declare(hivar,line);             /* hidden upper bound */

            int cond_check=CUR->chunk->count;
            emit_load(n->name,line);
            emit_load(hivar,line);
            emit_byte(OP_LT,line);
            int exit_jump=emit_jump(OP_JUMP_IF_FALSE,line);
            emit_byte(OP_POP,line);
            lc->body_base_locals=CUR->in_function?CUR->local_count:0;
            compile_node(n->body);
           
            emit_pop_locals_to(lc->body_base_locals,line);

            /* increment step starts here — this is continue's target */
            int increment=CUR->chunk->count;
            for(int i=0;i<lc->continue_count;i++)
                chunk_patch_jump(CUR->chunk, lc->continue_jumps[i], increment);
            emit_load(n->name,line);
            emit_const(bc_int(1),line);
            emit_byte(OP_ADD,line);
            emit_store_and_pop(n->name,line);
            emit_byte(OP_LOOP,line);
            int back_at=CUR->chunk->count; emit_u16(0,line);
            chunk_patch_jump(CUR->chunk, back_at, cond_check);

            patch_jump_here(exit_jump);
            emit_byte(OP_POP,line);
        } else {
           
            snprintf(arrvar,sizeof(arrvar),"$for_arr%d",tid);
            snprintf(idxvar,sizeof(idxvar),"$for_idx%d",tid);
            snprintf(hivar,sizeof(hivar),"$for_len%d",tid);

            compile_node(n->cond);
            emit_declare(arrvar,line);

            emit_const(bc_int(0),line);
            emit_declare(idxvar,line);

            emit_load(arrvar,line);
            { int nameidx=chunk_add_const(CUR->chunk, bc_str("len",3));
              emit_byte(OP_BUILTIN,line); emit_u16(nameidx,line); emit_byte(1,line); }
            emit_declare(hivar,line);

            emit_byte(OP_NIL,line);
            emit_declare(n->name,line); /* loop var slot reserved once, filled below */

            int cond_check=CUR->chunk->count;
            emit_load(idxvar,line);
            emit_load(hivar,line);
            emit_byte(OP_LT,line);
            int exit_jump=emit_jump(OP_JUMP_IF_FALSE,line);
            emit_byte(OP_POP,line);

            emit_load(arrvar,line);
            emit_load(idxvar,line);
            emit_byte(OP_INDEX_GET,line);
            emit_store_and_pop(n->name,line);

            lc->body_base_locals=CUR->in_function?CUR->local_count:0;
            compile_node(n->body);
            emit_pop_locals_to(lc->body_base_locals,line);

            /* increment step starts here — this is continue's target */
            int increment=CUR->chunk->count;
            for(int i=0;i<lc->continue_count;i++)
                chunk_patch_jump(CUR->chunk, lc->continue_jumps[i], increment);
            emit_load(idxvar,line);
            emit_const(bc_int(1),line);
            emit_byte(OP_ADD,line);
            emit_store_and_pop(idxvar,line);
            emit_byte(OP_LOOP,line);
            int back_at=CUR->chunk->count; emit_u16(0,line);
            chunk_patch_jump(CUR->chunk, back_at, cond_check);

            patch_jump_here(exit_jump);
            emit_byte(OP_POP,line);
        }

        int break_target=CUR->chunk->count;
        for(int i=0;i<lc->break_count;i++)
            chunk_patch_jump(CUR->chunk, lc->break_jumps[i], break_target);
       
        emit_pop_locals_to(loop_base_locals,line);
        CUR->loop_depth--;
        break;
    }
    case ND_MATCH: {
       
        int tid=g_temp_counter++;
        char subjvar[64]; snprintf(subjvar,sizeof(subjvar),"$match_subj%d",tid);
        int base_locals=CUR->in_function?CUR->local_count:0;

        compile_node(n->cond);
        emit_declare(subjvar,line);
        int subj_slot=CUR->in_function?resolve_local(subjvar):-1;

        int end_jumps[40]; int end_count=0;

        for(int i=0;i<n->argc;i++){
            Node *arm_node=n->arg_data[i];
            if(!arm_node || arm_node->kind!=ND_MATCH_ARM) continue;
            Node *pat=arm_node->left, *guard=arm_node->cond, *body=arm_node->right;
            if(!pat||!body) continue;

            int is_wildcard=(pat->kind==ND_IDENT && pat->name[0]=='_' && pat->name[1]==0);
            int is_binding =(pat->kind==ND_IDENT && !is_wildcard);

            /*  pattern test: leaves matched(bool) on top  */
            if(is_wildcard || is_binding){
                emit_byte(OP_TRUE,line);
            } else if(pat->kind==ND_BINOP && pat->op==TK_DOTDOT){
                emit_load(subjvar,line); compile_node(pat->left);  emit_byte(OP_GE,line);
                emit_load(subjvar,line); compile_node(pat->right); emit_byte(OP_LT,line);
                emit_byte(OP_AND,line);
            } else {
                emit_load(subjvar,line);
                compile_node(pat);
                emit_byte(OP_EQ,line);
            }

            int fail_jump=emit_jump(OP_JUMP_IF_FALSE,line);
            emit_byte(OP_POP,line); /* discard true matched-bool */

            /*  bind (if a named pattern)  */
            if(is_binding){
                if(CUR->in_function && subj_slot>=0)
                    snprintf(CUR->locals[subj_slot].name,64,"%s",pat->name);
                else if(!CUR->in_function){
                    emit_load(subjvar,line);
                    emit_declare(pat->name,line);
                }
            }

            /*  guard  */
            int guard_fail_jump=-1;
            if(guard){
                compile_node(guard);
                guard_fail_jump=emit_jump(OP_JUMP_IF_FALSE,line);
                emit_byte(OP_POP,line); /* discard true guard-bool */
            }

            /*  body: produces this arm's result  */
            compile_tail(body);
            emit_collapse_scope(base_locals,line); /* drop subjvar (+ any arm-local lets), keep the result */
            if(is_binding && CUR->in_function && subj_slot>=0)
                snprintf(CUR->locals[subj_slot].name,64,"%s",subjvar); /* restore — later arms still need to resolve subjvar by its real name */
           
            if(CUR->in_function) CUR->local_count=base_locals+1;
            if(end_count<40) end_jumps[end_count++]=emit_jump(OP_JUMP,line);

           
            int guard_fail_skip=-1;
            if(guard_fail_jump>=0){
                patch_jump_here(guard_fail_jump);
                emit_byte(OP_POP,line); /* discard false guard-bool */
                if(is_binding && CUR->in_function && subj_slot>=0)
                    snprintf(CUR->locals[subj_slot].name,64,"%s",subjvar);
                guard_fail_skip=emit_jump(OP_JUMP,line);
            }
            patch_jump_here(fail_jump);
            emit_byte(OP_POP,line); /* discard false matched-bool */
            if(guard_fail_skip>=0) patch_jump_here(guard_fail_skip);
        }

        /* no arm matched */
        emit_byte(OP_NIL,line);
        emit_collapse_scope(base_locals,line);

        int match_end=CUR->chunk->count;
        for(int i=0;i<end_count;i++) chunk_patch_jump(CUR->chunk, end_jumps[i], match_end);
        break;
    }
    case ND_TRY: {
       
        int base_locals=CUR->in_function?CUR->local_count:0;
       
        int has_catch_var = n->els && n->name[0] && CUR->in_function;
        int catch_var_slot = base_locals;

        emit_byte(OP_TRY_BEGIN,line);
        emit_byte((unsigned char)(has_catch_var?1:0),line);
        emit_u16(catch_var_slot,line);
        int offset_at=CUR->chunk->count;
        emit_u16(0,line); /* placeholder, patched below once the catch block's address is known */

        compile_tail(n->then);
        emit_collapse_scope(base_locals,line);
        emit_byte(OP_TRY_END,line);
        int end_jump=emit_jump(OP_JUMP,line);

        /* catch block */
        patch_jump_here(offset_at);
        if(has_catch_var) (void)add_local(n->name); /* names the slot OP_THROW already wrote the caught value into */
        if(n->els) compile_tail(n->els);
        else emit_byte(OP_NIL,line); /* no catch clause: exception is silently swallowed, result is nil — matches eval.c */
        emit_collapse_scope(base_locals,line);

        patch_jump_here(end_jump);
        break;
    }
    case ND_THROW: {
        if(n->right) compile_node(n->right);
        else emit_byte(OP_NIL,line);
        emit_byte(OP_THROW,line);
        break;
    }
    case ND_RETURN: {
        if(n->right) compile_node(n->right);
        else emit_byte(OP_NIL,line);
        emit_byte(OP_RETURN,line);
        break;
    }
    case ND_CALL: compile_call(n); break;
    case ND_ARRAY: {
        int cnt = n->stmtc>0 ? n->stmtc : n->argc;
        for(int i=0;i<cnt;i++) compile_node(n->stmtc>0?n->stmts[i]:n->args[i]);
        emit_byte(OP_ARRAY,line); emit_u16(cnt,line);
        break;
    }
    case ND_INDEX:
        compile_node(n->left);
        compile_node(n->right);
        emit_byte(OP_INDEX_GET,line);
        break;
    case ND_FN: {
       
        if(n->type[0]){
            fprintf(stderr,"[ys vm] annotated function '%s' (@%s) not yet supported at line %d\n",
                    n->name, n->type, line);
            CUR->had_error=1;
            break;
        }
       
        FnProto *proto=(FnProto*)calloc(1,sizeof(FnProto));
        chunk_init(&proto->chunk);
        snprintf(proto->name,64,"%s",n->name);
        proto->arity=n->argc;
        for(int i=0;i<n->argc && i<8;i++) snprintf(proto->param_names[i],64,"%s",n->field_names[i]);

        BCompiler fcomp; memset(&fcomp,0,sizeof(fcomp));
        fcomp.chunk=&proto->chunk; fcomp.in_function=1; fcomp.enclosing=CUR;
        BCompiler *saved=CUR; CUR=&fcomp;
        for(int i=0;i<n->argc && i<8;i++) (void)add_local(proto->param_names[i]);
       
        compile_tail(n->body);
        emit_byte(OP_RETURN,line);
        int err=fcomp.had_error;
        CUR=saved;
        if(err) CUR->had_error=1;

        Val fnval=bc_nil(); fnval.type=YS_FN; fnval.fn_node=(Node*)proto;
        int kidx=chunk_add_const(CUR->chunk, fnval);
        emit_byte(OP_CLOSURE,line); emit_u16(kidx,line);
        int nameidx=chunk_add_const(CUR->chunk, bc_str(n->name,(int)strlen(n->name)));
        emit_byte(OP_DEFINE_GLOBAL,line); emit_u16(nameidx,line);
        break;
    }

    case ND_FN_LIT: {
       
        NameSet fv; fv.count=0;
        scan_free_idents(n->body,&fv);
        for(int i=0;i<n->argc;i++){
            for(int j=0;j<fv.count;j++){
                if(strcmp(fv.names[j], n->field_names[i])==0){
                    for(int k=j;k<fv.count-1;k++) snprintf(fv.names[k],64,"%s",fv.names[k+1]);
                    fv.count--; j--;
                }
            }
        }
        int cap_name_idx[MAX_CAPTURES]; int ncap=0;
        for(int i=0;i<fv.count && ncap<MAX_CAPTURES;i++){
            if(CUR->in_function && resolve_local(fv.names[i])>=0){
                emit_load(fv.names[i],line);
                cap_name_idx[ncap++]=chunk_add_const(CUR->chunk, bc_str(fv.names[i],(int)strlen(fv.names[i])));
            }
        }
        Val protoval=bc_nil(); protoval.type=YS_FN; protoval.fn_node=n; /* fn_env stays 0 — set at runtime by OP_MAKE_CLOSURE */
        int proto_idx=chunk_add_const(CUR->chunk, protoval);
        emit_byte(OP_MAKE_CLOSURE,line);
        emit_u16(proto_idx,line);
        emit_byte((unsigned char)ncap,line);
        for(int i=0;i<ncap;i++) emit_u16(cap_name_idx[i],line);
        break;
    }

    case ND_IMPORT: {
       
        char resolved[512];
        bc_resolve_import(n->sval?n->sval:"", resolved, sizeof(resolved));
        if(bc_import_cached(resolved)) break;
        if(g_bc_import_depth>=MAX_BC_IMPORT_DEPTH){
           
            fprintf(stderr,"[ys vm] import nesting too deep (max %d, possible circular import) at line %d — falling back\n",MAX_BC_IMPORT_DEPTH,line);
            CUR->had_error=1;
            break;
        }
        if(g_bc_nimported<MAX_BC_IMPORTS) snprintf(g_bc_imported[g_bc_nimported++],512,"%s",resolved);

        FILE *impf=fopen(resolved,"r");
        if(!impf){
            fprintf(stderr,"[ys vm] cannot import '%s' at line %d — falling back\n",resolved,line);
            CUR->had_error=1;
            break;
        }
        fseek(impf,0,SEEK_END); long fsz=ftell(impf); fseek(impf,0,SEEK_SET);
        char *isrc=(char*)malloc((size_t)fsz+1);
        int isz=(int)fread(isrc,1,(size_t)fsz,impf);
        fclose(impf); isrc[isz]=0;

       
        char odir[512], ofile[512];
        snprintf(odir,512,"%s",g_src_dir); snprintf(ofile,512,"%s",g_src_file);
        { int last=-1, rl=(int)strlen(resolved);
          for(int i=0;i<rl;i++){ char ch=resolved[i]; if(ch=='/'||ch=='\\') last=i; }
          if(last>=0){ int cl=last>510?510:last; memcpy(g_src_dir,resolved,(size_t)cl); g_src_dir[cl]=0; }
          else g_src_dir[0]=0;
          snprintf(g_src_file,512,"%s",resolved);
        }

        g_bc_import_depth++;
        Lexer il; lex_init(&il,isrc,isz);
        Node *iprog=parse_program(&il);
        compile_stmt_list(iprog->stmts, iprog->stmtc);
        g_bc_import_depth--;

        snprintf(g_src_dir,512,"%s",odir); snprintf(g_src_file,512,"%s",ofile);
        free(isrc);
        break;
    }

    case ND_MODULE: {
       
        int pathidx = chunk_add_const(CUR->chunk, bc_str(n->sval?n->sval:"", (int)strlen(n->sval?n->sval:"")));
        int nameidx = chunk_add_const(CUR->chunk, bc_str(n->name,(int)strlen(n->name)));
        emit_byte(OP_LOAD_MODULE,line);
        emit_u16(pathidx,line);
        emit_u16(nameidx,line);
        emit_declare(n->name,line);
        break;
    }

    case ND_ENUM: {
       
        for(int i=0;i<n->stmtc;i++){
            Node *v=n->stmts[i];
            char qname[128];
            snprintf(qname,sizeof(qname),"%s.%s",n->name,v->name);
            Val ev=bc_int((int64_t)i);
            Val qs=bc_str(qname,(int)strlen(qname));
            ev.sval=qs.sval; ev.slen=qs.slen;
            emit_const(ev,line);
            emit_declare(qname,line);
        }
        char mbuf[160];
        snprintf(mbuf,sizeof(mbuf),"enum:%s",n->name);
        Val meta=bc_int((int64_t)n->stmtc);
        Val ms=bc_str(mbuf,(int)strlen(mbuf));
        meta.sval=ms.sval; meta.slen=ms.slen;
        emit_const(meta,line);
        emit_declare(n->name,line);
        break;
    }

   

    case ND_STRUCT: {
       
        Val namestr = bc_str(n->name,(int)strlen(n->name));
        int stridx = chunk_add_const(CUR->chunk, namestr);
        emit_byte(OP_CONST, line); emit_u16(stridx, line);
        int globidx = chunk_add_const(CUR->chunk, bc_str(n->name,(int)strlen(n->name)));
        emit_byte(OP_DEFINE_GLOBAL, line); emit_u16(globidx, line);
        break;
    }

    case ND_STRUCT_LIT: {
       
        int fcount = n->argc;
        if(fcount > 8) fcount = 8; /* language limit: 8 fields per struct */
        for(int i = 0; i < fcount; i++) compile_node(n->args[i]);
        /* Emit the struct name + field count */
        int nameidx = chunk_add_const(CUR->chunk, bc_str(n->name,(int)strlen(n->name)));
        emit_byte(OP_STRUCT_NEW, line);
        emit_u16(nameidx, line);
        emit_byte((unsigned char)fcount, line);
        /* Embed field name constant indices inline in the bytecode */
        for(int i = 0; i < fcount; i++){
            int fidx = chunk_add_const(CUR->chunk,
                           bc_str(n->field_names[i],(int)strlen(n->field_names[i])));
            emit_u16(fidx, line);
        }
        break;
    }

    case ND_DOT: {
       
        compile_node(n->left); /* push the struct */
        int fidx = chunk_add_const(CUR->chunk, bc_str(n->name,(int)strlen(n->name)));
        emit_byte(OP_GET_FIELD, line);
        emit_u16(fidx, line);
        break;
    }

    case ND_IMPL: {
       
        register_impl_methods_public(n);
        break;
    }

    default:
        fprintf(stderr,"[ys vm] unsupported construct (node kind %d) at line %d — falling back to AST interpreter for this run\n", (int)n->kind, line);
        CUR->had_error=1;
    }
}

static void compile_tail(Node *n){
    if(!n) return;
    int line=n->line;
    if(n->kind==ND_BLOCK){
        int c=n->stmtc;
        if(c==0){ emit_byte(OP_NIL,line); return; }
        if(c>1) compile_stmt_list(n->stmts, c-1);
        compile_tail(n->stmts[c-1]);
        return;
    }
    if(n->kind==ND_IF){
        compile_node(n->cond);
        int else_jump=emit_jump(OP_JUMP_IF_FALSE,line);
        emit_byte(OP_POP,line);
        compile_tail(n->then);
        int end_jump=emit_jump(OP_JUMP,line);
        patch_jump_here(else_jump);
        emit_byte(OP_POP,line);
        if(n->els) compile_tail(n->els);
        else emit_byte(OP_NIL,line);
        patch_jump_here(end_jump);
        return;
    }
    switch(n->kind){
        case ND_LET: case ND_VAR: case ND_WHILE: case ND_FOR:
        case ND_FN: case ND_STRUCT: case ND_IMPL: case ND_ENUM: case ND_IMPORT: case ND_MODULE:
        case ND_BREAK: case ND_CONTINUE:
            compile_node(n);
            emit_byte(OP_NIL,line);
            return;
        default:
            compile_node(n); /* already leaves a value */
            return;
    }
}

static void compile_stmt_list(Node **stmts, int count){
    for(int i=0;i<count;i++){
        compile_node(stmts[i]);
       
        switch(stmts[i]->kind){
            case ND_LET: case ND_VAR: case ND_IF: case ND_WHILE: case ND_FOR:
            case ND_RETURN: case ND_FN: case ND_BLOCK:
            case ND_STRUCT: case ND_IMPL: case ND_ENUM: case ND_IMPORT: case ND_MODULE:
            case ND_BREAK: case ND_CONTINUE: /* void-shaped — no value left on stack */
                break;
            default:
                emit_byte(OP_POP, stmts[i]->line);
        }
    }
}

int bcompile_program(Node *prog, Chunk *out_chunk){
    g_bcompile_depth = 0;
    chunk_init(out_chunk);
    g_temp_counter=0;
    g_bc_nimported=0;
    g_bc_import_depth=0;
    BCompiler top; memset(&top,0,sizeof(top));
    top.chunk=out_chunk; top.in_function=0; top.enclosing=NULL;
    CUR=&top;
    compile_stmt_list(prog->stmts, prog->stmtc);
    emit_byte(OP_CALL_MAIN_IF_EXISTS, 0);
    emit_byte(OP_HALT, 0);
    int ok = !top.had_error;
    CUR=NULL;
    return ok;
}
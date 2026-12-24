

#include "yolish.h"
#include "net_runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

/*  output buffer  */
#include "compiler_x64.c"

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
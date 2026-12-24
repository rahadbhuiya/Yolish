static int compile_net_db_call(Node *n, const char *fn, int is_y_db) {
    #define X_ALIGN16_ENTER() do{ \
        emit3(0x4c,0x8b,0xd4); /* mov r10,rsp */ \
        emit4(0x48,0x83,0xe4,0xf0); /* and rsp,-16 */ \
        emit4(0x48,0x83,0xec,0x10); /* sub rsp,16 */ \
        emit5(0x4c,0x89,0x54,0x24,0x08); /* mov [rsp+8],r10 */ \
    }while(0)
    #define X_ALIGN16_EXIT() do{ \
        emit5(0x4c,0x8b,0x54,0x24,0x08); /* mov r10,[rsp+8] */ \
        emit3(0x4c,0x89,0xd4); /* mov rsp,r10 */ \
    }while(0)
        if(is_y_db && strcmp(fn,"sqlite_open")==0){
            if(g_target!=TARGET_LINUX){ x_mov_rax_imm32(-1); return 1; }
            dynlink_need_library("libsqlite3.so.0");
            int open_got=dynlink_import("sqlite3_open");
            int close_got=dynlink_import("sqlite3_close");

            int base=n->left?1:0;
            Node *path_arg=(n->argc>base)?n->args[base]:NULL;
            int off;
            if(path_arg && path_arg->kind==ND_STR) off=data_add_str(path_arg->sval);
            else off=data_add_str("");

            X_ALIGN16_ENTER(); /* [rsp+0] is our ppDb scratch, [rsp+8]=saved rsp */
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,off); emit_i32(0); /* rdi=&path */
            emit4(0x48,0x8d,0x34,0x24); /* rsi=[rsp] i.e. lea rsi,[rsp] -- &scratch (ppDb) */
            x_call_got(open_got);
           
            emit4(0x48,0x8b,0x14,0x24); /* mov rdx,[rsp] */
            X_ALIGN16_EXIT();

            emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0  (rc) */
            int jm_ok=x_jz_rel32();

           
            emit4(0x48,0x83,0xfa,0x00); /* cmp rdx,0  (handle) */
            int jm_noclose=x_jz_rel32();
            emit3(0x48,0x89,0xd7); /* mov rdi,rdx */
            X_ALIGN16_ENTER();
            x_call_got(close_got);
            X_ALIGN16_EXIT();
            x_patch_here(jm_noclose);
            x_mov_rax_imm32(-1);
            int jm_done=x_jmp_rel32();

            x_patch_here(jm_ok);
            emit3(0x48,0x89,0xd0); /* mov rax,rdx -- return the handle */

            x_patch_here(jm_done);
            return 1;
        }
       
        if(is_y_db && strcmp(fn,"sqlite_exec")==0){
            if(g_target!=TARGET_LINUX){ x_mov_rax_imm32(-1); return 1; }
            dynlink_need_library("libsqlite3.so.0");
            int exec_got=dynlink_import("sqlite3_exec");

            int base=n->left?1:0;
            Node *handle_arg=(n->argc>base)?n->args[base]:NULL;
            Node *sql_arg=(n->argc>base+1)?n->args[base+1]:NULL;
            int off;
            if(sql_arg && sql_arg->kind==ND_STR) off=data_add_str(sql_arg->sval);
            else off=data_add_str("");

            if(handle_arg) compile_expr(handle_arg); else x_mov_rax_imm32(-1);
            emit3(0x4c,0x8b,0xc8);
            X_ALIGN16_ENTER();
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,off); emit_i32(0); /* rsi=&sql */
            x_mov_r64_imm32(2,0); /* rdx=callback=NULL */
            x_mov_r64_imm32(1,0); /* rcx=arg=NULL */
            x_mov_r8d_imm32(0);   /* r8=errmsg=NULL */
            emit3(0x4c,0x89,0xcf); /* mov rdi,r9 -- handle */
            x_call_got(exec_got);
            /* rax = rc */
            X_ALIGN16_EXIT();
            return 1;
        }
        /* y.db.sqlite_close(handle) */
        if(is_y_db && strcmp(fn,"sqlite_close")==0){
            if(g_target!=TARGET_LINUX){ x_mov_rax_imm32(0); return 1; }
            dynlink_need_library("libsqlite3.so.0");
            int close_got=dynlink_import("sqlite3_close");

            int base=n->left?1:0;
            Node *handle_arg=(n->argc>base)?n->args[base]:NULL;
            if(handle_arg) compile_expr(handle_arg); else x_mov_rax_imm32(0);
            emit3(0x4c,0x8b,0xc8); /* mov r9,rax -- stash handle across the align dance */
            X_ALIGN16_ENTER();
            emit3(0x4c,0x89,0xcf); /* mov rdi,r9 */
            x_call_got(close_got);
            X_ALIGN16_EXIT();
            return 1;
        }
       
        if(is_y_db && strcmp(fn,"sqlite_query_print")==0){
            if(g_target!=TARGET_LINUX){ x_mov_rax_imm32(-1); return 1; }
            dynlink_need_library("libsqlite3.so.0");
            int exec_got=dynlink_import("sqlite3_exec");

            int eq_off=data_add_str("=");
            int nl_off=data_add_str("\n");
            int null_off=data_add_str("NULL");

           
            int jm_over=x_jmp_rel32();

           
            int pch_label=code_len;
            x_push_rbp(); x_mov_rbp_rsp();
            emit4(0x48,0x83,0xff,0x00); /* cmp rdi,0 */
            int jm_haveptr=x_jnz_rel32();
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,null_off); emit_i32(0); /* rdi=&"NULL" */
            x_mov_r64_imm32(6,4); /* rsi=4 (strlen("NULL")) */
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_print_str"); }
            int jm_pchdone=x_jmp_rel32();
            x_patch_here(jm_haveptr);
            emit3(0x48,0x89,0xf8); /* mov rax,rdi -- save ptr */
            emit2(0x31,0xc9);      /* xor ecx,ecx -- len=0 */
            int strlen_top=code_len;
            x_cmp_byte_idx1_imm8(0,1,0); /* cmp byte [rax+rcx],0 */
            int jm_strlendone=x_jz_rel32();
            emit3(0x48,0xff,0xc1); /* inc rcx */
            { int p=x_jmp_rel32(); patch_i32(p,strlen_top-(p+4)); }
            x_patch_here(jm_strlendone);
            emit3(0x48,0x89,0xc7); /* mov rdi,rax -- ptr */
            emit3(0x48,0x89,0xce); /* mov rsi,rcx -- len */
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_print_str"); }
            x_patch_here(jm_pchdone);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();

           
            int callback_label=code_len;
            x_push_rbp(); x_mov_rbp_rsp();
            emit4(0x48,0x83,0xec,0x20); /* sub rsp,32: [rbp-8]=ncol [rbp-16]=colvals [rbp-24]=colnames [rbp-32]=i */
            x_mov_rbpN_r64(-16,2); /* [rbp-16]=rdx (colvals) */
            x_mov_rbpN_r64(-24,1); /* [rbp-24]=rcx (colnames) */
            emit2(0x89,0xf0);      /* mov eax,esi -- ncol, zero-extended into rax */
            x_mov_rbpN_r64(-8,0);  /* [rbp-8]=ncol */
            emit3(0x48,0xc7,0x45); emit1((uint8_t)-32); emit_i32(0); /* mov qword [rbp-32],0 -- i=0 */

            int loop_top=code_len;
            x_mov_r64_rbpN(0,-32); /* rax=i */
            emit3(0x48,0x3b,0x45); emit1((uint8_t)-8); /* cmp rax,[rbp-8] */
            int jm_loopend=x_jge_rel32();

            /* print colnames[i] */
            x_mov_r64_rbpN(0,-24); /* rax=colnames */
            x_mov_r64_rbpN(1,-32); /* rcx=i */
            x_mov_r64_idx8(0,0,1); /* rax=colnames[i] */
            emit3(0x48,0x89,0xc7); /* mov rdi,rax */
            { int p=x_call_unresolved(); patch_i32(p,pch_label-(p+4)); }

            /* print "=" */
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,eq_off); emit_i32(0);
            x_mov_r64_imm32(6,1);
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_print_str"); }

            /* print colvals[i] (helper handles NULL itself) */
            x_mov_r64_rbpN(0,-16); /* rax=colvals */
            x_mov_r64_rbpN(1,-32); /* rcx=i */
            x_mov_r64_idx8(0,0,1); /* rax=colvals[i] */
            emit3(0x48,0x89,0xc7); /* mov rdi,rax */
            { int p=x_call_unresolved(); patch_i32(p,pch_label-(p+4)); }

            /* print "\n" */
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,nl_off); emit_i32(0);
            x_mov_r64_imm32(6,1);
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_print_str"); }

            x_mov_r64_rbpN(0,-32); /* rax=i */
            emit3(0x48,0xff,0xc0); /* inc rax */
            x_mov_rbpN_r64(-32,0); /* [rbp-32]=i */
            { int p=x_jmp_rel32(); patch_i32(p,loop_top-(p+4)); }

            x_patch_here(jm_loopend);
            x_mov_rax_imm32(0);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();

            x_patch_here(jm_over);

           
            int base=n->left?1:0;
            Node *handle_arg=(n->argc>base)?n->args[base]:NULL;
            Node *sql_arg=(n->argc>base+1)?n->args[base+1]:NULL;
            int sqloff;
            if(sql_arg && sql_arg->kind==ND_STR) sqloff=data_add_str(sql_arg->sval);
            else sqloff=data_add_str("");

            if(handle_arg) compile_expr(handle_arg); else x_mov_rax_imm32(-1);
            emit3(0x4c,0x8b,0xc8); /* mov r9,rax -- stash handle across the align dance */
            X_ALIGN16_ENTER();
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,sqloff); emit_i32(0); /* rsi=&sql */
            x_lea_rdx_codeaddr(callback_label); /* rdx=&callback */
            x_mov_r64_imm32(1,0); /* rcx=userdata=NULL */
            x_mov_r8d_imm32(0);   /* r8=errmsg=NULL */
            emit3(0x4c,0x89,0xcf); /* mov rdi,r9 -- handle */
            x_call_got(exec_got);
            X_ALIGN16_EXIT();
            return 1;
        }
        #undef X_ALIGN16_ENTER
        #undef X_ALIGN16_EXIT
       
        #define X_ALIGN16_ENTER() do{ \
            emit3(0x4c,0x8b,0xd4); emit4(0x48,0x83,0xe4,0xf0); emit4(0x48,0x83,0xec,0x10); \
            emit5(0x4c,0x89,0x54,0x24,0x08); \
        }while(0)
        #define X_ALIGN16_EXIT() do{ \
            emit5(0x4c,0x8b,0x54,0x24,0x08); emit3(0x4c,0x89,0xd4); \
        }while(0)
        if(is_y_db && strcmp(fn,"pg_connect")==0){
            if(g_target!=TARGET_LINUX){ x_mov_rax_imm32(-1); return 1; }
            dynlink_need_library("libcrypto.so.3");
            int md5_got=dynlink_import("MD5");

            int base=n->left?1:0;
            Node *host_arg=(n->argc>base)?n->args[base]:NULL;
            Node *port_arg=(n->argc>base+1)?n->args[base+1]:NULL;
            Node *user_arg=(n->argc>base+2)?n->args[base+2]:NULL;
            Node *pass_arg=(n->argc>base+3)?n->args[base+3]:NULL;
            Node *db_arg=(n->argc>base+4)?n->args[base+4]:NULL;

            const char *host=(host_arg&&host_arg->kind==ND_STR)?host_arg->sval:"";
            const char *user=(user_arg&&user_arg->kind==ND_STR)?user_arg->sval:"";
            const char *pass=(pass_arg&&pass_arg->kind==ND_STR)?pass_arg->sval:"";
            const char *dbn =(db_arg&&db_arg->kind==ND_STR)?db_arg->sval:user;
            int hostlen=(int)strlen(host);

           
            unsigned char startup[600]; size_t sp=4;
            { uint32_t proto=0x00030000;
              startup[sp++]=(uint8_t)(proto>>24); startup[sp++]=(uint8_t)(proto>>16);
              startup[sp++]=(uint8_t)(proto>>8);  startup[sp++]=(uint8_t)proto; }
            { const char *keys[2]={"user","database"}; const char *vals[2]={user,dbn};
              for(int i=0;i<2;i++){
                  size_t kl=strlen(keys[i]), vl=strlen(vals[i]);
                  memcpy(startup+sp,keys[i],kl); sp+=kl; startup[sp++]=0;
                  memcpy(startup+sp,vals[i],vl); sp+=vl; startup[sp++]=0;
              } }
            startup[sp++]=0;
            { uint32_t slen=(uint32_t)sp;
              startup[0]=(uint8_t)(slen>>24); startup[1]=(uint8_t)(slen>>16);
              startup[2]=(uint8_t)(slen>>8);  startup[3]=(uint8_t)slen; }
            int startup_off=data_add_bytes(startup,(int)sp);
            int startup_len=(int)sp;

            unsigned char cleartext_msg[400]; size_t cp=5;
            { size_t passlen=strlen(pass);
              memcpy(cleartext_msg+cp,pass,passlen); cp+=passlen; cleartext_msg[cp++]=0; }
            cleartext_msg[0]='p';
            { uint32_t clen=(uint32_t)(cp-1);
              cleartext_msg[1]=(uint8_t)(clen>>24); cleartext_msg[2]=(uint8_t)(clen>>16);
              cleartext_msg[3]=(uint8_t)(clen>>8);  cleartext_msg[4]=(uint8_t)clen; }
            int cleartext_off=data_add_bytes(cleartext_msg,(int)cp);
            int cleartext_len=(int)cp;

            char innerbuf[600]; size_t ibp=0;
            { size_t passlen=strlen(pass), userlen=strlen(user);
              memcpy(innerbuf+ibp,pass,passlen); ibp+=passlen;
              memcpy(innerbuf+ibp,user,userlen); ibp+=userlen; }
            char innerhex[33]; ys_md5_hex(innerbuf,ibp,innerhex);

            unsigned char md5input[36];
            memcpy(md5input,innerhex,32);
            md5input[32]=0; md5input[33]=0; md5input[34]=0; md5input[35]=0;
            int md5input_off=data_add_bytes(md5input,36);

            unsigned char md5digest_zero[16]; memset(md5digest_zero,0,16);
            int md5digest_off=data_add_bytes(md5digest_zero,16);

            unsigned char md5pwmsg[41];
            md5pwmsg[0]='p';
            { uint32_t mlen=40;
              md5pwmsg[1]=(uint8_t)(mlen>>24); md5pwmsg[2]=(uint8_t)(mlen>>16);
              md5pwmsg[3]=(uint8_t)(mlen>>8);  md5pwmsg[4]=(uint8_t)mlen; }
            md5pwmsg[5]='m'; md5pwmsg[6]='d'; md5pwmsg[7]='5';
            for(int i=8;i<40;i++) md5pwmsg[i]=0;
            md5pwmsg[40]=0;
            int md5pwmsg_off=data_add_bytes(md5pwmsg,41);

            unsigned char hexdigits[16]={'0','1','2','3','4','5','6','7','8','9','a','b','c','d','e','f'};
            int hexdigits_off=data_add_bytes(hexdigits,16);

            unsigned char scratch_zero[512]; memset(scratch_zero,0,512);
            int scratch_off=data_add_bytes(scratch_zero,512);

            unsigned char slot_zero[8]={0,0,0,0,0,0,0,0};
            int fdslot_off=data_add_bytes(slot_zero,8);
            int lenslot_off=data_add_bytes(slot_zero,8);

            int host_off=data_add_bytes((const unsigned char*)host,hostlen);

           
            int jm_over=x_jmp_rel32();

            /* read_exact_helper(rdi=fd,rsi=buf,rdx=len) -> rax=0/-1 */
            int read_exact_label=code_len;
            emit1(0x53); emit2(0x41,0x54); emit2(0x41,0x55); /* push rbx,r12,r13 */
            emit3(0x48,0x89,0xfb); /* mov rbx,rdi */
            emit3(0x49,0x89,0xf4); /* mov r12,rsi */
            emit3(0x49,0x89,0xd5); /* mov r13,rdx */
            int re_loop=code_len;
            emit4(0x49,0x83,0xfd,0x00); /* cmp r13,0 */
            int jm_reok=x_jle_rel32();
            x_mov_rax_imm32(0); /* syscall# read */
            emit3(0x48,0x89,0xdf); emit3(0x4c,0x89,0xe6); emit3(0x4c,0x89,0xea); /* rdi=rbx,rsi=r12,rdx=r13 */
            emit2(0x0f,0x05); /* syscall */
            emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0 */
            int jm_refail=x_jle_rel32();
            emit3(0x49,0x01,0xc4); emit3(0x49,0x29,0xc5); /* add r12,rax; sub r13,rax */
            { int p=x_jmp_rel32(); patch_i32(p,re_loop-(p+4)); }
            x_patch_here(jm_reok);
            emit2(0x31,0xc0); /* xor eax,eax */
            int jm_redone=x_jmp_rel32();
            x_patch_here(jm_refail);
            x_mov_rax_imm32(-1);
            x_patch_here(jm_redone);
            emit2(0x41,0x5d); emit2(0x41,0x5c); emit1(0x5b); /* pop r13,r12,rbx */
            x_ret();

            /* be32_helper(rdi=ptr) -> eax = big-endian u32 at [ptr] */
            int be32_label=code_len;
            emit3(0x0f,0xb6,0x07); emit3(0xc1,0xe0,0x18);
            emit4(0x0f,0xb6,0x4f,0x01); emit3(0xc1,0xe1,0x10); emit2(0x09,0xc8);
            emit4(0x0f,0xb6,0x4f,0x02); emit3(0xc1,0xe1,0x08); emit2(0x09,0xc8);
            emit4(0x0f,0xb6,0x4f,0x03); emit2(0x09,0xc8);
            x_ret();

            /* hex_encode_helper(rdi=in16,rsi=out, writes 32 ASCII hex chars) */
            int hexenc_label=code_len;
            emit1(0x53); /* push rbx */
            emit3(0x48,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,hexdigits_off); emit_i32(0);
            emit2(0x31,0xc9); /* xor ecx,ecx */
            int he_loop=code_len;
            emit3(0x83,0xf9,0x10); /* cmp ecx,16 */
            int jm_hedone=x_jge_rel32();
            x_movzx_r32_idx1(0,7,1); /* movzx eax, byte[rdi+rcx] */
            emit2(0x89,0xc2); emit3(0xc1,0xea,0x04); /* mov edx,eax; shr edx,4 */
            emit3(0x83,0xe0,0x0f); /* and eax,0x0f */
            x_movzx_r32_idx1(2,3,2); /* movzx edx, byte[rbx+rdx] */
            emit2(0x88,0x16); /* mov [rsi],dl */
            x_movzx_r32_idx1(0,3,0); /* movzx eax, byte[rbx+rax] */
            emit3(0x88,0x46,0x01); /* mov [rsi+1],al */
            emit4(0x48,0x83,0xc6,0x02); emit3(0x48,0xff,0xc1); /* add rsi,2; inc rcx */
            { int p=x_jmp_rel32(); patch_i32(p,he_loop-(p+4)); }
            x_patch_here(jm_hedone);
            emit1(0x5b); x_ret();

            x_patch_here(jm_over);

            int fail_jumps[32]; int n_fail=0;

            /* connect */
            if(port_arg) compile_expr(port_arg); else x_mov_rax_imm32(5432);
            emit1(0x50); /* push rax (port) */
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,host_off); emit_i32(0);
            x_mov_rax_imm32(hostlen); emit3(0x48,0x89,0xc6);
            emit1(0x5a); /* pop rdx (port) */
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_connect"); }
            emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0 */
            fail_jumps[n_fail++]=x_jl_rel32();
            x_mov_data_from_r64(fdslot_off,0);

            /* send StartupMessage */
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,startup_off); emit_i32(0);
            x_mov_rax_imm32(startup_len); emit3(0x48,0x89,0xc6);
            x_mov_r64_from_data(2,fdslot_off);
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_send"); }

           
            int auth_loop=code_len;
            x_mov_r64_from_data(7,fdslot_off);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,scratch_off); emit_i32(0);
            x_mov_rax_imm32(5); emit3(0x48,0x89,0xc2);
            { int p=x_call_unresolved(); patch_i32(p,read_exact_label-(p+4)); }
            emit4(0x48,0x83,0xf8,0x00);
            fail_jumps[n_fail++]=x_jnz_rel32();

            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,scratch_off+1); emit_i32(0);
            { int p=x_call_unresolved(); patch_i32(p,be32_label-(p+4)); }
            emit4(0x48,0x83,0xe8,0x04); /* sub rax,4 -> payload len */
            x_mov_data_from_r64(lenslot_off,0);

            x_mov_r64_from_data(7,fdslot_off);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,scratch_off+5); emit_i32(0);
            x_mov_r64_from_data(2,lenslot_off);
            { int p=x_call_unresolved(); patch_i32(p,read_exact_label-(p+4)); }
            emit4(0x48,0x83,0xf8,0x00);
            fail_jumps[n_fail++]=x_jnz_rel32();

            emit3(0x0f,0xb6,0x05); add_reloc(RELOC_DATA,code_len,scratch_off); emit_i32(0); /* type byte */
            emit4(0x48,0x83,0xf8,0x45); /* cmp rax,'E' */
            fail_jumps[n_fail++]=x_jz_rel32();
            emit4(0x48,0x83,0xf8,0x52); /* cmp rax,'R' */
            int jm_isauth=x_jz_rel32();
            { int p=x_jmp_rel32(); patch_i32(p,auth_loop-(p+4)); } /* not R/E yet -- keep draining */

            x_patch_here(jm_isauth);
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,scratch_off+5); emit_i32(0);
            { int p=x_call_unresolved(); patch_i32(p,be32_label-(p+4)); } /* eax=auth_type */
            emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0 */
            int jm_authok=x_jz_rel32();
            emit4(0x48,0x83,0xf8,0x03); /* cmp rax,3 */
            int jm_cleartext=x_jz_rel32();
            emit4(0x48,0x83,0xf8,0x05); /* cmp rax,5 */
            int jm_md5=x_jz_rel32();
            fail_jumps[n_fail++]=x_jmp_rel32(); /* unsupported auth type (incl. SCRAM=10) */

            x_patch_here(jm_cleartext);
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,cleartext_off); emit_i32(0);
            x_mov_rax_imm32(cleartext_len); emit3(0x48,0x89,0xc6);
            x_mov_r64_from_data(2,fdslot_off);
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_send"); }
            { int p=x_jmp_rel32(); patch_i32(p,auth_loop-(p+4)); }

            x_patch_here(jm_md5);
            /* copy the 4-byte salt (scratch+9) into md5input+32 */
            emit2(0x8b,0x05); add_reloc(RELOC_DATA,code_len,scratch_off+9); emit_i32(0); /* mov eax,[rip+salt] */
            emit2(0x89,0x05); add_reloc(RELOC_DATA,code_len,md5input_off+32); emit_i32(0); /* mov [rip+md5input+32],eax */
            X_ALIGN16_ENTER();
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,md5input_off); emit_i32(0);
            x_mov_rax_imm32(36); emit3(0x48,0x89,0xc6);
            emit3(0x48,0x8d,0x15); add_reloc(RELOC_DATA,code_len,md5digest_off); emit_i32(0);
            x_call_got(md5_got);
            X_ALIGN16_EXIT();
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,md5digest_off); emit_i32(0);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,md5pwmsg_off+8); emit_i32(0);
            { int p=x_call_unresolved(); patch_i32(p,hexenc_label-(p+4)); }
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,md5pwmsg_off); emit_i32(0);
            x_mov_rax_imm32(41); emit3(0x48,0x89,0xc6);
            x_mov_r64_from_data(2,fdslot_off);
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_send"); }
            { int p=x_jmp_rel32(); patch_i32(p,auth_loop-(p+4)); }

           
            x_patch_here(jm_authok);
            int ready_loop=code_len;
            x_mov_r64_from_data(7,fdslot_off);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,scratch_off); emit_i32(0);
            x_mov_rax_imm32(5); emit3(0x48,0x89,0xc2);
            { int p=x_call_unresolved(); patch_i32(p,read_exact_label-(p+4)); }
            emit4(0x48,0x83,0xf8,0x00);
            fail_jumps[n_fail++]=x_jnz_rel32();

            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,scratch_off+1); emit_i32(0);
            { int p=x_call_unresolved(); patch_i32(p,be32_label-(p+4)); }
            emit4(0x48,0x83,0xe8,0x04);
            x_mov_data_from_r64(lenslot_off,0);

            x_mov_r64_from_data(7,fdslot_off);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,scratch_off+5); emit_i32(0);
            x_mov_r64_from_data(2,lenslot_off);
            { int p=x_call_unresolved(); patch_i32(p,read_exact_label-(p+4)); }
            emit4(0x48,0x83,0xf8,0x00);
            fail_jumps[n_fail++]=x_jnz_rel32();

            emit3(0x0f,0xb6,0x05); add_reloc(RELOC_DATA,code_len,scratch_off); emit_i32(0);
            emit4(0x48,0x83,0xf8,0x5a); /* cmp rax,'Z' */
            int jm_ready=x_jz_rel32();
            emit4(0x48,0x83,0xf8,0x45); /* cmp rax,'E' */
            fail_jumps[n_fail++]=x_jz_rel32();
            { int p=x_jmp_rel32(); patch_i32(p,ready_loop-(p+4)); }

            x_patch_here(jm_ready);
            x_mov_r64_from_data(0,fdslot_off);
            int jm_done=x_jmp_rel32();

            for(int i=0;i<n_fail;i++) x_patch_here(fail_jumps[i]);
            x_mov_rax_imm32(-1);
            x_patch_here(jm_done);
            return 1;
        }
       
        if(is_y_db && strcmp(fn,"pg_exec")==0){
            if(g_target!=TARGET_LINUX){ x_mov_rax_imm32(-1); return 1; }
            int base=n->left?1:0;
            Node *handle_arg=(n->argc>base)?n->args[base]:NULL;
            Node *sql_arg=(n->argc>base+1)?n->args[base+1]:NULL;
            const char *sql=(sql_arg&&sql_arg->kind==ND_STR)?sql_arg->sval:"";
            size_t sqllen=strlen(sql);

            unsigned char qmsg[2048]; size_t qp=5;
            memcpy(qmsg+qp,sql,sqllen); qp+=sqllen; qmsg[qp++]=0;
            qmsg[0]='Q';
            { uint32_t qlen=(uint32_t)(qp-1);
              qmsg[1]=(uint8_t)(qlen>>24); qmsg[2]=(uint8_t)(qlen>>16);
              qmsg[3]=(uint8_t)(qlen>>8);  qmsg[4]=(uint8_t)qlen; }
            int qmsg_off=data_add_bytes(qmsg,(int)qp);
            int qmsg_len=(int)qp;

            unsigned char scratch_zero[512]; memset(scratch_zero,0,512);
            int scratch_off=data_add_bytes(scratch_zero,512);
            unsigned char slot_zero[8]={0,0,0,0,0,0,0,0};
            int fdslot_off=data_add_bytes(slot_zero,8);
            int lenslot_off=data_add_bytes(slot_zero,8);

            int jm_over=x_jmp_rel32();
            int read_exact_label=code_len;
            emit1(0x53); emit2(0x41,0x54); emit2(0x41,0x55);
            emit3(0x48,0x89,0xfb); emit3(0x49,0x89,0xf4); emit3(0x49,0x89,0xd5);
            int re_loop=code_len;
            emit4(0x49,0x83,0xfd,0x00);
            int jm_reok=x_jle_rel32();
            x_mov_rax_imm32(0);
            emit3(0x48,0x89,0xdf); emit3(0x4c,0x89,0xe6); emit3(0x4c,0x89,0xea);
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int jm_refail=x_jle_rel32();
            emit3(0x49,0x01,0xc4); emit3(0x49,0x29,0xc5);
            { int p=x_jmp_rel32(); patch_i32(p,re_loop-(p+4)); }
            x_patch_here(jm_reok);
            emit2(0x31,0xc0);
            int jm_redone=x_jmp_rel32();
            x_patch_here(jm_refail);
            x_mov_rax_imm32(-1);
            x_patch_here(jm_redone);
            emit2(0x41,0x5d); emit2(0x41,0x5c); emit1(0x5b);
            x_ret();

            int be32_label=code_len;
            emit3(0x0f,0xb6,0x07); emit3(0xc1,0xe0,0x18);
            emit4(0x0f,0xb6,0x4f,0x01); emit3(0xc1,0xe1,0x10); emit2(0x09,0xc8);
            emit4(0x0f,0xb6,0x4f,0x02); emit3(0xc1,0xe1,0x08); emit2(0x09,0xc8);
            emit4(0x0f,0xb6,0x4f,0x03); emit2(0x09,0xc8);
            x_ret();

            x_patch_here(jm_over);

            if(handle_arg) compile_expr(handle_arg); else x_mov_rax_imm32(-1);
            x_mov_data_from_r64(fdslot_off,0);

            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,qmsg_off); emit_i32(0);
            x_mov_rax_imm32(qmsg_len); emit3(0x48,0x89,0xc6);
            x_mov_r64_from_data(2,fdslot_off);
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_send"); }

            int fail_jumps[16]; int n_fail=0;
            int drain_loop=code_len;
            x_mov_r64_from_data(7,fdslot_off);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,scratch_off); emit_i32(0);
            x_mov_rax_imm32(5); emit3(0x48,0x89,0xc2);
            { int p=x_call_unresolved(); patch_i32(p,read_exact_label-(p+4)); }
            emit4(0x48,0x83,0xf8,0x00);
            fail_jumps[n_fail++]=x_jnz_rel32();

            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,scratch_off+1); emit_i32(0);
            { int p=x_call_unresolved(); patch_i32(p,be32_label-(p+4)); }
            emit4(0x48,0x83,0xe8,0x04);
            x_mov_data_from_r64(lenslot_off,0);

            x_mov_r64_from_data(7,fdslot_off);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,scratch_off+5); emit_i32(0);
            x_mov_r64_from_data(2,lenslot_off);
            { int p=x_call_unresolved(); patch_i32(p,read_exact_label-(p+4)); }
            emit4(0x48,0x83,0xf8,0x00);
            fail_jumps[n_fail++]=x_jnz_rel32();

            emit3(0x0f,0xb6,0x05); add_reloc(RELOC_DATA,code_len,scratch_off); emit_i32(0);
            emit4(0x48,0x83,0xf8,0x5a); /* cmp rax,'Z' */
            int jm_success=x_jz_rel32();
            emit4(0x48,0x83,0xf8,0x45); /* cmp rax,'E' */
            fail_jumps[n_fail++]=x_jz_rel32();
            { int p=x_jmp_rel32(); patch_i32(p,drain_loop-(p+4)); }

            x_patch_here(jm_success);
            x_mov_rax_imm32(0);
            int jm_done=x_jmp_rel32();

            for(int i=0;i<n_fail;i++) x_patch_here(fail_jumps[i]);
            x_mov_rax_imm32(-1);
            x_patch_here(jm_done);
            return 1;
        }
       
        if(is_y_db && strcmp(fn,"pg_query_print")==0){
            if(g_target!=TARGET_LINUX){ x_mov_rax_imm32(-1); return 1; }

            int base=n->left?1:0;
            Node *handle_arg=(n->argc>base)?n->args[base]:NULL;
            Node *sql_arg=(n->argc>base+1)?n->args[base+1]:NULL;
            const char *sql=(sql_arg&&sql_arg->kind==ND_STR)?sql_arg->sval:"";
            size_t sqllen=strlen(sql);

            unsigned char qmsg[2048]; size_t qp=5;
            memcpy(qmsg+qp,sql,sqllen); qp+=sqllen; qmsg[qp++]=0;
            qmsg[0]='Q';
            { uint32_t qlen=(uint32_t)(qp-1);
              qmsg[1]=(uint8_t)(qlen>>24); qmsg[2]=(uint8_t)(qlen>>16);
              qmsg[3]=(uint8_t)(qlen>>8);  qmsg[4]=(uint8_t)qlen; }
            int qmsg_off=data_add_bytes(qmsg,(int)qp);
            int qmsg_len=(int)qp;

            unsigned char eq_zero[1]={'='}; int eq_off=data_add_bytes(eq_zero,1);
            unsigned char nl_zero[1]={'\n'}; int nl_off=data_add_bytes(nl_zero,1);
            unsigned char null_str[4]={'N','U','L','L'}; int null_off=data_add_bytes(null_str,4);

            unsigned char hdr_zero[16]; memset(hdr_zero,0,16);
            int hdr_off=data_add_bytes(hdr_zero,16);
            unsigned char big_zero[2048]; memset(big_zero,0,2048);
            int rowdesc_off=data_add_bytes(big_zero,2048);
            int datarow_off=data_add_bytes(big_zero,2048);
            unsigned char slot_zero[8]={0,0,0,0,0,0,0,0};
            int fdslot_off=data_add_bytes(slot_zero,8);
            int lenslot_off=data_add_bytes(slot_zero,8);
            int rdcursor_off=data_add_bytes(slot_zero,8);
            int drcursor_off=data_add_bytes(slot_zero,8);
            int ncols_off=data_add_bytes(slot_zero,8);
            int coli_off=data_add_bytes(slot_zero,8);
            int flenslot_off=data_add_bytes(slot_zero,8);

            int jm_over=x_jmp_rel32();

            /* read_exact_helper(rdi=fd,rsi=buf,rdx=len) -> rax=0/-1 */
            int read_exact_label=code_len;
            emit1(0x53); emit2(0x41,0x54); emit2(0x41,0x55);
            emit3(0x48,0x89,0xfb); emit3(0x49,0x89,0xf4); emit3(0x49,0x89,0xd5);
            int re_loop=code_len;
            emit4(0x49,0x83,0xfd,0x00);
            int jm_reok=x_jle_rel32();
            x_mov_rax_imm32(0);
            emit3(0x48,0x89,0xdf); emit3(0x4c,0x89,0xe6); emit3(0x4c,0x89,0xea);
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int jm_refail=x_jle_rel32();
            emit3(0x49,0x01,0xc4); emit3(0x49,0x29,0xc5);
            { int p=x_jmp_rel32(); patch_i32(p,re_loop-(p+4)); }
            x_patch_here(jm_reok);
            emit2(0x31,0xc0);
            int jm_redone=x_jmp_rel32();
            x_patch_here(jm_refail);
            x_mov_rax_imm32(-1);
            x_patch_here(jm_redone);
            emit2(0x41,0x5d); emit2(0x41,0x5c); emit1(0x5b);
            x_ret();

            /* be32_helper(rdi=ptr) -> eax */
            int be32_label=code_len;
            emit3(0x0f,0xb6,0x07); emit3(0xc1,0xe0,0x18);
            emit4(0x0f,0xb6,0x4f,0x01); emit3(0xc1,0xe1,0x10); emit2(0x09,0xc8);
            emit4(0x0f,0xb6,0x4f,0x02); emit3(0xc1,0xe1,0x08); emit2(0x09,0xc8);
            emit4(0x0f,0xb6,0x4f,0x03); emit2(0x09,0xc8);
            x_ret();

           
            int pcstr_label=code_len;
            x_push_rbp(); x_mov_rbp_rsp();
            emit4(0x48,0x83,0xec,0x10); /* sub rsp,16 -- [rbp-8] holds the length across the call below */
            emit3(0x48,0x89,0xf8); /* mov rax,rdi */
            emit2(0x31,0xc9); /* xor ecx,ecx */
            int strlen_top=code_len;
            x_cmp_byte_idx1_imm8(0,1,0); /* cmp byte[rax+rcx],0 */
            int jm_strlendone=x_jz_rel32();
            emit3(0x48,0xff,0xc1); /* inc rcx */
            { int p=x_jmp_rel32(); patch_i32(p,strlen_top-(p+4)); }
            x_patch_here(jm_strlendone);
            emit4(0x48,0x89,0x4d,0xf8); /* mov [rbp-8],rcx -- save length; rcx is caller-saved and __ys_print_str is a real call, not guaranteed to leave it alone */
            emit3(0x48,0x89,0xc7); /* mov rdi,rax */
            emit3(0x48,0x89,0xce); /* mov rsi,rcx */
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_print_str"); }
            emit4(0x48,0x8b,0x45,0xf8); /* mov rax,[rbp-8] -- return the saved length */
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();

            x_patch_here(jm_over);

            if(handle_arg) compile_expr(handle_arg); else x_mov_rax_imm32(-1);
            x_mov_data_from_r64(fdslot_off,0);

            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,qmsg_off); emit_i32(0);
            x_mov_rax_imm32(qmsg_len); emit3(0x48,0x89,0xc6);
            x_mov_r64_from_data(2,fdslot_off);
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_send"); }

            int fail_jumps[16]; int n_fail=0;

           
            int drain_loop=code_len;
            x_mov_r64_from_data(7,fdslot_off);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,hdr_off); emit_i32(0);
            x_mov_rax_imm32(5); emit3(0x48,0x89,0xc2);
            { int p=x_call_unresolved(); patch_i32(p,read_exact_label-(p+4)); }
            emit4(0x48,0x83,0xf8,0x00);
            fail_jumps[n_fail++]=x_jnz_rel32();

            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,hdr_off+1); emit_i32(0);
            { int p=x_call_unresolved(); patch_i32(p,be32_label-(p+4)); }
            emit4(0x48,0x83,0xe8,0x04); /* payload len */
            x_mov_data_from_r64(lenslot_off,0);

            /* dispatch on type byte (hdr[0]) */
            emit3(0x0f,0xb6,0x05); add_reloc(RELOC_DATA,code_len,hdr_off); emit_i32(0);
            emit4(0x48,0x83,0xf8,0x54); /* cmp rax,'T' */
            int jm_isT=x_jz_rel32();
            emit4(0x48,0x83,0xf8,0x44); /* cmp rax,'D' */
            int jm_isD=x_jz_rel32();
            emit4(0x48,0x83,0xf8,0x5a); /* cmp rax,'Z' */
            int jm_isZ=x_jz_rel32();
            emit4(0x48,0x83,0xf8,0x45); /* cmp rax,'E' */
            int jm_isE=x_jz_rel32();
           
            x_mov_r64_from_data(7,fdslot_off);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,datarow_off); emit_i32(0);
            x_mov_r64_from_data(2,lenslot_off);
            { int p=x_call_unresolved(); patch_i32(p,read_exact_label-(p+4)); }
            emit4(0x48,0x83,0xf8,0x00);
            fail_jumps[n_fail++]=x_jnz_rel32();
            { int p=x_jmp_rel32(); patch_i32(p,drain_loop-(p+4)); }

           
            x_patch_here(jm_isT);
            x_mov_r64_from_data(7,fdslot_off);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,rowdesc_off); emit_i32(0);
            x_mov_r64_from_data(2,lenslot_off);
            { int p=x_call_unresolved(); patch_i32(p,read_exact_label-(p+4)); }
            emit4(0x48,0x83,0xf8,0x00);
            fail_jumps[n_fail++]=x_jnz_rel32();
            { int p=x_jmp_rel32(); patch_i32(p,drain_loop-(p+4)); }

           
            x_patch_here(jm_isD);
            x_mov_r64_from_data(7,fdslot_off);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,datarow_off); emit_i32(0);
            x_mov_r64_from_data(2,lenslot_off);
            { int p=x_call_unresolved(); patch_i32(p,read_exact_label-(p+4)); }
            emit4(0x48,0x83,0xf8,0x00);
            fail_jumps[n_fail++]=x_jnz_rel32();

           
            emit3(0x0f,0xb6,0x05); add_reloc(RELOC_DATA,code_len,datarow_off); emit_i32(0); /* movzx eax, byte[datarow+0] */
            emit3(0xc1,0xe0,0x08); /* shl eax,8 */
            emit3(0x0f,0xb6,0x0d); add_reloc(RELOC_DATA,code_len,datarow_off+1); emit_i32(0); /* movzx ecx, byte[datarow+1] */
            emit2(0x09,0xc8); /* or eax,ecx */
            x_mov_data_from_r64(ncols_off,0);

            /* cursors: rowdesc starts at +2 (skip its own fieldcount),
               datarow starts at +2 too */
            emit3(0x48,0x8d,0x05); add_reloc(RELOC_DATA,code_len,rowdesc_off+2); emit_i32(0);
            x_mov_data_from_r64(rdcursor_off,0);
            emit3(0x48,0x8d,0x05); add_reloc(RELOC_DATA,code_len,datarow_off+2); emit_i32(0);
            x_mov_data_from_r64(drcursor_off,0);
            x_mov_rax_imm32(0);
            x_mov_data_from_r64(coli_off,0);

            int col_loop=code_len;
            x_mov_r64_from_data(0,coli_off);
            emit3(0x48,0x3b,0x05); add_reloc(RELOC_DATA,code_len,ncols_off); emit_i32(0); /* cmp rax,[rip+ncols] */
            int jm_rowdone=x_jge_rel32();

            /* print column name: print_and_len_helper(rowdesc_cursor) -> rax=namelen */
            x_mov_r64_from_data(7,rdcursor_off);
            { int p=x_call_unresolved(); patch_i32(p,pcstr_label-(p+4)); }
            /* advance rowdesc cursor past name+NUL(1)+metadata(18) */
            x_mov_r64_from_data(1,rdcursor_off); /* rcx=old cursor */
            emit3(0x48,0x01,0xc1); /* add rcx,rax (namelen) */
            emit4(0x48,0x83,0xc1,0x13); /* add rcx,19 (NUL+18 metadata bytes) */
            x_mov_data_from_r64(rdcursor_off,1);

            /* print "=" */
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,eq_off); emit_i32(0);
            x_mov_rax_imm32(1); emit3(0x48,0x89,0xc6);
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_print_str"); }

            /* value: be32 length at datarow cursor */
            x_mov_r64_from_data(7,drcursor_off);
            { int p=x_call_unresolved(); patch_i32(p,be32_label-(p+4)); }
            /* advance cursor past the 4-byte length field */
            x_mov_r64_from_data(1,drcursor_off);
            emit4(0x48,0x83,0xc1,0x04); /* add rcx,4 */
            x_mov_data_from_r64(drcursor_off,1);

            emit3(0x83,0xf8,0xff); /* cmp eax,-1 (NULL marker) -- 32-bit compare: be32_helper's result is zero-extended into rax, so it must be compared as eax (0xffffffff), not sign-extended rax */
            int jm_isnull=x_jz_rel32();
            /* non-NULL: print flen bytes at cursor, then advance cursor by flen */
            x_mov_data_from_r64(flenslot_off,0); /* save flen -- rcx (or any register) isn't guaranteed to survive the __ys_print_str call below */
            emit3(0x48,0x89,0xc1); /* mov rcx,rax -- flen */
            x_mov_r64_from_data(7,drcursor_off); /* rdi=cursor */
            emit3(0x48,0x89,0xce); /* mov rsi,rcx */
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_print_str"); }
            x_mov_r64_from_data(0,drcursor_off);
            x_mov_r64_from_data(1,flenslot_off); /* reload flen fresh, don't trust rcx across the call */
            emit3(0x48,0x01,0xc8); /* add rax,rcx */
            x_mov_data_from_r64(drcursor_off,0);
            int jm_valdone=x_jmp_rel32();

            x_patch_here(jm_isnull);
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,null_off); emit_i32(0);
            x_mov_rax_imm32(4); emit3(0x48,0x89,0xc6);
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_print_str"); }

            x_patch_here(jm_valdone);
            /* print newline */
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,nl_off); emit_i32(0);
            x_mov_rax_imm32(1); emit3(0x48,0x89,0xc6);
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_print_str"); }

            x_mov_r64_from_data(0,coli_off);
            emit3(0x48,0xff,0xc0); /* inc rax */
            x_mov_data_from_r64(coli_off,0);
            { int p=x_jmp_rel32(); patch_i32(p,col_loop-(p+4)); }

            x_patch_here(jm_rowdone);
            { int p=x_jmp_rel32(); patch_i32(p,drain_loop-(p+4)); }

           
            x_patch_here(jm_isE);
            x_mov_r64_from_data(7,fdslot_off);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,datarow_off); emit_i32(0);
            x_mov_r64_from_data(2,lenslot_off);
            { int p=x_call_unresolved(); patch_i32(p,read_exact_label-(p+4)); }
            fail_jumps[n_fail++]=x_jmp_rel32(); /* unconditional -- any ErrorResponse is a hard failure */

           
            x_patch_here(jm_isZ);
            x_mov_r64_from_data(7,fdslot_off);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,datarow_off); emit_i32(0);
            x_mov_r64_from_data(2,lenslot_off);
            { int p=x_call_unresolved(); patch_i32(p,read_exact_label-(p+4)); }
            emit4(0x48,0x83,0xf8,0x00);
            fail_jumps[n_fail++]=x_jnz_rel32();
            x_mov_rax_imm32(0);
            int jm_done=x_jmp_rel32();

            for(int i=0;i<n_fail;i++) x_patch_here(fail_jumps[i]);
            x_mov_rax_imm32(-1);
            x_patch_here(jm_done);
            return 1;
        }
        #undef X_ALIGN16_ENTER
        #undef X_ALIGN16_EXIT
       
    (void)n; (void)fn; (void)is_y_db;
    return 0;
}

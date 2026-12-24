static int compile_net_tls_http_call(Node *n, const char *fn, int is_y_net, int is_y_http) {
        if(is_y_net && strcmp(fn,"dynlink_test")==0){
            int puts_got = dynlink_import("puts");
            int exit_got = dynlink_import("exit");
            int msg_off = data_add_str("hello from dynamically-linked Yolish!");

            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,msg_off); emit_i32(0); /* rdi=&msg */
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,puts_got); emit_i32(0); /* r11=&puts_got */
            emit3(0x49,0x8b,0x03); /* rax=[r11] */
            emit2(0xff,0xd0);      /* call rax (puts) */

            x_mov_rax_imm32(0);
            emit3(0x48,0x89,0xc7); /* rdi=0 */
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,exit_got); emit_i32(0); /* r11=&exit_got */
            emit3(0x49,0x8b,0x03);
            emit2(0xff,0xd0);      /* call rax (exit(0) — never returns) */
            return 1;
        }
       
        if(is_y_net && strcmp(fn,"tls_handshake_test")==0){
            dynlink_need_library("libssl.so.3");
            int init_got=dynlink_import("OPENSSL_init_ssl");
            int method_got=dynlink_import("TLS_client_method");
            int ctxnew_got=dynlink_import("SSL_CTX_new");
            int sslnew_got=dynlink_import("SSL_new");
            int setfd_got=dynlink_import("SSL_set_fd");
            int sslconnect_got=dynlink_import("SSL_connect");
            int puts_got=dynlink_import("puts");
            int exit_got=dynlink_import("exit");

            uint8_t qbuf[512];
            int qlen=build_dns_query("example.com", qbuf);
            int qoff=data_add_bytes(qbuf,qlen);
            int ok_off=data_add_str("TLS handshake succeeded!");
            int fail_off=data_add_str("TLS handshake failed");
            int noconn_off=data_add_str("TCP connect failed");

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(32); /* -8 fd, -16 method, -24 ctx, -32 ssl */

            /* OPENSSL_init_ssl(0,0) */
            x_mov_rax_imm32(0); emit3(0x48,0x89,0xc7);
            x_mov_rax_imm32(0); emit3(0x48,0x89,0xc6);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,init_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);

           
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,qoff); emit_i32(0); /* rdi=&query */
            x_mov_rax_imm32(qlen); emit3(0x48,0x89,0xc6); /* rsi=qlen */
            x_mov_rax_imm32(443); emit3(0x48,0x89,0xc2); /* rdx=443 */
            int p=x_call_unresolved(); add_call_patch(p,"__ys_net_connect_host");
            x_mov_rbpN_r64(-8,0);
            emit4(0x48,0x83,0xf8,0x00);
            int j_conn_ok=x_jge_rel32();

            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,noconn_off); emit_i32(0);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,puts_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            int j_to_end=x_jmp_rel32();

            x_patch_here(j_conn_ok);
            /* TLS_client_method() */
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,method_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            x_mov_rbpN_r64(-16,0);

            /* SSL_CTX_new(method) */
            x_mov_r64_rbpN(7,-16);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,ctxnew_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            x_mov_rbpN_r64(-24,0);

            /* SSL_new(ctx) */
            x_mov_r64_rbpN(7,-24);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,sslnew_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            x_mov_rbpN_r64(-32,0);

            /* SSL_set_fd(ssl, fd) */
            x_mov_r64_rbpN(7,-32);
            x_mov_r64_rbpN(0,-8); emit3(0x48,0x89,0xc6);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,setfd_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);

            /* SSL_connect(ssl) */
            x_mov_r64_rbpN(7,-32);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,sslconnect_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            emit4(0x48,0x83,0xf8,0x01);
            int j_hs_ok=x_jz_rel32();
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,fail_off); emit_i32(0);
            int j_to_print=x_jmp_rel32();
            x_patch_here(j_hs_ok);
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,ok_off); emit_i32(0);
            x_patch_here(j_to_print);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,puts_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);

            x_patch_here(j_to_end);
            x_mov_rax_imm32(0); emit3(0x48,0x89,0xc7);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,exit_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            return 1;
        }
       
        if(is_y_net && strcmp(fn,"tls_get_test")==0){
            dynlink_need_library("libssl.so.3");
            int init_got=dynlink_import("OPENSSL_init_ssl");
            int method_got=dynlink_import("TLS_client_method");
            int ctxnew_got=dynlink_import("SSL_CTX_new");
            int sslnew_got=dynlink_import("SSL_new");
            int setfd_got=dynlink_import("SSL_set_fd");
            int sslconnect_got=dynlink_import("SSL_connect");
            int sslwrite_got=dynlink_import("SSL_write");
            int sslread_got=dynlink_import("SSL_read");
            int puts_got=dynlink_import("puts");
            int exit_got=dynlink_import("exit");

            uint8_t qbuf[512];
            int qlen=build_dns_query("example.com", qbuf);
            int qoff=data_add_bytes(qbuf,qlen);
            int fail_off=data_add_str("TLS handshake failed");
            int noconn_off=data_add_str("TCP connect failed");
            int req_off=data_add_str("GET / HTTP/1.1\r\nHost: example.com\r\nConnection: close\r\n\r\n");
            int req_len=ystrlen("GET / HTTP/1.1\r\nHost: example.com\r\nConnection: close\r\n\r\n");
            int rb_off=data_len; static const int RB_CAP=4096;
            for(int i=0;i<RB_CAP;i++) data_buf[data_len++]=0;

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(32); /* -8 fd, -16 method, -24 ctx, -32 ssl */

            x_mov_rax_imm32(0); emit3(0x48,0x89,0xc7);
            x_mov_rax_imm32(0); emit3(0x48,0x89,0xc6);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,init_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);

            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,qoff); emit_i32(0);
            x_mov_rax_imm32(qlen); emit3(0x48,0x89,0xc6);
            x_mov_rax_imm32(443); emit3(0x48,0x89,0xc2);
            int p2=x_call_unresolved(); add_call_patch(p2,"__ys_net_connect_host");
            x_mov_rbpN_r64(-8,0);
            emit4(0x48,0x83,0xf8,0x00);
            int j2_conn_ok=x_jge_rel32();
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,noconn_off); emit_i32(0);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,puts_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            int j2_to_end=x_jmp_rel32();

            x_patch_here(j2_conn_ok);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,method_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            x_mov_rbpN_r64(-16,0);

            x_mov_r64_rbpN(7,-16);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,ctxnew_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            x_mov_rbpN_r64(-24,0);

            x_mov_r64_rbpN(7,-24);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,sslnew_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            x_mov_rbpN_r64(-32,0);

            x_mov_r64_rbpN(7,-32);
            x_mov_r64_rbpN(0,-8); emit3(0x48,0x89,0xc6);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,setfd_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);

            x_mov_r64_rbpN(7,-32);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,sslconnect_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            emit4(0x48,0x83,0xf8,0x01);
            int j2_hs_ok=x_jz_rel32();
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,fail_off); emit_i32(0);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,puts_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            int j2_to_end2=x_jmp_rel32();

            x_patch_here(j2_hs_ok);
            /* SSL_write(ssl, req_ptr, req_len) */
            x_mov_r64_rbpN(7,-32);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,req_off); emit_i32(0); /* rsi=&req */
            x_mov_rax_imm32(req_len); emit3(0x48,0x89,0xc2); /* rdx=req_len */
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,sslwrite_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);

            /* SSL_read(ssl, respbuf, RB_CAP-1) */
            x_mov_r64_rbpN(7,-32);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,rb_off); emit_i32(0); /* rsi=&respbuf */
            x_mov_rax_imm32(RB_CAP-1); emit3(0x48,0x89,0xc2);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,sslread_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);

            /* NUL-terminate at [respbuf+n] so puts() stops at the real
               end of what SSL_read actually decrypted, then print it */
            emit3(0x48,0x8d,0x0d); add_reloc(RELOC_DATA,code_len,rb_off); emit_i32(0); /* rcx=&respbuf */
            emit3(0x48,0x01,0xc8); /* rax += rcx (rax = &respbuf[n]) */
            emit3(0xc6,0x00,0x00); /* mov byte[rax],0 */

            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,rb_off); emit_i32(0); /* rdi=&respbuf */
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,puts_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);

            x_patch_here(j2_to_end); x_patch_here(j2_to_end2);
            x_mov_rax_imm32(0); emit3(0x48,0x89,0xc7);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,exit_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            return 1;
        }
       
        if(is_y_net && strcmp(fn,"tls_test")==0){
            dynlink_need_library("libssl.so.3");
            int init_got=dynlink_import("OPENSSL_init_ssl");
            int method_got=dynlink_import("TLS_client_method");
            int puts_got=dynlink_import("puts");
            int exit_got=dynlink_import("exit");
            int ok_off=data_add_str("libssl linked and callable");
            int fail_off=data_add_str("libssl call returned null — versioned symbol resolution may have failed");

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(16); /* sub rsp,16 */

            /* OPENSSL_init_ssl(0, NULL) */
            x_mov_rax_imm32(0); emit3(0x48,0x89,0xc7); /* rdi=0 */
            x_mov_rax_imm32(0); emit3(0x48,0x89,0xc6); /* rsi=0 */
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,init_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);

            /* TLS_client_method() -> rax */
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,method_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            x_mov_rbpN_r64(-8,0); /* save method ptr */

            x_mov_r64_rbpN(0,-8);
            emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0 */
            int j_ok=x_jnz_rel32();

            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,fail_off); emit_i32(0);
            int j_after=x_jmp_rel32();
            x_patch_here(j_ok);
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,ok_off); emit_i32(0);
            x_patch_here(j_after);

            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,puts_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);

            x_mov_rax_imm32(0); emit3(0x48,0x89,0xc7);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,exit_got); emit_i32(0);
            emit3(0x49,0x8b,0x03); emit2(0xff,0xd0);
            return 1;
        }
       
        if(is_y_net && strcmp(fn,"tls_connect")==0){
            if(g_target!=TARGET_LINUX){ x_mov_rax_imm32(-1); return 1; } /* ELF-dynlink-only */
            tls_state_ensure();
            dynlink_need_library("libssl.so.3");
            int init_got=dynlink_import("OPENSSL_init_ssl");
            int method_got=dynlink_import("TLS_client_method");
            int ctxnew_got=dynlink_import("SSL_CTX_new");
            int sslnew_got=dynlink_import("SSL_new");
            int setfd_got=dynlink_import("SSL_set_fd");
            int sslconnect_got=dynlink_import("SSL_connect");
            int ctxfree_got=dynlink_import("SSL_CTX_free");
            int sslfree_got=dynlink_import("SSL_free");
            int sslctrl_got=dynlink_import("SSL_ctrl");
            int setverify_got=dynlink_import("SSL_CTX_set_verify");
            int setdefverify_got=dynlink_import("SSL_CTX_set_default_verify_paths");
            int ctxctrl_got=dynlink_import("SSL_CTX_ctrl");
            int set1host_got=dynlink_import("SSL_set1_host");
            int getverifyresult_got=dynlink_import("SSL_get_verify_result");

            int cbase=n->left?1:0;
            Node *host_arg=(n->argc>cbase)?n->args[cbase]:NULL;
            Node *port_arg=(n->argc>cbase+1)?n->args[cbase+1]:NULL;

            int fail_patches[8]; int nfail=0;

           
            if(port_arg) compile_expr(port_arg); else x_mov_rax_imm32(0);
            x_store_rip_slot(g_tls_argbuf_off+0);

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(48); /* -8 fd -16 method -24 ctx -32 ssl -40 port -48 handle */

            x_load_rip_slot(g_tls_argbuf_off+0);
            x_mov_rbpN_r64(-40,0); /* port */

            /* OPENSSL_init_ssl(0,0) */
            x_mov_r64_imm32(7,0); x_mov_r64_imm32(6,0);
            x_call_got(init_got);

           
            uint8_t ip6buf[16];
            int is_ipv6 = host_arg && host_arg->kind==ND_STR &&
                          is_ipv6_literal(host_arg->sval) &&
                          parse_ipv6_literal(host_arg->sval, ip6buf);
            int sni_off=-1;
            if(is_ipv6){
                int off = data_add_bytes(ip6buf, 16);
                emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,off); emit_i32(0); /* rdi=&addr */
                x_mov_r64_rbpN(6,-40); /* rsi=port */
                int p=x_call_unresolved(); add_call_patch(p,"__ys_net_connect6");
            } else {
                int is_hostname_local = host_arg && host_arg->kind==ND_STR && !is_ipv4_literal(host_arg->sval);
                if(is_hostname_local) sni_off = data_add_str(host_arg->sval);
                if(is_hostname_local){
                    uint8_t qbuf[512]; int qlen=build_dns_query(host_arg->sval, qbuf);
                    int qoff=data_add_bytes(qbuf,qlen);
                    emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,qoff); emit_i32(0); /* rdi=&query */
                    x_mov_r64_imm32(6,qlen);  /* rsi=qlen */
                    x_mov_r64_rbpN(2,-40);    /* rdx=port */
                    int p=x_call_unresolved(); add_call_patch(p,"__ys_net_connect_host");
                } else {
                    int off,len2;
                    if(host_arg && host_arg->kind==ND_STR){ off=data_add_str(host_arg->sval); len2=ystrlen(host_arg->sval); }
                    else { off=data_add_str(""); len2=0; }
                    emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,off); emit_i32(0); /* rdi=&addr */
                    x_mov_r64_imm32(6,len2);  /* rsi=len */
                    x_mov_r64_rbpN(2,-40);    /* rdx=port */
                    int p=x_call_unresolved(); add_call_patch(p,"__ys_net_connect");
                }
            }
            x_mov_rbpN_r64(-8,0); /* fd */
            emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0 */
            int j_conn_ok=x_jge_rel32();
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_conn_ok);

            /* TLS_client_method() */
            x_call_got(method_got);
            x_mov_rbpN_r64(-16,0);

            /* SSL_CTX_new(method) */
            x_mov_r64_rbpN(7,-16);
            x_call_got(ctxnew_got);
            x_mov_rbpN_r64(-24,0);
            x_test_rax_rax();
            int j_ctx_ok=x_jnz_rel32();
            x_mov_r64_rbpN(0,-8); x_arg1_from_rax();
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_ctx_ok);

           
            x_mov_r64_rbpN(7,-24);              /* rdi=ctx */
            x_mov_r64_imm32(6,1);               /* rsi=SSL_VERIFY_PEER */
            x_mov_r64_imm32(2,0);               /* rdx=NULL (no custom callback) */
            x_call_got(setverify_got);

            x_mov_r64_rbpN(7,-24);
            x_mov_r64_imm32(6,123);             /* rsi=SSL_CTRL_SET_MIN_PROTO_VERSION */
            x_mov_r64_imm32(2,0x0303);          /* rdx=TLS1_2_VERSION */
            x_mov_r64_imm32(1,0);               /* rcx=NULL (unused for this ctrl) */
            x_call_got(ctxctrl_got);

            x_mov_r64_rbpN(7,-24);
            x_call_got(setdefverify_got);
            emit4(0x48,0x83,0xf8,0x01);         /* cmp rax,1 */
            int j_verifypaths_ok=x_jz_rel32();
            x_mov_r64_rbpN(7,-24); x_call_got(ctxfree_got);
            x_mov_r64_rbpN(0,-8); x_arg1_from_rax();
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_verifypaths_ok);

            /* SSL_new(ctx) */
            x_mov_r64_rbpN(7,-24);
            x_call_got(sslnew_got);
            x_mov_rbpN_r64(-32,0);
            x_test_rax_rax();
            int j_ssl_ok=x_jnz_rel32();
            x_mov_r64_rbpN(7,-24); x_call_got(ctxfree_got);
            x_mov_r64_rbpN(0,-8); x_arg1_from_rax();
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_ssl_ok);

           
            if(sni_off>=0){
                x_mov_r64_rbpN(7,-32);             /* rdi=ssl */
                x_mov_r64_imm32(6,55);              /* rsi=SSL_CTRL_SET_TLSEXT_HOSTNAME */
                x_mov_r64_imm32(2,0);               /* rdx=TLSEXT_NAMETYPE_host_name */
                emit3(0x48,0x8d,0x0d); add_reloc(RELOC_DATA,code_len,sni_off); emit_i32(0); /* rcx=&host */
                x_call_got(sslctrl_got);

               
                x_mov_r64_rbpN(7,-32);
                emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,sni_off); emit_i32(0); /* rsi=&host */
                x_call_got(set1host_got);
            }

            /* SSL_set_fd(ssl, fd) */
            x_mov_r64_rbpN(7,-32);
            x_mov_r64_rbpN(6,-8);
            x_call_got(setfd_got);
            emit4(0x48,0x83,0xf8,0x01); /* cmp rax,1 */
            int j_setfd_ok=x_jz_rel32();
            x_mov_r64_rbpN(7,-32); x_call_got(sslfree_got);
            x_mov_r64_rbpN(7,-24); x_call_got(ctxfree_got);
            x_mov_r64_rbpN(0,-8); x_arg1_from_rax();
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_setfd_ok);

            /* SSL_connect(ssl) */
            x_mov_r64_rbpN(7,-32);
            x_call_got(sslconnect_got);
            emit4(0x48,0x83,0xf8,0x01); /* cmp rax,1 */
            int j_hs_ok=x_jz_rel32();
            x_mov_r64_rbpN(7,-32); x_call_got(sslfree_got);
            x_mov_r64_rbpN(7,-24); x_call_got(ctxfree_got);
            x_mov_r64_rbpN(0,-8); x_arg1_from_rax();
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_hs_ok);

           
            x_mov_r64_rbpN(7,-32);
            x_call_got(getverifyresult_got);
            x_test_rax_rax(); /* X509_V_OK == 0 */
            int j_verify_ok=x_jz_rel32();
            x_mov_r64_rbpN(7,-32); x_call_got(sslfree_got);
            x_mov_r64_rbpN(7,-24); x_call_got(ctxfree_got);
            x_mov_r64_rbpN(0,-8); x_arg1_from_rax();
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_verify_ok);

           
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,g_tls_next_off); emit_i32(0); /* r11=&next */
            emit3(0x49,0x8b,0x03); /* rax=[r11] (handle to use) */
            x_mov_rbpN_r64(-48,0); /* save handle */
            emit3(0x48,0x89,0xc1); /* mov rcx,rax */
            emit3(0x48,0xff,0xc1); /* inc rcx */
            emit4(0x48,0x83,0xe1,(YS_TLS_MAX_CONN-1)); /* and rcx,3 */
            emit3(0x49,0x89,0x0b); /* mov [r11],rcx */

            x_mov_r64_rbpN(0,-48); /* rax=handle */
            x_tls_slot_addr();     /* rax=&table[handle] */
            x_mov_r64_rbpN(1,-8);  x_mov_rax8_r64(0,1);  /* [rax+0]=fd */
            x_mov_r64_rbpN(1,-24); x_mov_rax8_r64(8,1);  /* [rax+8]=ctx */
            x_mov_r64_rbpN(1,-32); x_mov_rax8_r64(16,1); /* [rax+16]=ssl */

            x_mov_r64_rbpN(0,-48); /* rax=handle (final return value) */

            for(int i=0;i<nfail;i++) x_patch_here(fail_patches[i]);
            x_mov_rsp_rbp(); x_pop_rbp();
            return 1;
        }
       
        if(is_y_net && strcmp(fn,"tls_send")==0){
            if(g_target!=TARGET_LINUX){ x_mov_rax_imm32(-1); return 1; }
            tls_state_ensure();
            dynlink_need_library("libssl.so.3");
            int sslwrite_got=dynlink_import("SSL_write");

            int cbase=n->left?1:0;
            Node *handle_arg=(n->argc>cbase)?n->args[cbase]:NULL;
            Node *data_arg=(n->argc>cbase+1)?n->args[cbase+1]:NULL;
            int off,len2;
            if(data_arg && data_arg->kind==ND_STR){ off=data_add_str(data_arg->sval); len2=ystrlen(data_arg->sval); }
            else { off=data_add_str(""); len2=0; }

            if(handle_arg) compile_expr(handle_arg); else x_mov_rax_imm32(-1);
            x_store_rip_slot(g_tls_argbuf_off+0);

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(16); /* -8 handle */

            x_load_rip_slot(g_tls_argbuf_off+0);
            x_mov_rbpN_r64(-8,0);

            emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0 */
            int j_ge0=x_jge_rel32();
            x_mov_rax_imm32(-1); int f1=x_jmp_rel32();
            x_patch_here(j_ge0);
            emit4(0x48,0x83,0xf8,YS_TLS_MAX_CONN); /* cmp rax,4 */
            int j_lt=x_jl_rel32();
            x_mov_rax_imm32(-1); int f2=x_jmp_rel32();
            x_patch_here(j_lt);

            x_mov_r64_rbpN(0,-8); /* rax=handle */
            x_tls_slot_addr();    /* rax=&table[handle] */
            x_mov_r64_rax8(0,16); /* rax=ssl */
            x_test_rax_rax();
            int j_have_ssl=x_jnz_rel32();
            x_mov_rax_imm32(-1); int f3=x_jmp_rel32();
            x_patch_here(j_have_ssl);

            emit3(0x48,0x89,0xc7); /* rdi=ssl (mov rdi,rax) */
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,off); emit_i32(0); /* rsi=&data */
            x_mov_r64_imm32(2,len2); /* rdx=len */
            x_call_got(sslwrite_got);

            emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0 */
            int j_ok=x_jg_rel32();
            x_mov_rax_imm32(-1); /* normalize SSL_write's <=0 error returns to -1 */
            x_patch_here(j_ok);

            x_patch_here(f1); x_patch_here(f2); x_patch_here(f3);
            x_mov_rsp_rbp(); x_pop_rbp();
            return 1;
        }
       
        if(is_y_net && strcmp(fn,"tls_recv_print")==0){
            if(g_target!=TARGET_LINUX){ x_mov_rax_imm32(-1); return 1; }
            tls_state_ensure();
            dynlink_need_library("libssl.so.3");
            int sslread_got=dynlink_import("SSL_read");

            int cbase=n->left?1:0;
            Node *handle_arg=(n->argc>cbase)?n->args[cbase]:NULL;
            Node *maxlen_arg=(n->argc>cbase+1)?n->args[cbase+1]:NULL;

            if(handle_arg) compile_expr(handle_arg); else x_mov_rax_imm32(-1);
            x_store_rip_slot(g_tls_argbuf_off+0);
            if(maxlen_arg) compile_expr(maxlen_arg); else x_mov_rax_imm32(YS_TLS_RBUF_CAP-1);
            x_store_rip_slot(g_tls_argbuf_off+8);

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(32); /* -8 handle -16 maxlen -24 n */

            x_load_rip_slot(g_tls_argbuf_off+0);
            x_mov_rbpN_r64(-8,0);

            x_load_rip_slot(g_tls_argbuf_off+8);
            emit2(0x48,0x3d); emit_i32(YS_TLS_RBUF_CAP-1); /* cmp rax,4095 */
            int j_len_ok=x_jle_rel32();
            x_mov_rax_imm32(YS_TLS_RBUF_CAP-1); /* clamp */
            x_patch_here(j_len_ok);
            x_mov_rbpN_r64(-16,0);

            int fail_patches2[4]; int nfail2=0;
            x_mov_r64_rbpN(0,-8); /* rax=handle */
            emit4(0x48,0x83,0xf8,0x00);
            int j_ge0=x_jge_rel32();
            x_mov_rax_imm32(-1); fail_patches2[nfail2++]=x_jmp_rel32();
            x_patch_here(j_ge0);
            emit4(0x48,0x83,0xf8,YS_TLS_MAX_CONN);
            int j_lt=x_jl_rel32();
            x_mov_rax_imm32(-1); fail_patches2[nfail2++]=x_jmp_rel32();
            x_patch_here(j_lt);

            x_mov_r64_rbpN(0,-8);
            x_tls_slot_addr();
            x_mov_r64_rax8(0,16); /* rax=ssl */
            x_test_rax_rax();
            int j_have_ssl=x_jnz_rel32();
            x_mov_rax_imm32(-1); fail_patches2[nfail2++]=x_jmp_rel32();
            x_patch_here(j_have_ssl);

            emit3(0x48,0x89,0xc7); /* rdi=ssl */
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,g_tls_rbuf_off); emit_i32(0); /* rsi=&rbuf */
            x_mov_r64_rbpN(2,-16); /* rdx=maxlen (clamped) */
            x_call_got(sslread_got);

            x_mov_rbpN_r64(-24,0); /* save n */
            emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0 */
            int j_have_data=x_jg_rel32();
            x_mov_rax_imm32(-1); fail_patches2[nfail2++]=x_jmp_rel32();
            x_patch_here(j_have_data);

            /* write(1, &rbuf, n) -- raw syscall, see comment above */
            x_mov_r64_imm32(7,1); /* rdi=1 */
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,g_tls_rbuf_off); emit_i32(0); /* rsi=&rbuf */
            x_mov_r64_rbpN(2,-24); /* rdx=n */
            x_mov_r64_imm32(0,1);  /* SYS_write */
            emit2(0x0f,0x05);
            x_mov_r64_rbpN(0,-24); /* rax=n (final return value, not write()'s retval) */

            for(int i=0;i<nfail2;i++) x_patch_here(fail_patches2[i]);
            x_mov_rsp_rbp(); x_pop_rbp();
            return 1;
        }
       
        if(is_y_net && strcmp(fn,"tls_close")==0){
            if(g_target!=TARGET_LINUX){ return 1; }
            tls_state_ensure();
            dynlink_need_library("libssl.so.3");
            int sslfree_got=dynlink_import("SSL_free");
            int ctxfree_got=dynlink_import("SSL_CTX_free");

            int cbase=n->left?1:0;
            Node *handle_arg=(n->argc>cbase)?n->args[cbase]:NULL;

            if(handle_arg) compile_expr(handle_arg); else x_mov_rax_imm32(-1);
            x_store_rip_slot(g_tls_argbuf_off+0);

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(16); /* -8 handle -16 slot_addr */

            x_load_rip_slot(g_tls_argbuf_off+0);
            x_mov_rbpN_r64(-8,0);

            emit4(0x48,0x83,0xf8,0x00);
            int j_ge0=x_jge_rel32();
            int fskip1=x_jmp_rel32();
            x_patch_here(j_ge0);
            emit4(0x48,0x83,0xf8,YS_TLS_MAX_CONN);
            int j_lt=x_jl_rel32();
            int fskip2=x_jmp_rel32();
            x_patch_here(j_lt);

            x_mov_r64_rbpN(0,-8);
            x_tls_slot_addr();
            x_mov_rbpN_r64(-16,0); /* save slot address -- never trust a register across the calls below */

            /* SSL_free(ssl) — SSL_free(NULL) is a documented no-op, so no
               branch needed on whether this handle was ever populated. */
            x_mov_r64_rbpN(0,-16); x_mov_r64_rax8(1,16); /* rcx=[slot+16]=ssl */
            emit3(0x48,0x89,0xcf); /* rdi=rcx */
            x_call_got(sslfree_got);

            /* SSL_CTX_free(ctx) — reload the slot address fresh; rax/rcx/
               rdi were all just clobbered by the call above. */
            x_mov_r64_rbpN(0,-16); x_mov_r64_rax8(1,8); /* rcx=[slot+8]=ctx */
            emit3(0x48,0x89,0xcf);
            x_call_got(ctxfree_got);

            /* close(fd) via the existing runtime helper — same reload
               discipline, no exceptions. */
            x_mov_r64_rbpN(0,-16); x_mov_r64_rax8(0,0); /* rax=[slot+0]=fd */
            x_arg1_from_rax();
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }

           
            x_mov_r64_rbpN(0,-16);
            x_mov_r64_imm32(1,0);
            x_mov_rax8_r64(0,1); x_mov_rax8_r64(8,1); x_mov_rax8_r64(16,1);

            x_patch_here(fskip1); x_patch_here(fskip2);
            x_mov_rax_imm32(0);
            x_mov_rsp_rbp(); x_pop_rbp();
            return 1;
        }
       
        if(is_y_net && strcmp(fn,"tls_listen")==0){
            if(g_target!=TARGET_LINUX){ x_mov_rax_imm32(-1); return 1; }
            tls_state_ensure();
            dynlink_need_library("libssl.so.3");
            int method_got=dynlink_import("TLS_server_method");
            int ctxnew_got=dynlink_import("SSL_CTX_new");
            int usecert_got=dynlink_import("SSL_CTX_use_certificate_file");
            int usekey_got=dynlink_import("SSL_CTX_use_PrivateKey_file");
            int ctxfree_got=dynlink_import("SSL_CTX_free");

            int cbase=n->left?1:0;
            Node *port_arg=(n->argc>cbase)?n->args[cbase]:NULL;
            Node *cert_arg=(n->argc>cbase+1)?n->args[cbase+1]:NULL;
            Node *key_arg=(n->argc>cbase+2)?n->args[cbase+2]:NULL;
            int cert_off = (cert_arg && cert_arg->kind==ND_STR) ? data_add_str(cert_arg->sval) : data_add_str("");
            int key_off  = (key_arg && key_arg->kind==ND_STR)  ? data_add_str(key_arg->sval)  : data_add_str("");

            if(port_arg) compile_expr(port_arg); else x_mov_rax_imm32(0);
            x_store_rip_slot(g_tls_argbuf_off+0);

            int fail_patches[6]; int nfail=0;

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(48); /* -8 port -16 ctx -24 listen_fd -32 handle */

            x_load_rip_slot(g_tls_argbuf_off+0);
            x_mov_rbpN_r64(-8,0);

            /* TLS_server_method() + SSL_CTX_new(method) */
            x_call_got(method_got);
            emit3(0x48,0x89,0xc7); /* rdi=method (mov rdi,rax) */
            x_call_got(ctxnew_got);
            x_mov_rbpN_r64(-16,0);
            x_test_rax_rax();
            int j_ctx_ok=x_jnz_rel32();
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_ctx_ok);

            /* SSL_CTX_use_certificate_file(ctx, certfile, SSL_FILETYPE_PEM=1) */
            x_mov_r64_rbpN(7,-16);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,cert_off); emit_i32(0); /* rsi=&certfile */
            x_mov_r64_imm32(2,1); /* rdx=SSL_FILETYPE_PEM */
            x_call_got(usecert_got);
            emit4(0x48,0x83,0xf8,0x01); /* cmp rax,1 */
            int j_cert_ok=x_jz_rel32();
            x_mov_r64_rbpN(7,-16); x_call_got(ctxfree_got);
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_cert_ok);

            /* SSL_CTX_use_PrivateKey_file(ctx, keyfile, SSL_FILETYPE_PEM=1) */
            x_mov_r64_rbpN(7,-16);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,key_off); emit_i32(0); /* rsi=&keyfile */
            x_mov_r64_imm32(2,1);
            x_call_got(usekey_got);
            emit4(0x48,0x83,0xf8,0x01);
            int j_key_ok=x_jz_rel32();
            x_mov_r64_rbpN(7,-16); x_call_got(ctxfree_got);
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_key_ok);

           
            x_mov_r64_rbpN(7,-8);
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_listen"); }
            emit4(0x48,0x83,0xf8,0x00);
            int j_listen_ok=x_jge_rel32();
            x_mov_r64_rbpN(7,-16); x_call_got(ctxfree_got);
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_listen_ok);
            x_mov_rbpN_r64(-24,0); /* listen_fd */

            /* allocate a server handle (round-robin, YS_TLSSRV_MAX is a
               power of 2) and store {listen_fd, ctx} into that slot. */
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,g_tlssrv_next_off); emit_i32(0); /* r11=&next */
            emit3(0x49,0x8b,0x03); /* rax=[r11] (handle to use) */
            x_mov_rbpN_r64(-32,0);
            emit3(0x48,0x89,0xc1); /* mov rcx,rax */
            emit3(0x48,0xff,0xc1); /* inc rcx */
            emit4(0x48,0x83,0xe1,(YS_TLSSRV_MAX-1)); /* and rcx,1 */
            emit3(0x49,0x89,0x0b); /* mov [r11],rcx */

            x_mov_r64_rbpN(0,-32); /* rax=handle */
            emit3(0x48,0x69,0xc0); emit_i32(YS_TLSSRV_SLOT_SIZE); /* imul rax,rax,16 */
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,g_tlssrv_table_off); emit_i32(0); /* lea r11,[rip+srv table] */
            emit3(0x4c,0x01,0xd8); /* add rax,r11 -- rax=&srvtable[handle] */
            x_mov_r64_rbpN(1,-24); x_mov_rax8_r64(0,1); /* [rax+0]=listen_fd */
            x_mov_r64_rbpN(1,-16); x_mov_rax8_r64(8,1); /* [rax+8]=ctx */

            x_mov_r64_rbpN(0,-32); /* rax=handle (final return value) */

            for(int i=0;i<nfail;i++) x_patch_here(fail_patches[i]);
            x_mov_rsp_rbp(); x_pop_rbp();
            return 1;
        }
       
        if(is_y_net && strcmp(fn,"tls_accept")==0){
            if(g_target!=TARGET_LINUX){ x_mov_rax_imm32(-1); return 1; }
            tls_state_ensure();
            dynlink_need_library("libssl.so.3");
            int sslnew_got=dynlink_import("SSL_new");
            int setfd_got=dynlink_import("SSL_set_fd");
            int sslaccept_got=dynlink_import("SSL_accept");
            int sslfree_got=dynlink_import("SSL_free");

            int cbase=n->left?1:0;
            Node *srv_arg=(n->argc>cbase)?n->args[cbase]:NULL;

            if(srv_arg) compile_expr(srv_arg); else x_mov_rax_imm32(-1);
            x_store_rip_slot(g_tls_argbuf_off+0);

            int fail_patches[6]; int nfail=0;

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(64); /* -8 srv_h -16 srv_slot -24 client_fd -32 ctx -40 ssl -48 conn_h */

            x_load_rip_slot(g_tls_argbuf_off+0);
            x_mov_rbpN_r64(-8,0);

            emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0 */
            int j_ge0=x_jge_rel32();
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_ge0);
            emit4(0x48,0x83,0xf8,YS_TLSSRV_MAX); /* cmp rax,2 */
            int j_lt=x_jl_rel32();
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_lt);

            /* server slot address: table_base + handle*16 */
            x_mov_r64_rbpN(0,-8);
            emit3(0x48,0x69,0xc0); emit_i32(YS_TLSSRV_SLOT_SIZE);
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,g_tlssrv_table_off); emit_i32(0);
            emit3(0x4c,0x01,0xd8);
            x_mov_rbpN_r64(-16,0);

            /* __ys_net_accept(listen_fd) — blocks for one client */
            x_mov_r64_rbpN(0,-16); x_mov_r64_rax8(7,0); /* rdi=[srv_slot+0]=listen_fd */
            { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_accept"); }
            emit4(0x48,0x83,0xf8,0x00);
            int j_acc_ok=x_jge_rel32();
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_acc_ok);
            x_mov_rbpN_r64(-24,0); /* client_fd */

           
            x_mov_r64_rbpN(0,-16); x_mov_r64_rax8(1,8); /* rcx=[srv_slot+8]=ctx */
            x_mov_rbpN_r64(-32,1);
            emit3(0x48,0x89,0xcf); /* rdi=ctx (mov rdi,rcx) */
            x_call_got(sslnew_got);
            x_mov_rbpN_r64(-40,0);
            x_test_rax_rax();
            int j_ssl_ok=x_jnz_rel32();
            x_mov_r64_rbpN(7,-24); { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_ssl_ok);

            /* SSL_set_fd(ssl, client_fd) */
            x_mov_r64_rbpN(7,-40);
            x_mov_r64_rbpN(6,-24);
            x_call_got(setfd_got);
            emit4(0x48,0x83,0xf8,0x01);
            int j_setfd_ok=x_jz_rel32();
            x_mov_r64_rbpN(7,-40); x_call_got(sslfree_got);
            x_mov_r64_rbpN(7,-24); { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_setfd_ok);

            /* SSL_accept(ssl) — server-side handshake */
            x_mov_r64_rbpN(7,-40);
            x_call_got(sslaccept_got);
            emit4(0x48,0x83,0xf8,0x01);
            int j_hs_ok=x_jz_rel32();
            x_mov_r64_rbpN(7,-40); x_call_got(sslfree_got);
            x_mov_r64_rbpN(7,-24); { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
            x_mov_rax_imm32(-1); fail_patches[nfail++]=x_jmp_rel32();
            x_patch_here(j_hs_ok);

           
            emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,g_tls_next_off); emit_i32(0);
            emit3(0x49,0x8b,0x03);
            x_mov_rbpN_r64(-48,0);
            emit3(0x48,0x89,0xc1);
            emit3(0x48,0xff,0xc1);
            emit4(0x48,0x83,0xe1,(YS_TLS_MAX_CONN-1));
            emit3(0x49,0x89,0x0b);

            x_mov_r64_rbpN(0,-48);
            x_tls_slot_addr();
            x_mov_r64_rbpN(1,-24); x_mov_rax8_r64(0,1);  /* [rax+0]=client_fd */
            x_mov_r64_imm32(1,0);  x_mov_rax8_r64(8,1);  /* [rax+8]=0 (no per-connection ctx) */
            x_mov_r64_rbpN(1,-40); x_mov_rax8_r64(16,1); /* [rax+16]=ssl */

            x_mov_r64_rbpN(0,-48); /* rax=connection handle (final return value) */

            for(int i=0;i<nfail;i++) x_patch_here(fail_patches[i]);
            x_mov_rsp_rbp(); x_pop_rbp();
            return 1;
        }
       
        if(is_y_http && strcmp(fn,"get_print")==0){
            int cbase=n->left?1:0;
            Node *url_arg=(n->argc>cbase)?n->args[cbase]:NULL;
            char host[256]; char path[256]; int port=0, use_tls=0;
            if(!url_arg || url_arg->kind!=ND_STR ||
               !parse_http_url(url_arg->sval,&use_tls,host,sizeof(host),&port,path,sizeof(path))){
                x_mov_rax_imm32(-1); return 1;
            }
            char req[560];
            int reqlen=snprintf(req,sizeof(req),
                "GET %s HTTP/1.1\r\nHost: %s\r\nConnection: close\r\n\r\n",path,host);
            if(reqlen<0||reqlen>=(int)sizeof(req)){ x_mov_rax_imm32(-1); return 1; }
            int req_off=data_add_bytes((const uint8_t*)req,reqlen);
            emit_http_request(host,port,use_tls,req_off,reqlen);
            return 1;
        }
       
        if(is_y_http && strcmp(fn,"post_print")==0){
            int cbase=n->left?1:0;
            Node *url_arg=(n->argc>cbase)?n->args[cbase]:NULL;
            Node *body_arg=(n->argc>cbase+1)?n->args[cbase+1]:NULL;
            Node *ctype_arg=(n->argc>cbase+2)?n->args[cbase+2]:NULL;
            char host[256]; char path[256]; int port=0, use_tls=0;
            if(!url_arg || url_arg->kind!=ND_STR ||
               !parse_http_url(url_arg->sval,&use_tls,host,sizeof(host),&port,path,sizeof(path))){
                x_mov_rax_imm32(-1); return 1;
            }
            const char *body = (body_arg && body_arg->kind==ND_STR) ? body_arg->sval : "";
            const char *ctype = (ctype_arg && ctype_arg->kind==ND_STR) ? ctype_arg->sval : "text/plain";
            int bodylen=ystrlen(body);
            char req[1600];
            int reqlen=snprintf(req,sizeof(req),
                "POST %s HTTP/1.1\r\nHost: %s\r\nContent-Type: %s\r\nContent-Length: %d\r\nConnection: close\r\n\r\n%s",
                path,host,ctype,bodylen,body);
            if(reqlen<0||reqlen>=(int)sizeof(req)){ x_mov_rax_imm32(-1); return 1; }
            int req_off=data_add_bytes((const uint8_t*)req,reqlen);
            emit_http_request(host,port,use_tls,req_off,reqlen);
            return 1;
        }
    return 0;
}

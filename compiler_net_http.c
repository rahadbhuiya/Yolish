static int parse_http_url(const char *url, int *use_tls, char *host, int hostcap, int *port, char *path, int pathcap){
    const char *p;
    if(strncmp(url,"https://",8)==0){ *use_tls=1; *port=443; p=url+8; }
    else if(strncmp(url,"http://",7)==0){ *use_tls=0; *port=80; p=url+7; }
    else return 0;
    const char *slash=strchr(p,'/');
    const char *hostend = slash ? slash : p+ystrlen(p);
    const char *colon=NULL;
    for(const char *q=p; q<hostend; q++) if(*q==':'){ colon=q; break; }
    int hlen = (int)((colon?colon:hostend)-p);
    if(hlen<=0 || hlen>=hostcap) return 0;
    memcpy(host,p,hlen); host[hlen]=0;
    if(colon){ int pv=0; for(const char *q=colon+1;q<hostend && *q>='0'&&*q<='9';q++) pv=pv*10+(*q-'0'); if(pv>0) *port=pv; }
    if(slash){
        int plen=ystrlen(slash);
        if(plen>=pathcap) return 0;
        memcpy(path,slash,plen+1);
    } else {
        path[0]='/'; path[1]=0;
    }
    return 1;
}

static void x_rbuf_byte_at_rax(void){
    emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,g_tls_rbuf_off); emit_i32(0); /* lea r11,[rip+rbuf] */
    emit3(0x4c,0x01,0xd8); /* add rax,r11 */
    emit3(0x0f,0xb6,0x00); /* movzx eax,byte[rax] */
}

static void emit_http_decode_and_print(void){
   
    x_mov_qword_rbpN32_imm32(-56,-1); /* header_end = -1 (not found yet) */
    x_mov_qword_rbpN32_imm32(-64,0);  /* pos = 0 */
    int find_loop=code_len;
    x_mov_r64_rbpN(0,-64);
    emit4(0x48,0x83,0xc0,0x03);
    x_mov_r64_rbpN(1,-40);
    emit3(0x48,0x39,0xc8);
    int j_find_done=x_jge_rel32();

    x_mov_r64_rbpN(0,-64);
    x_rbuf_byte_at_rax();
    emit4(0x48,0x83,0xf8,0x0d); /* '\r' */
    int j_ne1=x_jnz_rel32();
    x_mov_r64_rbpN(0,-64); emit3(0x48,0xff,0xc0);
    x_rbuf_byte_at_rax();
    emit4(0x48,0x83,0xf8,0x0a); /* '\n' */
    int j_ne2=x_jnz_rel32();
    x_mov_r64_rbpN(0,-64); emit4(0x48,0x83,0xc0,0x02);
    x_rbuf_byte_at_rax();
    emit4(0x48,0x83,0xf8,0x0d);
    int j_ne3=x_jnz_rel32();
    x_mov_r64_rbpN(0,-64); emit4(0x48,0x83,0xc0,0x03);
    x_rbuf_byte_at_rax();
    emit4(0x48,0x83,0xf8,0x0a);
    int j_ne4=x_jnz_rel32();

    x_mov_r64_rbpN(0,-64);
    x_mov_rbpN_r64(-56,0); /* header_end = pos */
    int j_found=x_jmp_rel32();

    x_patch_here(j_ne1); x_patch_here(j_ne2); x_patch_here(j_ne3); x_patch_here(j_ne4);
    x_mov_r64_rbpN(0,-64); emit3(0x48,0xff,0xc0);
    x_mov_rbpN_r64(-64,0);
    int j_find_back=x_jmp_rel32();
    patch_i32(j_find_back,(int32_t)(find_loop-(j_find_back+4)));

    x_patch_here(j_find_done);
    x_patch_here(j_found);

    x_mov_r64_rbpN(0,-56);
    emit4(0x48,0x83,0xf8,0x00);
    int j_have_split=x_jge_rel32();
    /* no split found -- print the whole buffer raw and stop */
    x_mov_r64_imm32(7,1);
    emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,g_tls_rbuf_off); emit_i32(0);
    x_mov_r64_rbpN(2,-40);
    x_mov_r64_imm32(0,1); emit2(0x0f,0x05);
    int j_all_done=x_jmp_rel32();
    x_patch_here(j_have_split);

    x_mov_r64_rbpN(0,-56);
    emit4(0x48,0x83,0xc0,0x04);
    x_mov_rbpN_r64(-72,0); /* body_start = header_end + 4 */

   
    int needle_off=data_add_str("chunked");
    x_mov_qword_rbpN32_imm32(-80,0); /* is_chunked = 0 */
    x_mov_qword_rbpN32_imm32(-64,0); /* outer pos = 0 */
    int outer_loop=code_len;
    x_mov_r64_rbpN(0,-64);
    emit4(0x48,0x83,0xc0,0x07); /* pos+7 (strlen("chunked")) */
    x_mov_r64_rbpN(1,-56); /* header_end */
    emit3(0x48,0x39,0xc8);
    int j_outer_done=x_jg_rel32();

    x_mov_qword_rbpN32_imm32(-88,0); /* inner i = 0 */
    int inner_loop=code_len;
    x_mov_r64_rbpN(0,-88);
    emit4(0x48,0x83,0xf8,0x07);
    int j_matched=x_jz_rel32(); /* i==7: all 7 bytes matched */

    x_mov_r64_rbpN(0,-64); x_mov_r64_rbpN(1,-88);
    emit3(0x48,0x01,0xc8); /* rax = pos+i */
    x_rbuf_byte_at_rax();
    x_mov_rbpN_r64(-96,0); /* stash buffer byte */

    emit3(0x48,0x8d,0x05); add_reloc(RELOC_DATA,code_len,needle_off); emit_i32(0); /* rax=&needle */
    x_mov_r64_rbpN(1,-88); emit3(0x48,0x01,0xc8); /* rax=&needle[i] */
    emit3(0x0f,0xb6,0x00); /* al=needle[i] */

    x_mov_r64_rbpN(1,-96);
    emit3(0x48,0x39,0xc8); /* cmp rax,rcx  (needle byte vs buffer byte) */
    int j_mismatch=x_jnz_rel32();

    x_mov_r64_rbpN(0,-88); emit3(0x48,0xff,0xc0);
    x_mov_rbpN_r64(-88,0);
    int j_inner_back=x_jmp_rel32();
    patch_i32(j_inner_back,(int32_t)(inner_loop-(j_inner_back+4)));

    x_patch_here(j_matched);
    x_mov_qword_rbpN32_imm32(-80,1); /* is_chunked = 1 */
    int j_scan_done=x_jmp_rel32();

    x_patch_here(j_mismatch);
    x_mov_r64_rbpN(0,-64); emit3(0x48,0xff,0xc0);
    x_mov_rbpN_r64(-64,0);
    int j_outer_back=x_jmp_rel32();
    patch_i32(j_outer_back,(int32_t)(outer_loop-(j_outer_back+4)));

    x_patch_here(j_outer_done);
    x_patch_here(j_scan_done);

    /* headers + blank line, always printed verbatim */
    x_mov_r64_imm32(7,1);
    emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,g_tls_rbuf_off); emit_i32(0);
    x_mov_r64_rbpN(2,-72); /* body_start */
    x_mov_r64_imm32(0,1); emit2(0x0f,0x05);

    x_mov_r64_rbpN(0,-80);
    emit4(0x48,0x83,0xf8,0x00);
    int j_is_chunked=x_jnz_rel32();
    /* not chunked -- print body[body_start..total) verbatim, same as
       the old streaming behavior's net effect */
    x_mov_r64_imm32(7,1);
    emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,g_tls_rbuf_off); emit_i32(0);
    x_mov_r64_rbpN(0,-72);
    emit3(0x48,0x01,0xc6); /* rsi += body_start (rax) */
    x_mov_r64_rbpN(2,-40); x_mov_r64_rbpN(1,-72);
    emit3(0x48,0x29,0xca); /* rdx -= body_start (total-body_start) */
    x_mov_r64_imm32(0,1); emit2(0x0f,0x05);
    int j_done2=x_jmp_rel32();
    x_patch_here(j_is_chunked);

   
    x_mov_r64_rbpN(0,-72);
    x_mov_rbpN_r64(-64,0); /* pos = body_start */

    int chunk_loop=code_len;
    x_mov_qword_rbpN32_imm32(-56,0); /* reuse header_end slot as chunk_size accumulator */

    int hex_loop=code_len;
    x_mov_r64_rbpN(0,-64);
    x_mov_r64_rbpN(1,-40);
    emit3(0x48,0x39,0xc8);
    int j_hex_oob=x_jge_rel32();
    x_mov_r64_rbpN(0,-64);
    x_rbuf_byte_at_rax(); /* rax = current byte */
    x_mov_rbpN_r64(-96,0);

    emit4(0x48,0x83,0xf8,0x30); /* '0' */
    int j_lt0=x_jl_rel32();
    emit4(0x48,0x83,0xf8,0x39); /* '9' */
    int j_le9=x_jle_rel32();
    x_patch_here(j_lt0);
    emit4(0x48,0x83,0xf8,0x61); /* 'a' */
    int j_lta=x_jl_rel32();
    emit4(0x48,0x83,0xf8,0x66); /* 'f' */
    int j_lef=x_jle_rel32();
    x_patch_here(j_lta);
    /* not a hex digit -- stop accumulating the size */
    int j_hex_end=x_jmp_rel32();

    x_patch_here(j_le9);
    x_mov_r64_rbpN(0,-56); emit4(0x48,0x6b,0xc0,0x10); /* chunk_size *= 16 */
    x_mov_r64_rbpN(1,-96); emit4(0x48,0x83,0xe9,0x30); /* digit - '0' */
    emit3(0x48,0x01,0xc8);
    x_mov_rbpN_r64(-56,0);
    int j_digit_done1=x_jmp_rel32();

    x_patch_here(j_lef);
    x_mov_r64_rbpN(0,-56); emit4(0x48,0x6b,0xc0,0x10);
    x_mov_r64_rbpN(1,-96); emit4(0x48,0x83,0xe9,0x57); /* digit - 'a' + 10 */
    emit3(0x48,0x01,0xc8);
    x_mov_rbpN_r64(-56,0);

    x_patch_here(j_digit_done1);
    x_mov_r64_rbpN(0,-64); emit3(0x48,0xff,0xc0);
    x_mov_rbpN_r64(-64,0);
    int j_hex_back=x_jmp_rel32();
    patch_i32(j_hex_back,(int32_t)(hex_loop-(j_hex_back+4)));

    x_patch_here(j_hex_oob);
    x_patch_here(j_hex_end);

   
    int skip_loop=code_len;
    x_mov_r64_rbpN(0,-64);
    emit4(0x48,0x83,0xc0,0x01);
    x_mov_r64_rbpN(1,-40);
    emit3(0x48,0x39,0xc8);
    int j_skip_oob=x_jge_rel32();
    x_mov_r64_rbpN(0,-64);
    x_rbuf_byte_at_rax();
    emit4(0x48,0x83,0xf8,0x0d);
    int j_found_cr=x_jz_rel32();
    x_mov_r64_rbpN(0,-64); emit3(0x48,0xff,0xc0);
    x_mov_rbpN_r64(-64,0);
    int j_skip_back=x_jmp_rel32();
    patch_i32(j_skip_back,(int32_t)(skip_loop-(j_skip_back+4)));

    x_patch_here(j_skip_oob);
    int j_done3=x_jmp_rel32(); /* ran off the end mid chunk-size line -- stop */
    x_patch_here(j_found_cr);

    x_mov_r64_rbpN(0,-64); emit4(0x48,0x83,0xc0,0x02); /* pos += 2 (skip \r\n) */
    x_mov_rbpN_r64(-64,0);

    x_mov_r64_rbpN(0,-56); /* chunk_size */
    emit4(0x48,0x83,0xf8,0x00);
    int j_chunk_nonzero=x_jnz_rel32();
    int j_done4=x_jmp_rel32(); /* size 0 -- last chunk, stop */
    x_patch_here(j_chunk_nonzero);

   
    x_mov_r64_rbpN(0,-40); x_mov_r64_rbpN(1,-64);
    emit3(0x48,0x29,0xc8); /* rax = total - pos (bytes actually available) */
    x_mov_r64_rbpN(1,-56); /* rcx = chunk_size */
    emit3(0x48,0x39,0xc8); /* cmp rax,rcx */
    int j_have_enough=x_jge_rel32();
    x_mov_rbpN_r64(-56,0); /* chunk_size = total-pos (clamped) */
    x_patch_here(j_have_enough);

    x_mov_r64_imm32(7,1);
    emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,g_tls_rbuf_off); emit_i32(0);
    x_mov_r64_rbpN(0,-64);
    emit3(0x48,0x01,0xc6); /* rsi += pos */
    x_mov_r64_rbpN(2,-56); /* rdx = chunk_size */
    x_mov_r64_imm32(0,1); emit2(0x0f,0x05);

    x_mov_r64_rbpN(0,-64); x_mov_r64_rbpN(1,-56);
    emit3(0x48,0x01,0xc8); /* pos += chunk_size */
    emit4(0x48,0x83,0xc0,0x02); /* pos += 2 (trailing \r\n after chunk data) */
    x_mov_rbpN_r64(-64,0);

    int j_chunk_back=x_jmp_rel32();
    patch_i32(j_chunk_back,(int32_t)(chunk_loop-(j_chunk_back+4)));

    x_patch_here(j_done2);
    x_patch_here(j_done3);
    x_patch_here(j_done4);
    x_patch_here(j_all_done);
}

static void emit_http_request(const char *host, int port, int use_tls, int req_off, int req_len){
    if(g_target!=TARGET_LINUX){ x_mov_rax_imm32(-1); return; }
    tls_state_ensure();

    uint8_t ip6buf[16];
    int is_ipv6 = is_ipv6_literal(host) && parse_ipv6_literal(host,ip6buf);
    int is_ipv4 = is_ipv4_literal(host);

    x_push_rbp(); x_mov_rbp_rsp();
    emit3(0x48,0x81,0xec); emit_i32(112);

    int fail_patches[8]; int nfail=0;

    if(is_ipv6){
        int off=data_add_bytes(ip6buf,16);
        emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,off); emit_i32(0);
        x_mov_r64_imm32(6,port);
        int p=x_call_unresolved(); add_call_patch(p,"__ys_net_connect6");
    } else if(is_ipv4){
        int off=data_add_str(host);
        emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,off); emit_i32(0);
        x_mov_r64_imm32(6,ystrlen(host));
        x_mov_r64_imm32(2,port);
        int p=x_call_unresolved(); add_call_patch(p,"__ys_net_connect");
    } else {
        uint8_t qbuf[512]; int qlen=build_dns_query(host,qbuf);
        int qoff=data_add_bytes(qbuf,qlen);
        emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,qoff); emit_i32(0);
        x_mov_r64_imm32(6,qlen);
        x_mov_r64_imm32(2,port);
        int p=x_call_unresolved(); add_call_patch(p,"__ys_net_connect_host");
    }
    x_mov_rbpN_r64(-8,0);
    emit4(0x48,0x83,0xf8,0x00);
    int j_conn_ok=x_jge_rel32();
    x_mov_rax_imm32(-1); x_mov_rbpN_r64(-40,0); fail_patches[nfail++]=x_jmp_rel32();
    x_patch_here(j_conn_ok);

    if(!use_tls){
       
        emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,req_off); emit_i32(0); /* rdi=&req */
        x_mov_r64_imm32(6,req_len); /* rsi=len */
        x_mov_r64_rbpN(2,-8);       /* rdx=fd */
        { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_send"); }

        x_mov_qword_rbpN_imm32(-40,0); /* total=0 */

        int loop_top1=code_len;
        /* remaining = (CAP-1) - total; stop if <= 0 */
        x_mov_r64_imm32(0,YS_TLS_RBUF_CAP-1);
        x_mov_r64_rbpN(1,-40);
        emit3(0x48,0x29,0xc8); /* rax -= rcx (remaining) */
        emit4(0x48,0x83,0xf8,0x00);
        int j_room_left=x_jg_rel32();
        int j_loop_end1=x_jmp_rel32();
        x_patch_here(j_room_left);
        x_mov_rbpN_r64(-104,0); /* stash remaining capacity separately from "n" */

        x_mov_r64_rbpN(7,-8); /* rdi=fd */
        emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,g_tls_rbuf_off); emit_i32(0); /* rsi=&rbuf */
        x_mov_r64_rbpN(0,-40); emit3(0x48,0x01,0xc6); /* rsi += total (append, don't overwrite) */
        x_mov_r64_rbpN(2,-104); /* rdx=remaining capacity */
        x_mov_r64_imm32(0,0); /* SYS_read */
        emit2(0x0f,0x05);
        /* rax = n, straight off the syscall -- save it before anything
           else touches rax */
        x_mov_rbpN_r64(-48,0);
        emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0 */
        int j_have_chunk1=x_jg_rel32();
        int j_loop_end1b=x_jmp_rel32();
        x_patch_here(j_have_chunk1);

        x_mov_r64_rbpN(0,-40); x_mov_r64_rbpN(1,-48);
        emit3(0x48,0x01,0xc8); /* rax = old_total + n */
        x_mov_rbpN_r64(-40,0);

        int jback1=x_jmp_rel32();
        patch_i32(jback1,(int32_t)(loop_top1-(jback1+4)));
        x_patch_here(j_loop_end1);
        x_patch_here(j_loop_end1b);

        x_mov_r64_rbpN(7,-8);
        { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }

        emit_http_decode_and_print();
        x_mov_r64_rbpN(0,-40);

        for(int i=0;i<nfail;i++) x_patch_here(fail_patches[i]);
        x_mov_rsp_rbp(); x_pop_rbp();
        return;
    }

   
    dynlink_need_library("libssl.so.3");
    int init_got=dynlink_import("OPENSSL_init_ssl");
    int method_got=dynlink_import("TLS_client_method");
    int ctxnew_got=dynlink_import("SSL_CTX_new");
    int sslnew_got=dynlink_import("SSL_new");
    int setfd_got=dynlink_import("SSL_set_fd");
    int sslconnect_got=dynlink_import("SSL_connect");
    int sslctrl_got=dynlink_import("SSL_ctrl");
    int sslwrite_got=dynlink_import("SSL_write");
    int sslread_got=dynlink_import("SSL_read");
    int ctxfree_got=dynlink_import("SSL_CTX_free");
    int sslfree_got=dynlink_import("SSL_free");
    int setverify_got=dynlink_import("SSL_CTX_set_verify");
    int ctxctrl_got=dynlink_import("SSL_CTX_ctrl");
    int setdefverify_got=dynlink_import("SSL_CTX_set_default_verify_paths");
    int set1host_got=dynlink_import("SSL_set1_host");
    int getverifyresult_got=dynlink_import("SSL_get_verify_result");

    x_mov_r64_imm32(7,0); x_mov_r64_imm32(6,0);
    x_call_got(init_got);

    x_call_got(method_got);
    emit3(0x48,0x89,0xc7);
    x_call_got(ctxnew_got);
    x_mov_rbpN_r64(-24,0);
    x_test_rax_rax();
    int j_ctx_ok=x_jnz_rel32();
    x_mov_r64_rbpN(7,-8); { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
    x_mov_rax_imm32(-1); x_mov_rbpN_r64(-40,0); fail_patches[nfail++]=x_jmp_rel32();
    x_patch_here(j_ctx_ok);

   
    x_mov_r64_rbpN(7,-24);
    x_mov_r64_imm32(6,1);               /* SSL_VERIFY_PEER */
    x_mov_r64_imm32(2,0);
    x_call_got(setverify_got);

    x_mov_r64_rbpN(7,-24);
    x_mov_r64_imm32(6,123);             /* SSL_CTRL_SET_MIN_PROTO_VERSION */
    x_mov_r64_imm32(2,0x0303);          /* TLS1_2_VERSION */
    x_mov_r64_imm32(1,0);
    x_call_got(ctxctrl_got);

    x_mov_r64_rbpN(7,-24);
    x_call_got(setdefverify_got);
    emit4(0x48,0x83,0xf8,0x01);
    int j_verifypaths_ok=x_jz_rel32();
    x_mov_r64_rbpN(7,-24); x_call_got(ctxfree_got);
    x_mov_r64_rbpN(7,-8); { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
    x_mov_rax_imm32(-1); x_mov_rbpN_r64(-40,0); fail_patches[nfail++]=x_jmp_rel32();
    x_patch_here(j_verifypaths_ok);

    x_mov_r64_rbpN(7,-24);
    x_call_got(sslnew_got);
    x_mov_rbpN_r64(-32,0);
    x_test_rax_rax();
    int j_ssl_ok=x_jnz_rel32();
    x_mov_r64_rbpN(7,-24); x_call_got(ctxfree_got);
    x_mov_r64_rbpN(7,-8); { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
    x_mov_rax_imm32(-1); x_mov_rbpN_r64(-40,0); fail_patches[nfail++]=x_jmp_rel32();
    x_patch_here(j_ssl_ok);

    if(!is_ipv6 && !is_ipv4){
        int host_off=data_add_str(host);
        x_mov_r64_rbpN(7,-32);
        x_mov_r64_imm32(6,55);
        x_mov_r64_imm32(2,0);
        emit3(0x48,0x8d,0x0d); add_reloc(RELOC_DATA,code_len,host_off); emit_i32(0);
        x_call_got(sslctrl_got);

        x_mov_r64_rbpN(7,-32);
        emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,host_off); emit_i32(0);
        x_call_got(set1host_got);
    }

    x_mov_r64_rbpN(7,-32);
    x_mov_r64_rbpN(6,-8);
    x_call_got(setfd_got);
    emit4(0x48,0x83,0xf8,0x01);
    int j_setfd_ok=x_jz_rel32();
    x_mov_r64_rbpN(7,-32); x_call_got(sslfree_got);
    x_mov_r64_rbpN(7,-24); x_call_got(ctxfree_got);
    x_mov_r64_rbpN(7,-8); { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
    x_mov_rax_imm32(-1); x_mov_rbpN_r64(-40,0); fail_patches[nfail++]=x_jmp_rel32();
    x_patch_here(j_setfd_ok);

    x_mov_r64_rbpN(7,-32);
    x_call_got(sslconnect_got);
    emit4(0x48,0x83,0xf8,0x01);
    int j_hs_ok=x_jz_rel32();
    x_mov_r64_rbpN(7,-32); x_call_got(sslfree_got);
    x_mov_r64_rbpN(7,-24); x_call_got(ctxfree_got);
    x_mov_r64_rbpN(7,-8); { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
    x_mov_rax_imm32(-1); x_mov_rbpN_r64(-40,0); fail_patches[nfail++]=x_jmp_rel32();
    x_patch_here(j_hs_ok);

    x_mov_r64_rbpN(7,-32);
    x_call_got(getverifyresult_got);
    x_test_rax_rax();
    int j_verify_ok=x_jz_rel32();
    x_mov_r64_rbpN(7,-32); x_call_got(sslfree_got);
    x_mov_r64_rbpN(7,-24); x_call_got(ctxfree_got);
    x_mov_r64_rbpN(7,-8); { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }
    x_mov_rax_imm32(-1); x_mov_rbpN_r64(-40,0); fail_patches[nfail++]=x_jmp_rel32();
    x_patch_here(j_verify_ok);

    x_mov_r64_rbpN(7,-32);
    emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,req_off); emit_i32(0);
    x_mov_r64_imm32(2,req_len);
    x_call_got(sslwrite_got);

   
    x_mov_qword_rbpN_imm32(-40,0); /* total=0 */

    int loop_top2=code_len;
    x_mov_r64_imm32(0,YS_TLS_RBUF_CAP-1);
    x_mov_r64_rbpN(1,-40);
    emit3(0x48,0x29,0xc8);
    emit4(0x48,0x83,0xf8,0x00);
    int j_room_left2=x_jg_rel32();
    int j_loop_end2=x_jmp_rel32();
    x_patch_here(j_room_left2);
    x_mov_rbpN_r64(-104,0); /* remaining capacity */

    x_mov_r64_rbpN(7,-32);
    emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,g_tls_rbuf_off); emit_i32(0);
    x_mov_r64_rbpN(0,-40); emit3(0x48,0x01,0xc6); /* rsi += total */
    x_mov_r64_rbpN(2,-104);
    x_call_got(sslread_got);
    emit4(0x48,0x83,0xf8,0x00);
    int j_have_chunk2=x_jg_rel32();
    int j_loop_end2b=x_jmp_rel32();
    x_patch_here(j_have_chunk2);
    x_mov_rbpN_r64(-16,0); /* n */

    x_mov_r64_rbpN(0,-40); x_mov_r64_rbpN(1,-16);
    emit3(0x48,0x01,0xc8); /* total += n */
    x_mov_rbpN_r64(-40,0);

    int jback2=x_jmp_rel32();
    patch_i32(jback2,(int32_t)(loop_top2-(jback2+4)));
    x_patch_here(j_loop_end2);
    x_patch_here(j_loop_end2b);

    emit_http_decode_and_print();

    x_mov_r64_rbpN(7,-32); x_call_got(sslfree_got);
    x_mov_r64_rbpN(7,-24); x_call_got(ctxfree_got);
    x_mov_r64_rbpN(7,-8); { int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close"); }

    for(int i=0;i<nfail;i++) x_patch_here(fail_patches[i]);
    x_mov_r64_rbpN(0,-40);
    x_mov_rsp_rbp(); x_pop_rbp();
}

/* Forward declarations -- both are used above their own
   definitions elsewhere in the normal compile_expr flow. */
static void compile_expr(Node *n);

static int compile_net_call(Node *n, const char *fn, int is_y_net, int is_y_http, int is_y_db){
        if(is_y_net && strcmp(fn,"connect")==0){
            int base=n->left?1:0;
            Node *ip_arg=(n->argc>base)?n->args[base]:NULL;
            Node *port_arg=(n->argc>base+1)?n->args[base+1]:NULL;

            uint8_t ip6buf[16];
            int is_ipv6 = ip_arg && ip_arg->kind==ND_STR &&
                          is_ipv6_literal(ip_arg->sval) &&
                          parse_ipv6_literal(ip_arg->sval, ip6buf);
            if(is_ipv6){
                int off = data_add_bytes(ip6buf, 16);
                if(port_arg) compile_expr(port_arg); else x_mov_rax_imm32(0);
                emit1(0x50); /* push rax (port) */
                emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,off); emit_i32(0); /* lea rdi,[rip+off] */
                emit1(0x5e); /* pop rsi (port) -- connect6 is (rdi=addr_ptr, rsi=port), no length arg needed */
                int p=x_call_unresolved(); add_call_patch(p,"__ys_net_connect6");
                return 1;
            }

            int is_hostname = ip_arg && ip_arg->kind==ND_STR && !is_ipv4_literal(ip_arg->sval);
            if(is_hostname){
                uint8_t qbuf[512], qbuf6[512];
                int qlen = build_dns_query(ip_arg->sval, qbuf);
                int qlen6 = build_dns_query_aaaa(ip_arg->sval, qbuf6);
                int off = data_add_bytes(qbuf, qlen);
                int off6 = data_add_bytes(qbuf6, qlen6);

                if(port_arg) compile_expr(port_arg); else x_mov_rax_imm32(0);
                emit1(0x50);

                /* try A (IPv4) first */
                emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,off); emit_i32(0); /* rdi = &a_query */
                x_mov_rax_imm32(qlen); emit3(0x48,0x89,0xc6); /* rsi = qlen */
                emit4(0x48,0x8b,0x14,0x24); /* mov rdx,[rsp] (peek port, stack untouched) */
                int pA=x_call_unresolved(); add_call_patch(pA,"__ys_net_connect_host");
                emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0 */
                int j_a_ok = x_jge_rel32(); /* rax>=0 -> got a fd, skip AAAA entirely */

                /* no usable A record (-1) -> fall back to AAAA (IPv6) */
                emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,off6); emit_i32(0); /* rdi = &aaaa_query */
                x_mov_rax_imm32(qlen6); emit3(0x48,0x89,0xc6); /* rsi = qlen6 */
                emit4(0x48,0x8b,0x14,0x24); /* mov rdx,[rsp] (peek port again) */
                int p6=x_call_unresolved(); add_call_patch(p6,"__ys_net_connect_host6");
               

                x_patch_here(j_a_ok);
                emit4(0x48,0x83,0xc4,0x08); /* add rsp,8 (discard the pushed port) */
                return 1;
            }
            int off, len;
            if(ip_arg && ip_arg->kind==ND_STR){
                off=data_add_str(ip_arg->sval); len=ystrlen(ip_arg->sval);
            } else { off=data_add_str(""); len=0; } /* unsupported shape: fails to connect cleanly rather than miscompiling */
            if(port_arg) compile_expr(port_arg); else x_mov_rax_imm32(0);
            emit1(0x50); /* push rax (port) */
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,off); emit_i32(0); /* lea rdi,[rip+off] */
            x_mov_rax_imm32(len); emit3(0x48,0x89,0xc6); /* mov rsi,rax (len) */
            emit1(0x5a); /* pop rdx (port) */
            int p=x_call_unresolved();
            add_call_patch(p,"__ys_net_connect");
            return 1;
        }
        /* y.net.send(sock, data) -> bytes written or -1. data MUST be a
           string literal, same reasoning as connect's ip above. */
        if(is_y_net && strcmp(fn,"send")==0){
            int base=n->left?1:0;
            Node *sock_arg=(n->argc>base)?n->args[base]:NULL;
            Node *data_arg=(n->argc>base+1)?n->args[base+1]:NULL;
            int off, len;
            if(data_arg && data_arg->kind==ND_STR){ off=data_add_str(data_arg->sval); len=ystrlen(data_arg->sval); }
            else { off=data_add_str(""); len=0; }
            if(sock_arg) compile_expr(sock_arg); else x_mov_rax_imm32(-1);
            emit1(0x50); /* push rax (fd) */
            emit3(0x48,0x8d,0x3d); add_reloc(RELOC_DATA,code_len,off); emit_i32(0); /* lea rdi,[rip+off] */
            x_mov_rax_imm32(len); emit3(0x48,0x89,0xc6); /* mov rsi,rax (len) */
            emit1(0x5a); /* pop rdx (fd) */
            int p=x_call_unresolved(); add_call_patch(p,"__ys_net_send");
            return 1;
        }
       
        if(is_y_net && strcmp(fn,"recv_print")==0){
            int base=n->left?1:0;
            Node *sock_arg=(n->argc>base)?n->args[base]:NULL;
            Node *maxlen_arg=(n->argc>base+1)?n->args[base+1]:NULL;
            if(maxlen_arg) compile_expr(maxlen_arg); else x_mov_rax_imm32(1024);
            emit1(0x50); /* push rax (maxlen) */
            if(sock_arg) compile_expr(sock_arg); else x_mov_rax_imm32(-1);
            emit3(0x48,0x89,0xc7); /* mov rdi,rax (fd) */
            emit1(0x5e); /* pop rsi (maxlen) */
            int p=x_call_unresolved(); add_call_patch(p,"__ys_net_recv_print");
            return 1;
        }
        /* y.net.close(sock) */
        if(is_y_net && strcmp(fn,"close")==0){
            int base=n->left?1:0;
            Node *sock_arg=(n->argc>base)?n->args[base]:NULL;
            if(sock_arg){ compile_expr(sock_arg); x_arg1_from_rax(); }
            int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close");
            return 1;
        }
        /* y.net.listen(port) -> fd or -1 */
        if(is_y_net && strcmp(fn,"listen")==0){
            int base=n->left?1:0;
            Node *port_arg=(n->argc>base)?n->args[base]:NULL;
            if(port_arg){ compile_expr(port_arg); x_arg1_from_rax(); } else { x_mov_rax_imm32(0); x_arg1_from_rax(); }
            int p=x_call_unresolved(); add_call_patch(p,"__ys_net_listen");
            return 1;
        }
        /* y.net.accept(server_sock) -> fd or -1 */
        if(is_y_net && strcmp(fn,"accept")==0){
            int base=n->left?1:0;
            Node *sock_arg=(n->argc>base)?n->args[base]:NULL;
            if(sock_arg){ compile_expr(sock_arg); x_arg1_from_rax(); } else { x_mov_rax_imm32(-1); x_arg1_from_rax(); }
            int p=x_call_unresolved(); add_call_patch(p,"__ys_net_accept");
            return 1;
        }
        /* y.net.udp_socket() -> fd or -1 */
        if(is_y_net && strcmp(fn,"udp_socket")==0){
            int p=x_call_unresolved(); add_call_patch(p,"__ys_net_udp_socket");
            return 1;
        }
        /* y.net.udp_bind(port) -> fd or -1 */
        if(is_y_net && strcmp(fn,"udp_bind")==0){
            int base=n->left?1:0;
            Node *port_arg=(n->argc>base)?n->args[base]:NULL;
            if(port_arg){ compile_expr(port_arg); x_arg1_from_rax(); } else { x_mov_rax_imm32(0); x_arg1_from_rax(); }
            int p=x_call_unresolved(); add_call_patch(p,"__ys_net_udp_bind");
            return 1;
        }
       
       
        if(is_y_net && strcmp(fn,"udp_send")==0){
            int base=n->left?1:0;
            Node *sock_arg=(n->argc>base)?n->args[base]:NULL;
            Node *host_arg=(n->argc>base+1)?n->args[base+1]:NULL;
            Node *port_arg=(n->argc>base+2)?n->args[base+2]:NULL;
            Node *data_arg=(n->argc>base+3)?n->args[base+3]:NULL;

            int doff,dlen;
            if(data_arg && data_arg->kind==ND_STR){ doff=data_add_str(data_arg->sval); dlen=ystrlen(data_arg->sval); }
            else { doff=data_add_str(""); dlen=0; }

            int is_hostname = host_arg && host_arg->kind==ND_STR && !is_ipv4_literal(host_arg->sval);
            if(is_hostname){
                uint8_t qbuf[512]; int qlen=build_dns_query(host_arg->sval,qbuf);
                int qoff=data_add_bytes(qbuf,qlen);

                x_mov_rax_imm32(dlen); emit1(0x50);                  /* push data_len */
                emit3(0x48,0x8d,0x05); add_reloc(RELOC_DATA,code_len,doff); emit_i32(0); emit1(0x50); /* push data_ptr */
                if(sock_arg) compile_expr(sock_arg); else x_mov_rax_imm32(-1);
                emit1(0x50);                                          /* push sock */
                if(port_arg) compile_expr(port_arg); else x_mov_rax_imm32(0);
                emit1(0x50);                                          /* push port */
                x_mov_rax_imm32(qlen); emit1(0x50);                   /* push query_len */
                emit3(0x48,0x8d,0x05); add_reloc(RELOC_DATA,code_len,qoff); emit_i32(0); emit1(0x50); /* push query_ptr */

                emit1(0x5f); /* pop rdi = query_ptr */
                emit1(0x5e); /* pop rsi = query_len */
                emit1(0x5a); /* pop rdx = port */
                emit1(0x59); /* pop rcx = sock */
                emit2(0x41,0x58); /* pop r8 = data_ptr */
                emit2(0x41,0x59); /* pop r9 = data_len */
                int p=x_call_unresolved(); add_call_patch(p,"__ys_net_udp_send_host");
                return 1;
            }

            int hoff,hlen;
            if(host_arg && host_arg->kind==ND_STR){ hoff=data_add_str(host_arg->sval); hlen=ystrlen(host_arg->sval); }
            else { hoff=data_add_str(""); hlen=0; }

            x_mov_rax_imm32(dlen); emit1(0x50);                  /* push data_len */
            emit3(0x48,0x8d,0x05); add_reloc(RELOC_DATA,code_len,doff); emit_i32(0); emit1(0x50); /* push data_ptr */
            if(port_arg) compile_expr(port_arg); else x_mov_rax_imm32(0);
            emit1(0x50);                                          /* push port */
            x_mov_rax_imm32(hlen); emit1(0x50);                   /* push host_len */
            emit3(0x48,0x8d,0x05); add_reloc(RELOC_DATA,code_len,hoff); emit_i32(0); emit1(0x50); /* push host_ptr */
            if(sock_arg) compile_expr(sock_arg); else x_mov_rax_imm32(-1);
            emit1(0x50);                                          /* push sock */

            emit1(0x5f); /* pop rdi = sock */
            emit1(0x5e); /* pop rsi = host_ptr */
            emit1(0x5a); /* pop rdx = host_len */
            emit1(0x59); /* pop rcx = port */
            emit2(0x41,0x58); /* pop r8 = data_ptr */
            emit2(0x41,0x59); /* pop r9 = data_len */
            int p=x_call_unresolved(); add_call_patch(p,"__ys_net_udp_send");
            return 1;
        }
       
        if(is_y_net && strcmp(fn,"udp_recv_print")==0){
            int base=n->left?1:0;
            Node *sock_arg=(n->argc>base)?n->args[base]:NULL;
            Node *maxlen_arg=(n->argc>base+1)?n->args[base+1]:NULL;
            if(maxlen_arg) compile_expr(maxlen_arg); else x_mov_rax_imm32(1024);
            emit1(0x50); /* push maxlen */
            if(sock_arg) compile_expr(sock_arg); else x_mov_rax_imm32(-1);
            emit3(0x48,0x89,0xc7); /* mov rdi,rax (sock) */
            emit1(0x5e); /* pop rsi (maxlen) */
            int p=x_call_unresolved(); add_call_patch(p,"__ys_net_udp_recv_print");
            return 1;
        }
       
        if(is_y_net && strcmp(fn,"udp_recv_reply_print")==0){
            int base=n->left?1:0;
            Node *sock_arg=(n->argc>base)?n->args[base]:NULL;
            Node *maxlen_arg=(n->argc>base+1)?n->args[base+1]:NULL;
            Node *reply_arg=(n->argc>base+2)?n->args[base+2]:NULL;

            int roff,rlen;
            if(reply_arg && reply_arg->kind==ND_STR){ roff=data_add_str(reply_arg->sval); rlen=ystrlen(reply_arg->sval); }
            else { roff=data_add_str(""); rlen=0; }

            x_mov_rax_imm32(rlen); emit1(0x50);                  /* push reply_len */
            emit3(0x48,0x8d,0x05); add_reloc(RELOC_DATA,code_len,roff); emit_i32(0); emit1(0x50); /* push reply_ptr */
            if(maxlen_arg) compile_expr(maxlen_arg); else x_mov_rax_imm32(1024);
            emit1(0x50);                                          /* push maxlen */
            if(sock_arg) compile_expr(sock_arg); else x_mov_rax_imm32(-1);
            emit1(0x50);                                          /* push sock */

            emit1(0x5f); /* pop rdi = sock */
            emit1(0x5e); /* pop rsi = maxlen */
            emit1(0x5a); /* pop rdx = reply_ptr */
            emit1(0x59); /* pop rcx = reply_len */
            int p=x_call_unresolved(); add_call_patch(p,"__ys_net_udp_recv_reply_print");
            return 1;
        }
       
        if(is_y_net && strcmp(fn,"udp_close")==0){
            int base=n->left?1:0;
            Node *sock_arg=(n->argc>base)?n->args[base]:NULL;
            if(sock_arg){ compile_expr(sock_arg); x_arg1_from_rax(); }
            int p=x_call_unresolved(); add_call_patch(p,"__ys_net_close");
            return 1;
        }
       
       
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
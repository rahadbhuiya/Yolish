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


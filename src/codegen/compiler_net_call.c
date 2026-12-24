static int compile_net_call(Node *n, const char *fn, int is_y_net, int is_y_http, int is_y_db) {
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
       
       
    if (is_y_db && compile_net_db_call(n, fn, is_y_db)) return 1;
    if (compile_net_tls_http_call(n, fn, is_y_net, is_y_http)) return 1;
    return 0;
}

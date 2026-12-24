static void emit_net_linux_udp(void) {
       
        sym_define("__ys_net_send",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x89,0xf8); /* mov rax,rdi (buf) */
            emit3(0x48,0x89,0xd7); /* mov rdi,rdx (fd) */
            emit3(0x48,0x89,0xf2); /* mov rdx,rsi (len) */
            emit3(0x48,0x89,0xc6); /* mov rsi,rax (buf) */
            x_mov_r64_imm32(0,1); /* SYS_write */
            emit2(0x0f,0x05);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
        sym_define("__ys_net_recv_print",code_len);
        {
            int recvbuf_off=data_len;
            static const int RECVBUF_CAP=4096;
            for(int i=0;i<RECVBUF_CAP;i++) data_buf[data_len++]=0;

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x83,0xec); emit1(0x10); /* sub rsp,16 */
            x_mov_rbpN_r64(-8,7);  /* [rbp-8]=fd */
            /* clamp maxlen to RECVBUF_CAP */
            emit3(0x48,0x81,0xfe); emit_i32(RECVBUF_CAP); /* cmp rsi, RECVBUF_CAP */
            int j_ok=x_jl_rel32();
            x_mov_r64_imm32(6,RECVBUF_CAP); /* rsi = RECVBUF_CAP */
            x_patch_here(j_ok);
            x_mov_rbpN_r64(-16,6); /* [rbp-16]=maxlen (clamped) */

            /* read(fd, recvbuf, maxlen) */
            x_mov_r64_rbpN(7,-8);  /* rdi=fd */
            emit3(0x48,0x8d,0x35); /* lea rsi,[rip+recvbuf] */
            add_reloc(RELOC_DATA,code_len,recvbuf_off); emit_i32(0);
            x_mov_r64_rbpN(2,-16); /* rdx=maxlen */
            x_mov_r64_imm32(0,0);  /* SYS_read */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0 */
            int j_nowrite=x_jle_rel32(); /* n<=0: nothing to print */
            x_mov_rbpN_r64(-16,0); /* [rbp-16] = n (bytes actually read) */

            /* write(1, recvbuf, n) */
            x_mov_r64_imm32(7,1); /* fd=1 */
            emit3(0x48,0x8d,0x35); /* lea rsi,[rip+recvbuf] */
            add_reloc(RELOC_DATA,code_len,recvbuf_off); emit_i32(0);
            x_mov_r64_rbpN(2,-16); /* rdx=n */
            x_mov_r64_imm32(0,1);  /* SYS_write */
            emit2(0x0f,0x05);
            x_mov_r64_rbpN(0,-16); /* rax = n (return the byte count, not write()'s retval) */

            x_patch_here(j_nowrite);
            emit3(0x48,0x83,0xc4); emit1(0x10); /* add rsp,16 */
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

        /* __ys_net_close(rdi=fd) */
        sym_define("__ys_net_close",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            x_mov_r64_imm32(0,3); /* SYS_close */
            emit2(0x0f,0x05);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
        sym_define("__ys_net_listen",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(64); /* sub rsp,64 */
            x_mov_rbpN_r64(-8,7); /* [rbp-8]=port */

            x_mov_r64_imm32(7,2); x_mov_r64_imm32(6,1); x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,41); /* SYS_socket */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j_fail1=x_jl_rel32();
            x_mov_rbpN_r64(-16,0); /* [rbp-16]=fd */

           
            x_mov_qword_rbpN_imm32(-24,1); /* [rbp-24] = optval = 1 */
            x_mov_r64_rbpN(7,-16);         /* rdi=fd */
            x_mov_r64_imm32(6,1);          /* rsi=SOL_SOCKET */
            x_mov_r64_imm32(2,2);          /* rdx=SO_REUSEADDR */
            x_lea_r10_rbpN(-24);           /* r10=&optval */
            x_mov_r8d_imm32(4);            /* r8=optlen */
            x_mov_r64_imm32(0,54);         /* rax=SYS_setsockopt */
            emit2(0x0f,0x05);

            /* sockaddr_in at [rbp-48]: AF_INET, htons(port), INADDR_ANY, zero */
            x_lea_r64_rbpN(3,-48);
            emit4(0x66,0xc7,0x03,0x02); emit1(0x00); /* mov word [rbx],2 */
            x_mov_r64_rbpN(0,-8);
            emit2(0x86,0xc4); /* xchg al,ah (htons) */
            emit4(0x66,0x89,0x43,0x02); /* mov word [rbx+2],ax */
            emit3(0x48,0xc7,0x43); emit1(0x04); emit_i32(0); /* mov qword [rbx+4],0 — zeros sin_addr (4B) + overlaps into sin_zero's first 4B, harmless since the next instruction zeros that whole range again */
            emit3(0x48,0xc7,0x43); emit1(0x08); emit_i32(0); /* mov qword [rbx+8],0 (sin_zero) */

            x_mov_r64_rbpN(7,-16); /* rdi=fd */
            x_lea_r64_rbpN(6,-48); /* rsi=&addr */
            x_mov_r64_imm32(2,16); /* rdx=16 */
            x_mov_r64_imm32(0,49); /* SYS_bind */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j_fail2=x_jl_rel32();

            x_mov_r64_rbpN(7,-16); /* rdi=fd */
            x_mov_r64_imm32(6,128); /* rsi=backlog */
            x_mov_r64_imm32(0,50); /* SYS_listen */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j_fail3=x_jl_rel32();

            x_mov_r64_rbpN(0,-16); /* return fd */
            int j_done1=x_jmp_rel32();

            x_patch_here(j_fail2);
            x_patch_here(j_fail3);
            x_mov_r64_rbpN(7,-16);
            x_mov_r64_imm32(0,3); /* SYS_close */
            emit2(0x0f,0x05);
            x_mov_r64_imm32(0,-1);
            int j_done2=x_jmp_rel32();

            x_patch_here(j_fail1);
            x_mov_r64_imm32(0,-1);

            x_patch_here(j_done1);
            x_patch_here(j_done2);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

        /* __ys_net_accept(rdi=server_fd) -> rax=client fd or -1 */
        sym_define("__ys_net_accept",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            x_mov_r64_imm32(6,0); /* rsi=NULL */
            x_mov_r64_imm32(2,0); /* rdx=NULL */
            x_mov_r64_imm32(0,43); /* SYS_accept */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j_ok=x_jge_rel32();
            x_mov_r64_imm32(0,-1);
            x_patch_here(j_ok);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
        sym_define("__ys_net_udp_socket",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            x_mov_r64_imm32(7,2); x_mov_r64_imm32(6,2); x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,41); /* SYS_socket(AF_INET,SOCK_DGRAM,0) */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j_ok=x_jge_rel32();
            x_mov_r64_imm32(0,-1);
            x_patch_here(j_ok);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
        sym_define("__ys_net_udp_bind",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(64); /* sub rsp,64 */
            x_mov_rbpN_r64(-8,7); /* [rbp-8]=port */

            x_mov_r64_imm32(7,2); x_mov_r64_imm32(6,2); x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,41); /* SYS_socket(AF_INET,SOCK_DGRAM,0) */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j_fail1=x_jl_rel32();
            x_mov_rbpN_r64(-16,0); /* [rbp-16]=fd */

            x_mov_qword_rbpN_imm32(-24,1); /* optval=1 */
            x_mov_r64_rbpN(7,-16);
            x_mov_r64_imm32(6,1);  /* SOL_SOCKET */
            x_mov_r64_imm32(2,2);  /* SO_REUSEADDR */
            x_lea_r10_rbpN(-24);
            x_mov_r8d_imm32(4);
            x_mov_r64_imm32(0,54); /* SYS_setsockopt */
            emit2(0x0f,0x05);

            x_lea_r64_rbpN(3,-48); /* sockaddr_in: AF_INET, htons(port), INADDR_ANY, zero */
            emit4(0x66,0xc7,0x03,0x02); emit1(0x00);
            x_mov_r64_rbpN(0,-8);
            emit2(0x86,0xc4);
            emit4(0x66,0x89,0x43,0x02);
            emit3(0x48,0xc7,0x43); emit1(0x04); emit_i32(0);
            emit3(0x48,0xc7,0x43); emit1(0x08); emit_i32(0);

            x_mov_r64_rbpN(7,-16);
            x_lea_r64_rbpN(6,-48);
            x_mov_r64_imm32(2,16);
            x_mov_r64_imm32(0,49); /* SYS_bind */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j_fail2=x_jl_rel32();

            x_mov_r64_rbpN(0,-16);
            int j_done1=x_jmp_rel32();

            x_patch_here(j_fail2);
            x_mov_r64_rbpN(7,-16);
            x_mov_r64_imm32(0,3);
            emit2(0x0f,0x05);
            x_mov_r64_imm32(0,-1);
            int j_done2=x_jmp_rel32();

            x_patch_here(j_fail1);
            x_mov_r64_imm32(0,-1);

            x_patch_here(j_done1);
            x_patch_here(j_done2);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
        sym_define("__ys_net_udp_send",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(96); /* sub rsp,96 */

            x_mov_rbpN_r64(-8,7);   /* sock */
            x_mov_rbpN_r64(-16,6);  /* host cur-ptr (mutated during parse) */
            x_mov_r64_rbpN(0,-16);
            emit3(0x48,0x01,0xd0);  /* rax += rdx (host_len) */
            x_mov_rbpN_r64(-24,0);  /* host end ptr */
            x_mov_rbpN_r64(-32,1);  /* port */
            emit3(0x4c,0x89,0xc0);  /* mov rax,r8 */
            x_mov_rbpN_r64(-40,0);  /* data_ptr */
            emit3(0x4c,0x89,0xc8);  /* mov rax,r9 */
            x_mov_rbpN_r64(-48,0);  /* data_len */

            x_mov_qword_rbpN_imm32(-56,0); /* octet accumulator */
            x_mov_qword_rbpN_imm32(-64,0); /* octet_idx */

            int uloop_start=code_len;
            x_mov_r64_rbpN(0,-16);
            x_mov_r64_rbpN(1,-24);
            emit3(0x48,0x39,0xc8);
            int ju_loop_end=x_jge_rel32();

            x_mov_r64_rbpN(2,-16);
            emit3(0x0f,0xb6,0x02);  /* movzx eax,byte[rdx] */
            emit2(0x3c,0x2e);
            int ju_digit=x_jnz_rel32();

            x_mov_r64_rbpN(1,-64);
            x_mov_r64_rbpN(2,-56);
            x_lea_r64_rbpN(3,-72);  /* &ipbuf */
            emit3(0x88,0x14,0x0b);
            emit3(0x48,0xff,0x45); emit1((uint8_t)-64);
            x_mov_qword_rbpN_imm32(-56,0);
            int ju_next1=x_jmp_rel32();

            x_patch_here(ju_digit);
            emit2(0x2c,0x30);
            emit3(0x0f,0xb6,0xc0);
            x_mov_r64_rbpN(2,-56);
            emit4(0x48,0x6b,0xd2,0x0a);
            emit3(0x48,0x01,0xc2);
            x_mov_rbpN_r64(-56,2);

            x_patch_here(ju_next1);
            emit3(0x48,0xff,0x45); emit1((uint8_t)-16);
            int ju_back=x_jmp_rel32();
            patch_i32(ju_back,(int32_t)(uloop_start-(ju_back+4)));

            x_patch_here(ju_loop_end);
            x_mov_r64_rbpN(1,-64);
            x_mov_r64_rbpN(2,-56);
            x_lea_r64_rbpN(3,-72);
            emit3(0x88,0x14,0x0b);

            x_lea_r64_rbpN(3,-88); /* sockaddr_in */
            emit4(0x66,0xc7,0x03,0x02); emit1(0x00);
            x_mov_r64_rbpN(0,-32); /* port */
            emit2(0x86,0xc4);
            emit4(0x66,0x89,0x43,0x02);
            x_lea_r64_rbpN(1,-72);
            emit2(0x8b,0x01);
            emit3(0x89,0x43,0x04);
            emit3(0x48,0xc7,0x43); emit1(0x08); emit_i32(0);

            /* sendto(sock, data_ptr, data_len, 0, &sockaddr, 16) */
            x_mov_r64_rbpN(7,-8);
            x_mov_r64_rbpN(6,-40);
            x_mov_r64_rbpN(2,-48);
            x_mov_r10d_imm32(0);
            x_lea_r8_rbpN32(-88);
            x_mov_r9d_imm32(16);
            x_mov_r64_imm32(0,44); /* SYS_sendto */
            emit2(0x0f,0x05);
            /* rax already holds bytes sent (or -1) — correct return value */
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
        sym_define("__ys_net_udp_send_host",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(976); /* sub rsp,976 */

            x_mov_rbpN32_r64(-8,7);   /* query ptr */
            x_mov_rbpN32_r64(-16,6);  /* query len */
            x_mov_rbpN32_r64(-24,2);  /* port */
            x_mov_rbpN32_r64(-952,1); /* sock */
           
            emit3(0x4c,0x89,0xc0);   /* mov rax,r8 */
            x_mov_rbpN32_r64(-960,0); /* data_ptr */
            emit3(0x4c,0x89,0xc8);   /* mov rax,r9 */
            x_mov_rbpN32_r64(-968,0); /* data_len */

            /* resolver_ip defaults to 8.8.8.8 */
            x_mov_r64_imm32(0,8); x_mov_byte_rbpN32_al(-32);
            x_mov_r64_imm32(0,8); x_mov_byte_rbpN32_al(-31);
            x_mov_r64_imm32(0,8); x_mov_byte_rbpN32_al(-30);
            x_mov_r64_imm32(0,8); x_mov_byte_rbpN32_al(-29);

           
            int resolv_path_off = data_add_str("/etc/resolv.conf");
            x_lea_arg1_data(resolv_path_off);
            x_mov_r64_imm32(6,0);
            x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,2); /* SYS_open */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j_conf_open_fail = x_jl_rel32();
            x_mov_rbpN32_r64(-48,0);

            x_mov_r64_rbpN32(7,-48);
            x_lea_r64_rbpN32(6,-432);
            x_mov_r64_imm32(2,255);
            x_mov_r64_imm32(0,0); /* SYS_read */
            emit2(0x0f,0x05);
            x_mov_rbpN32_r64(-56,0);

            x_mov_r64_rbpN32(7,-48);
            x_mov_r64_imm32(0,3); /* SYS_close */
            emit2(0x0f,0x05);

            x_mov_r64_rbpN32(0,-56);
            emit4(0x48,0x83,0xf8,0x00);
            int j_bytesread_le0 = x_jle_rel32();

            x_mov_qword_rbpN32_imm32(-88,0);
            int search_loop = code_len;
            x_mov_r64_rbpN32(0,-88);
            x_mov_r64_rbpN32(1,-56);
            emit4(0x48,0x83,0xe9,0x0b);
            emit3(0x48,0x39,0xc8);
            int j_search_end = x_jge_rel32();

            x_lea_r64_rbpN32(3,-432);
            x_mov_r64_rbpN32(0,-88);
            emit3(0x48,0x01,0xc3);

            int needle_off = data_add_str("nameserver ");
            emit3(0x48,0x8d,0x35);
            add_reloc(RELOC_DATA,code_len,needle_off); emit_i32(0);

            x_mov_r64_imm32(1,0);
            int cmp_loop = code_len;
            emit4(0x48,0x83,0xf9,0x0b);
            int j_cmp_done = x_jge_rel32();
            x_mov_al_rbx_idx(1);
            emit3(0x8a,0x14,0x0e);
            emit2(0x38,0xd0);
            int j_byte_ne = x_jnz_rel32();
            emit3(0x48,0xff,0xc1);
            int j_cmp_back = x_jmp_rel32();
            patch_i32(j_cmp_back,(int32_t)(cmp_loop-(j_cmp_back+4)));

            x_patch_here(j_byte_ne);
            x_mov_r64_rbpN32(0,-88);
            emit3(0x48,0xff,0xc0);
            x_mov_rbpN32_r64(-88,0);
            int j_search_back = x_jmp_rel32();
            patch_i32(j_search_back,(int32_t)(search_loop-(j_search_back+4)));

            x_patch_here(j_cmp_done);
            emit3(0x48,0x8d,0x4b); emit1(0x0b);

            x_mov_qword_rbpN32_imm32(-72,0);
            x_mov_qword_rbpN32_imm32(-80,0);

            int parse_ip_loop = code_len;
            x_lea_r64_rbpN32(2,-432);
            x_mov_r64_rbpN32(0,-56);
            emit3(0x48,0x01,0xc2);
            emit3(0x48,0x39,0xd1);
            int j_parse_ip_ge = x_jge_rel32();
            emit3(0x0f,0xb6,0x01);
            emit2(0x3c,0x2e);
            int j_not_dot = x_jnz_rel32();

            x_mov_r64_rbpN32(0,-80);
            x_lea_r64_rbpN32(3,-32);
            x_mov_r64_rbpN32(2,-72);
            x_mov_rbx_idx_dl(0);
            x_mov_r64_rbpN32(0,-80);
            emit3(0x48,0xff,0xc0);
            x_mov_rbpN32_r64(-80,0);
            x_mov_qword_rbpN32_imm32(-72,0);
            int j_to_next1 = x_jmp_rel32();

            x_patch_here(j_not_dot);
            emit2(0x3c,0x30);
            int j_lt0 = x_jl_rel32();
            emit2(0x3c,0x39);
            int j_gt9 = x_jg_rel32();
            emit2(0x2c,0x30);
            emit3(0x0f,0xb6,0xc0);
            x_mov_r64_rbpN32(2,-72);
            emit4(0x48,0x6b,0xd2,0x0a);
            emit3(0x48,0x01,0xc2);
            x_mov_rbpN32_r64(-72,2);

            x_patch_here(j_to_next1);
            emit3(0x48,0xff,0xc1);
            int j_parse_back = x_jmp_rel32();
            patch_i32(j_parse_back,(int32_t)(parse_ip_loop-(j_parse_back+4)));

            x_patch_here(j_parse_ip_ge);
            x_patch_here(j_lt0);
            x_patch_here(j_gt9);

            x_mov_r64_rbpN32(0,-80);
            emit4(0x48,0x83,0xf8,0x03);
            int j_bad_octetcount = x_jnz_rel32();
            x_lea_r64_rbpN32(3,-32);
            x_mov_r64_rbpN32(2,-72);
            x_mov_rbx_idx_dl(0);
            x_patch_here(j_bad_octetcount);

            x_patch_here(j_conf_open_fail);
            x_patch_here(j_bytesread_le0);
            x_patch_here(j_search_end);

           
            x_mov_r64_imm32(7,2);
            x_mov_r64_imm32(6,2);
            x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,41); /* SYS_socket */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j_udp_fail = x_jl_rel32();
            x_mov_rbpN32_r64(-40,0);

            x_mov_qword_rbpN32_imm32(-128,3);
            x_mov_qword_rbpN32_imm32(-120,0);
            x_mov_r64_rbpN32(7,-40);
            x_mov_r64_imm32(6,1);
            x_mov_r64_imm32(2,20);
            x_lea_r10_rbpN32(-128);
            x_mov_r8d_imm32(16);
            x_mov_r64_imm32(0,54); /* SYS_setsockopt */
            emit2(0x0f,0x05);

            x_lea_r64_rbpN32(3,-144);
            emit4(0x66,0xc7,0x03,0x02); emit1(0x00);
            x_mov_r64_imm32(0,53);
            emit2(0x86,0xc4);
            emit4(0x66,0x89,0x43,0x02);
            x_mov_r64_rbpN32(0,-32);
            emit3(0x89,0x43,0x04);
            emit3(0x48,0xc7,0x43); emit1(0x08); emit_i32(0);

            x_mov_r64_rbpN32(7,-40);
            x_mov_r64_rbpN32(6,-8);
            x_mov_r64_rbpN32(2,-16);
            x_mov_r10d_imm32(0);
            x_lea_r8_rbpN32(-144);
            x_mov_r9d_imm32(16);
            x_mov_r64_imm32(0,44); /* SYS_sendto (query, to resolver) */
            emit2(0x0f,0x05);

            x_mov_r64_rbpN32(7,-40);
            x_lea_r64_rbpN32(6,-944);
            x_mov_r64_imm32(2,512);
            x_mov_r10d_imm32(0);
            x_mov_r8d_imm32(0);
            x_mov_r9d_imm32(0);
            x_mov_r64_imm32(0,45); /* SYS_recvfrom (response, from resolver) */
            emit2(0x0f,0x05);
            x_mov_rbpN32_r64(-64,0);

            x_mov_r64_rbpN32(7,-40);
            x_mov_r64_imm32(0,3);
            emit2(0x0f,0x05);

            x_mov_r64_rbpN32(0,-64);
            emit4(0x48,0x83,0xf8,0x00);
            int j_recv_fail = x_jle_rel32();

           
            x_mov_qword_rbpN32_imm32(-72,12);
            int qname_loop = code_len;
            x_mov_r64_rbpN32(0,-72);
            x_mov_r64_rbpN32(1,-64);
            emit3(0x48,0x39,0xc8);
            int j_qname_oob = x_jge_rel32();
            x_lea_r64_rbpN32(3,-944);
            x_mov_r64_rbpN32(0,-72);
            x_mov_al_rbx_idx(0);
            emit2(0x84,0xc0);
            int j_qname_end = x_jz_rel32();
            emit3(0x0f,0xb6,0xc0);
            emit3(0x48,0xff,0xc0);
            x_mov_r64_rbpN32(1,-72);
            emit3(0x48,0x01,0xc8);
            x_mov_rbpN32_r64(-72,0);
            int j_qname_back = x_jmp_rel32();
            patch_i32(j_qname_back,(int32_t)(qname_loop-(j_qname_back+4)));

            x_patch_here(j_qname_oob);
            x_patch_here(j_qname_end);
            x_mov_r64_rbpN32(0,-72);
            emit4(0x48,0x83,0xc0,0x05);
            x_mov_rbpN32_r64(-72,0);

            x_lea_r64_rbpN32(3,-944);
            emit3(0x0f,0xb6,0x43); emit1(0x06);
            emit3(0x48,0xc1,0xe0); emit1(0x08);
            x_mov_rbpN32_r64(-80,0);
            emit3(0x0f,0xb6,0x43); emit1(0x07);
            x_mov_r64_rbpN32(1,-80);
            emit3(0x48,0x01,0xc8);
            x_mov_rbpN32_r64(-80,0); /* ancount */

            x_mov_qword_rbpN32_imm32(-88,0); /* loop_i = 0 */

           
            int rr_loop = code_len;
            x_mov_r64_rbpN32(0,-88);
            x_mov_r64_rbpN32(1,-80);
            emit3(0x48,0x39,0xc8);
            int j_rr_done1 = x_jge_rel32();
            x_mov_r64_rbpN32(0,-72);
            x_mov_r64_rbpN32(1,-64);
            emit3(0x48,0x39,0xc8);
            int j_rr_done2 = x_jge_rel32();

            x_lea_r64_rbpN32(3,-944);
            x_mov_r64_rbpN32(2,-72);
            x_mov_al_rbx_idx(2);
            emit2(0x24,0xc0);
            emit2(0x3c,0xc0);
            int j_not_ptr = x_jnz_rel32();
            x_mov_r64_rbpN32(0,-72);
            emit4(0x48,0x83,0xc0,0x02);
            x_mov_rbpN32_r64(-72,0);
            int j_name_done = x_jmp_rel32();

            x_patch_here(j_not_ptr);
            int name_walk_loop = code_len;
            x_lea_r64_rbpN32(3,-944);
            x_mov_r64_rbpN32(2,-72);
            x_mov_al_rbx_idx(2);
            emit2(0x84,0xc0);
            int j_name_walk_zero = x_jz_rel32();
            emit3(0x0f,0xb6,0xc0);
            emit3(0x48,0xff,0xc0);
            x_mov_r64_rbpN32(1,-72);
            emit3(0x48,0x01,0xc8);
            x_mov_rbpN32_r64(-72,0);
            int j_name_walk_back = x_jmp_rel32();
            patch_i32(j_name_walk_back,(int32_t)(name_walk_loop-(j_name_walk_back+4)));
            x_patch_here(j_name_walk_zero);
            x_mov_r64_rbpN32(0,-72);
            emit3(0x48,0xff,0xc0);
            x_mov_rbpN32_r64(-72,0);
            x_patch_here(j_name_done);

            x_mov_r64_rbpN32(0,-72);
            x_lea_r64_rbpN32(3,-944);
            emit3(0x48,0x89,0xda);
            emit3(0x48,0x01,0xc2);

            emit2(0x8a,0x02);
            emit3(0x0f,0xb6,0xc0);
            emit3(0x48,0xc1,0xe0); emit1(0x08);
            x_mov_rbpN32_r64(-168,0);
            emit3(0x48,0xff,0xc2);
            emit2(0x8a,0x02);
            emit3(0x0f,0xb6,0xc0);
            x_mov_r64_rbpN32(1,-168);
            emit3(0x48,0x01,0xc8);
            x_mov_rbpN32_r64(-168,0); /* rr_type */
            emit3(0x48,0xff,0xc2);

            emit4(0x48,0x83,0xc2,0x06);

            emit2(0x8a,0x02);
            emit3(0x0f,0xb6,0xc0);
            emit3(0x48,0xc1,0xe0); emit1(0x08);
            x_mov_rbpN32_r64(-176,0);
            emit3(0x48,0xff,0xc2);
            emit2(0x8a,0x02);
            emit3(0x0f,0xb6,0xc0);
            x_mov_r64_rbpN32(1,-176);
            emit3(0x48,0x01,0xc8);
            x_mov_rbpN32_r64(-176,0); /* rr_rdlen */
            emit3(0x48,0xff,0xc2);

            emit3(0x48,0x89,0xd0);
            emit3(0x48,0x29,0xd8);
            x_mov_rbpN32_r64(-72,0); /* pos = RDATA start */

            x_mov_r64_rbpN32(0,-168);
            emit4(0x48,0x83,0xf8,0x01); /* rr_type==1 (A)? */
            int j_type_no = x_jnz_rel32();
            x_mov_r64_rbpN32(0,-176);
            emit4(0x48,0x83,0xf8,0x04); /* rr_rdlen==4? */
            int j_rdlen_no = x_jnz_rel32();

            /* found an A record: grab its 4 IP bytes and stop looking */
            x_lea_r64_rbpN32(1,-104);
            emit2(0x8b,0x02); /* eax = [rdx] (RDATA) */
            emit2(0x89,0x01); /* found_ip = eax */
            int j_found = x_jmp_rel32();

            x_patch_here(j_type_no);
            x_patch_here(j_rdlen_no);
            /* not an A record (or wrong length) -- advance past it and
               try the next answer record */
            x_mov_r64_rbpN32(0,-72);
            x_mov_r64_rbpN32(1,-176);
            emit3(0x48,0x01,0xc8);
            x_mov_rbpN32_r64(-72,0);

            x_mov_r64_rbpN32(0,-88);
            emit3(0x48,0xff,0xc0);
            x_mov_rbpN32_r64(-88,0);
            int j_rr_back = x_jmp_rel32();
            patch_i32(j_rr_back,(int32_t)(rr_loop-(j_rr_back+4)));

            /* exhausted every answer record, no A found -> -1 */
            x_patch_here(j_udp_fail);
            x_patch_here(j_recv_fail);
            x_patch_here(j_rr_done1);
            x_patch_here(j_rr_done2);
            x_mov_r64_imm32(0,-1);
            int j_no_answer = x_jmp_rel32();

           
            x_patch_here(j_found);
            x_lea_r64_rbpN32(3,-160);
            emit4(0x66,0xc7,0x03,0x02); emit1(0x00);
            x_mov_r64_rbpN32(0,-24); /* port */
            emit2(0x86,0xc4);
            emit4(0x66,0x89,0x43,0x02);
            x_mov_r64_rbpN32(0,-104); /* found_ip */
            emit3(0x89,0x43,0x04);
            emit3(0x48,0xc7,0x43); emit1(0x08); emit_i32(0);

            x_mov_r64_rbpN32(7,-952); /* sock */
            x_mov_r64_rbpN32(6,-960); /* data_ptr */
            x_mov_r64_rbpN32(2,-968); /* data_len */
            x_mov_r10d_imm32(0);
            x_lea_r8_rbpN32(-160);
            x_mov_r9d_imm32(16);
            x_mov_r64_imm32(0,44); /* SYS_sendto */
            emit2(0x0f,0x05);

            x_patch_here(j_no_answer);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
        sym_define("__ys_net_udp_recv_print",code_len);
        {
            int urecvbuf_off=data_len;
            static const int URECVBUF_CAP=4096;
            for(int i=0;i<URECVBUF_CAP;i++) data_buf[data_len++]=0;

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(64); /* sub rsp,64 */
            x_mov_rbpN_r64(-8,7);  /* sock */
            emit3(0x48,0x81,0xfe); emit_i32(URECVBUF_CAP);
            int ju_ok=x_jl_rel32();
            x_mov_r64_imm32(6,URECVBUF_CAP);
            x_patch_here(ju_ok);
            x_mov_rbpN_r64(-16,6); /* maxlen (clamped) */

            x_mov_qword_rbpN_imm32(-24,16); /* fromlen = sizeof(sockaddr_in) */

            x_mov_r64_rbpN(7,-8);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,urecvbuf_off); emit_i32(0); /* rsi=&buf */
            x_mov_r64_rbpN(2,-16);
            x_mov_r10d_imm32(0);
            x_lea_r8_rbpN32(-48);  /* r8=&fromaddr (throwaway, 16 bytes at -48..-33) */
            x_lea_r9_rbpN32(-24);  /* r9=&fromlen */
            x_mov_r64_imm32(0,45); /* SYS_recvfrom */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int ju_norecv=x_jle_rel32();
            x_mov_rbpN_r64(-16,0); /* n */

            x_mov_r64_imm32(7,1);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,urecvbuf_off); emit_i32(0);
            x_mov_r64_rbpN(2,-16);
            x_mov_r64_imm32(0,1); /* SYS_write */
            emit2(0x0f,0x05);
            x_mov_r64_rbpN(0,-16); /* return n, not write()'s retval */
            int ju_done=x_jmp_rel32();

            x_patch_here(ju_norecv);
            x_mov_r64_imm32(0,-1);

            x_patch_here(ju_done);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
        sym_define("__ys_net_udp_recv_reply_print",code_len);
        {
            int urrecvbuf_off=data_len;
            static const int URRECVBUF_CAP=4096;
            for(int i=0;i<URRECVBUF_CAP;i++) data_buf[data_len++]=0;

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(96); /* sub rsp,96 */
            x_mov_rbpN_r64(-8,7);  /* sock */
            emit3(0x48,0x81,0xfe); emit_i32(URRECVBUF_CAP);
            int jur_ok=x_jl_rel32();
            x_mov_r64_imm32(6,URRECVBUF_CAP);
            x_patch_here(jur_ok);
            x_mov_rbpN_r64(-16,6); /* maxlen (clamped) */
            x_mov_rbpN_r64(-24,2); /* reply_ptr */
            x_mov_rbpN_r64(-32,1); /* reply_len */

            x_mov_qword_rbpN_imm32(-40,16); /* fromlen = sizeof(sockaddr_in) */

           
            x_mov_r64_rbpN(7,-8);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,urrecvbuf_off); emit_i32(0);
            x_mov_r64_rbpN(2,-16);
            x_mov_r10d_imm32(0);
            x_lea_r8_rbpN32(-96);  /* r8=&fromaddr (16 bytes at -96..-81) */
            x_lea_r9_rbpN32(-40);  /* r9=&fromlen */
            x_mov_r64_imm32(0,45); /* SYS_recvfrom */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int jur_norecv=x_jle_rel32();
            x_mov_rbpN_r64(-16,0); /* n */

            x_mov_r64_imm32(7,1);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,urrecvbuf_off); emit_i32(0);
            x_mov_r64_rbpN(2,-16);
            x_mov_r64_imm32(0,1); /* SYS_write */
            emit2(0x0f,0x05);

            /* sendto(sock, reply_ptr, reply_len, 0, &fromaddr, 16) —
               replying to the address recvfrom just captured */
            x_mov_r64_rbpN(7,-8);
            x_mov_r64_rbpN(6,-24); /* reply_ptr */
            x_mov_r64_rbpN(2,-32); /* reply_len */
            x_mov_r10d_imm32(0);
            x_lea_r8_rbpN32(-96);  /* same fromaddr recvfrom just filled in */
            x_mov_r9d_imm32(16);
            x_mov_r64_imm32(0,44); /* SYS_sendto */
            emit2(0x0f,0x05);
            /* ignore sendto's own result — n (the recv byte count) is
               the return value regardless, per the doc comment above */

            x_mov_r64_rbpN(0,-16); /* return n */
            int jur_done=x_jmp_rel32();

            x_patch_here(jur_norecv);
            x_mov_r64_imm32(0,-1);

            x_patch_here(jur_done);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }
}

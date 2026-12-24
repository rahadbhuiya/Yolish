static void emit_net_macos(void) {
       
        sym_define("__ys_net_connect",code_len);
        x_push_rbp(); x_mov_rbp_rsp();
        emit3(0x48,0x81,0xec); emit_i32(112);

        x_mov_rbpN_r64(-8,7);
        x_mov_r64_rbpN(0,-8);
        emit3(0x48,0x01,0xf0);
        x_mov_rbpN_r64(-16,0);
        x_mov_rbpN_r64(-24,2);
        x_mov_qword_rbpN_imm32(-32,0);
        x_mov_qword_rbpN_imm32(-40,0);

        int mloop_start=code_len;
        x_mov_r64_rbpN(0,-8);
        x_mov_r64_rbpN(1,-16);
        emit3(0x48,0x39,0xc8);
        int jm_loop_end=x_jge_rel32();

        x_mov_r64_rbpN(2,-8);
        emit3(0x0f,0xb6,0x02);
        emit2(0x3c,0x2e);
        int jm_digit=x_jnz_rel32();

        x_mov_r64_rbpN(1,-40);
        x_mov_r64_rbpN(2,-32);
        x_lea_r64_rbpN(3,-48);
        emit3(0x88,0x14,0x0b);
        emit3(0x48,0xff,0x45); emit1((uint8_t)-40);
        x_mov_qword_rbpN_imm32(-32,0);
        int jm_next1=x_jmp_rel32();

        x_patch_here(jm_digit);
        emit2(0x2c,0x30);
        emit3(0x0f,0xb6,0xc0);
        x_mov_r64_rbpN(2,-32);
        emit4(0x48,0x6b,0xd2,0x0a);
        emit3(0x48,0x01,0xc2);
        x_mov_rbpN_r64(-32,2);

        x_patch_here(jm_next1);
        emit3(0x48,0xff,0x45); emit1((uint8_t)-8);
        int jm_back=x_jmp_rel32();
        patch_i32(jm_back,(int32_t)(mloop_start-(jm_back+4)));

        x_patch_here(jm_loop_end);
        x_mov_r64_rbpN(1,-40);
        x_mov_r64_rbpN(2,-32);
        x_lea_r64_rbpN(3,-48);
        emit3(0x88,0x14,0x0b);

        /* sockaddr_in at [rbp-96]: byte0=sin_len(16), byte1=sin_family
           (AF_INET=2) -- word value 0x0210, not plain 2 like Linux. */
        x_lea_r64_rbpN(3,-96);
        emit4(0x66,0xc7,0x03,0x10); emit1(0x02); /* mov word [rbx],0x0210 */
        x_mov_r64_rbpN(0,-24);
        emit2(0x86,0xc4);
        emit4(0x66,0x89,0x43,0x02);
        x_lea_r64_rbpN(1,-48);
        emit2(0x8b,0x01);
        emit3(0x89,0x43,0x04);
        emit3(0x48,0xc7,0x43); emit1(0x08); emit_i32(0);

        x_mov_r64_imm32(7,2); x_mov_r64_imm32(6,1); x_mov_r64_imm32(2,0);
        x_mov_r64_imm32(0,0x2000061); /* SYS_socket (Darwin) */
        emit2(0x0f,0x05);
        emit4(0x48,0x83,0xf8,0x00);
        int jm_fail1=x_jl_rel32();
        x_mov_rbpN_r64(-56,0);

        x_mov_r64_rbpN(7,-56);
        x_lea_r64_rbpN(6,-96);
        x_mov_r64_imm32(2,16);
        x_mov_r64_imm32(0,0x2000062); /* SYS_connect (Darwin) */
        emit2(0x0f,0x05);
        emit4(0x48,0x83,0xf8,0x00);
        int jm_fail2=x_jl_rel32();

        x_mov_r64_rbpN(0,-56);
        int jm_done1=x_jmp_rel32();

        x_patch_here(jm_fail2);
        x_mov_r64_rbpN(7,-56);
        x_mov_r64_imm32(0,0x2000006); /* SYS_close (Darwin) */
        emit2(0x0f,0x05);
        x_mov_r64_imm32(0,-1);
        int jm_done2=x_jmp_rel32();

        x_patch_here(jm_fail1);
        x_mov_r64_imm32(0,-1);

        x_patch_here(jm_done1);
        x_patch_here(jm_done2);
        x_mov_rsp_rbp(); x_pop_rbp(); x_ret();

       
        sym_define("__ys_net_connect6",code_len);
        x_push_rbp(); x_mov_rbp_rsp();
        emit3(0x48,0x81,0xec); emit_i32(64);

        x_mov_rbpN_r64(-8,7);
        x_mov_rbpN_r64(-16,6);

        x_lea_r64_rbpN(3,-56);
        emit4(0x66,0xc7,0x03,0x1c); emit1(0x1e); /* mov word[rbx],0x1e1c (len=28,family=30) */
        x_mov_r64_rbpN(0,-16);
        emit2(0x86,0xc4);
        emit4(0x66,0x89,0x43,0x02);
        emit1(0xc7); emit1(0x43); emit1(0x04); emit_i32(0);

        x_mov_r64_rbpN(1,-8);
        emit3(0x48,0x8b,0x01);
        emit3(0x48,0x89,0x43); emit1(0x08);
        emit4(0x48,0x8b,0x41,0x08);
        emit3(0x48,0x89,0x43); emit1(0x10);
        emit1(0xc7); emit1(0x43); emit1(0x18); emit_i32(0);

        x_mov_r64_imm32(7,30); /* AF_INET6=30 on macOS */
        x_mov_r64_imm32(6,1);
        x_mov_r64_imm32(2,0);
        x_mov_r64_imm32(0,0x2000061);
        emit2(0x0f,0x05);
        emit4(0x48,0x83,0xf8,0x00);
        int jm6_fail1=x_jl_rel32();
        x_mov_rbpN_r64(-24,0);

        x_mov_r64_rbpN(7,-24);
        x_lea_r64_rbpN(6,-56);
        x_mov_r64_imm32(2,28);
        x_mov_r64_imm32(0,0x2000062);
        emit2(0x0f,0x05);
        emit4(0x48,0x83,0xf8,0x00);
        int jm6_fail2=x_jl_rel32();

        x_mov_r64_rbpN(0,-24);
        int jm6_done1=x_jmp_rel32();

        x_patch_here(jm6_fail2);
        x_mov_r64_rbpN(7,-24);
        x_mov_r64_imm32(0,0x2000006);
        emit2(0x0f,0x05);
        x_mov_r64_imm32(0,-1);
        int jm6_done2=x_jmp_rel32();

        x_patch_here(jm6_fail1);
        x_mov_r64_imm32(0,-1);

        x_patch_here(jm6_done1);
        x_patch_here(jm6_done2);
        x_mov_rsp_rbp(); x_pop_rbp(); x_ret();

       
        sym_define("__ys_net_send",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x89,0xf8);
            emit3(0x48,0x89,0xd7);
            emit3(0x48,0x89,0xf2);
            emit3(0x48,0x89,0xc6);
            x_mov_r64_imm32(0,0x2000004); /* SYS_write (Darwin) */
            emit2(0x0f,0x05);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
        sym_define("__ys_net_recv_print",code_len);
        {
            int mrecvbuf_off=data_len;
            static const int MRECVBUF_CAP=4096;
            for(int i=0;i<MRECVBUF_CAP;i++) data_buf[data_len++]=0;

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x83,0xec); emit1(0x10);
            x_mov_rbpN_r64(-8,7);
            emit3(0x48,0x81,0xfe); emit_i32(MRECVBUF_CAP);
            int jm_ok=x_jl_rel32();
            x_mov_r64_imm32(6,MRECVBUF_CAP);
            x_patch_here(jm_ok);
            x_mov_rbpN_r64(-16,6);

            x_mov_r64_rbpN(7,-8);
            emit3(0x48,0x8d,0x35);
            add_reloc(RELOC_DATA,code_len,mrecvbuf_off); emit_i32(0);
            x_mov_r64_rbpN(2,-16);
            x_mov_r64_imm32(0,0x2000003); /* SYS_read (Darwin) */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int jm_nowrite=x_jle_rel32();
            x_mov_rbpN_r64(-16,0);

            x_mov_r64_imm32(7,1);
            emit3(0x48,0x8d,0x35);
            add_reloc(RELOC_DATA,code_len,mrecvbuf_off); emit_i32(0);
            x_mov_r64_rbpN(2,-16);
            x_mov_r64_imm32(0,0x2000004); /* SYS_write (Darwin) */
            emit2(0x0f,0x05);
            x_mov_r64_rbpN(0,-16);

            x_patch_here(jm_nowrite);
            emit3(0x48,0x83,0xc4); emit1(0x10);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

        /* __ys_net_close(rdi=fd) */
        sym_define("__ys_net_close",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            x_mov_r64_imm32(0,0x2000006); /* SYS_close (Darwin) */
            emit2(0x0f,0x05);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
        sym_define("__ys_net_listen",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(64);
            x_mov_rbpN_r64(-8,7);

            x_mov_r64_imm32(7,2); x_mov_r64_imm32(6,1); x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,0x2000061); /* SYS_socket */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int jm_fail1b=x_jl_rel32();
            x_mov_rbpN_r64(-16,0);

            x_mov_qword_rbpN_imm32(-24,1);
            x_mov_r64_rbpN(7,-16);
            x_mov_r64_imm32(6,0xffff);   /* rsi=SOL_SOCKET (BSD) */
            x_mov_r64_imm32(2,4);        /* rdx=SO_REUSEADDR (BSD) */
            x_lea_r10_rbpN(-24);
            x_mov_r8d_imm32(4);
            x_mov_r64_imm32(0,0x2000069); /* SYS_setsockopt (Darwin) */
            emit2(0x0f,0x05);

            x_lea_r64_rbpN(3,-48);
            emit4(0x66,0xc7,0x03,0x10); emit1(0x02); /* word[rbx]=0x0210 (len=16,family=2) */
            x_mov_r64_rbpN(0,-8);
            emit2(0x86,0xc4);
            emit4(0x66,0x89,0x43,0x02);
            emit3(0x48,0xc7,0x43); emit1(0x04); emit_i32(0);
            emit3(0x48,0xc7,0x43); emit1(0x08); emit_i32(0);

            x_mov_r64_rbpN(7,-16);
            x_lea_r64_rbpN(6,-48);
            x_mov_r64_imm32(2,16);
            x_mov_r64_imm32(0,0x2000068); /* SYS_bind (Darwin) */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int jm_fail2b=x_jl_rel32();

            x_mov_r64_rbpN(7,-16);
            x_mov_r64_imm32(6,128);
            x_mov_r64_imm32(0,0x200006a); /* SYS_listen (Darwin) */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int jm_fail3b=x_jl_rel32();

            x_mov_r64_rbpN(0,-16);
            int jm_done1b=x_jmp_rel32();

            x_patch_here(jm_fail2b);
            x_patch_here(jm_fail3b);
            x_mov_r64_rbpN(7,-16);
            x_mov_r64_imm32(0,0x2000006);
            emit2(0x0f,0x05);
            x_mov_r64_imm32(0,-1);
            int jm_done2b=x_jmp_rel32();

            x_patch_here(jm_fail1b);
            x_mov_r64_imm32(0,-1);

            x_patch_here(jm_done1b);
            x_patch_here(jm_done2b);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

        /* __ys_net_accept(rdi=server_fd) -> rax=client fd or -1 */
        sym_define("__ys_net_accept",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            x_mov_r64_imm32(6,0);
            x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,0x200001e); /* SYS_accept (Darwin) */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int jm_ok2=x_jge_rel32();
            x_mov_r64_imm32(0,-1);
            x_patch_here(jm_ok2);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

        /* __ys_net_udp_socket() -> rax=fd or -1 */
        sym_define("__ys_net_udp_socket",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            x_mov_r64_imm32(7,2); x_mov_r64_imm32(6,2); x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,0x2000061); /* SYS_socket */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int jmu_ok=x_jge_rel32();
            x_mov_r64_imm32(0,-1);
            x_patch_here(jmu_ok);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

        /* __ys_net_udp_bind(rdi=port) -> rax=fd or -1 */
        sym_define("__ys_net_udp_bind",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(64);
            x_mov_rbpN_r64(-8,7);

            x_mov_r64_imm32(7,2); x_mov_r64_imm32(6,2); x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,0x2000061); /* SYS_socket */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int jmu_fail1=x_jl_rel32();
            x_mov_rbpN_r64(-16,0);

            x_mov_qword_rbpN_imm32(-24,1);
            x_mov_r64_rbpN(7,-16);
            x_mov_r64_imm32(6,0xffff); /* SOL_SOCKET (BSD) */
            x_mov_r64_imm32(2,4);      /* SO_REUSEADDR (BSD) */
            x_lea_r10_rbpN(-24);
            x_mov_r8d_imm32(4);
            x_mov_r64_imm32(0,0x2000069); /* SYS_setsockopt */
            emit2(0x0f,0x05);

            x_lea_r64_rbpN(3,-48);
            emit4(0x66,0xc7,0x03,0x10); emit1(0x02); /* word[rbx]=0x0210 */
            x_mov_r64_rbpN(0,-8);
            emit2(0x86,0xc4);
            emit4(0x66,0x89,0x43,0x02);
            emit3(0x48,0xc7,0x43); emit1(0x04); emit_i32(0);
            emit3(0x48,0xc7,0x43); emit1(0x08); emit_i32(0);

            x_mov_r64_rbpN(7,-16);
            x_lea_r64_rbpN(6,-48);
            x_mov_r64_imm32(2,16);
            x_mov_r64_imm32(0,0x2000068); /* SYS_bind */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int jmu_fail2=x_jl_rel32();

            x_mov_r64_rbpN(0,-16);
            int jmu_done1=x_jmp_rel32();

            x_patch_here(jmu_fail2);
            x_mov_r64_rbpN(7,-16);
            x_mov_r64_imm32(0,0x2000006);
            emit2(0x0f,0x05);
            x_mov_r64_imm32(0,-1);
            int jmu_done2=x_jmp_rel32();

            x_patch_here(jmu_fail1);
            x_mov_r64_imm32(0,-1);

            x_patch_here(jmu_done1);
            x_patch_here(jmu_done2);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
        sym_define("__ys_net_udp_send",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(96);

            x_mov_rbpN_r64(-8,7);
            x_mov_rbpN_r64(-16,6);
            x_mov_r64_rbpN(0,-16);
            emit3(0x48,0x01,0xd0);
            x_mov_rbpN_r64(-24,0);
            x_mov_rbpN_r64(-32,1);
            emit3(0x4c,0x89,0xc0);
            x_mov_rbpN_r64(-40,0);
            emit3(0x4c,0x89,0xc8);
            x_mov_rbpN_r64(-48,0);

            x_mov_qword_rbpN_imm32(-56,0);
            x_mov_qword_rbpN_imm32(-64,0);

            int mu_loop_start=code_len;
            x_mov_r64_rbpN(0,-16);
            x_mov_r64_rbpN(1,-24);
            emit3(0x48,0x39,0xc8);
            int jmu2_loop_end=x_jge_rel32();

            x_mov_r64_rbpN(2,-16);
            emit3(0x0f,0xb6,0x02);
            emit2(0x3c,0x2e);
            int jmu2_digit=x_jnz_rel32();

            x_mov_r64_rbpN(1,-64);
            x_mov_r64_rbpN(2,-56);
            x_lea_r64_rbpN(3,-72);
            emit3(0x88,0x14,0x0b);
            emit3(0x48,0xff,0x45); emit1((uint8_t)-64);
            x_mov_qword_rbpN_imm32(-56,0);
            int jmu2_next1=x_jmp_rel32();

            x_patch_here(jmu2_digit);
            emit2(0x2c,0x30);
            emit3(0x0f,0xb6,0xc0);
            x_mov_r64_rbpN(2,-56);
            emit4(0x48,0x6b,0xd2,0x0a);
            emit3(0x48,0x01,0xc2);
            x_mov_rbpN_r64(-56,2);

            x_patch_here(jmu2_next1);
            emit3(0x48,0xff,0x45); emit1((uint8_t)-16);
            int jmu2_back=x_jmp_rel32();
            patch_i32(jmu2_back,(int32_t)(mu_loop_start-(jmu2_back+4)));

            x_patch_here(jmu2_loop_end);
            x_mov_r64_rbpN(1,-64);
            x_mov_r64_rbpN(2,-56);
            x_lea_r64_rbpN(3,-72);
            emit3(0x88,0x14,0x0b);

            x_lea_r64_rbpN(3,-88);
            emit4(0x66,0xc7,0x03,0x10); emit1(0x02); /* word[rbx]=0x0210 */
            x_mov_r64_rbpN(0,-32);
            emit2(0x86,0xc4);
            emit4(0x66,0x89,0x43,0x02);
            x_lea_r64_rbpN(1,-72);
            emit2(0x8b,0x01);
            emit3(0x89,0x43,0x04);
            emit3(0x48,0xc7,0x43); emit1(0x08); emit_i32(0);

            x_mov_r64_rbpN(7,-8);
            x_mov_r64_rbpN(6,-40);
            x_mov_r64_rbpN(2,-48);
            x_mov_r10d_imm32(0);
            x_lea_r8_rbpN32(-88);
            x_mov_r9d_imm32(16);
            x_mov_r64_imm32(0,0x2000085); /* SYS_sendto (Darwin) */
            emit2(0x0f,0x05);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

        /* __ys_net_udp_recv_print(rdi=sock, rsi=maxlen) -> rax=bytes
           received or -1 */
        sym_define("__ys_net_udp_recv_print",code_len);
        {
            int mu_recvbuf_off=data_len;
            static const int MU_RECVBUF_CAP=4096;
            for(int i=0;i<MU_RECVBUF_CAP;i++) data_buf[data_len++]=0;

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(64);
            x_mov_rbpN_r64(-8,7);
            emit3(0x48,0x81,0xfe); emit_i32(MU_RECVBUF_CAP);
            int jmu3_ok=x_jl_rel32();
            x_mov_r64_imm32(6,MU_RECVBUF_CAP);
            x_patch_here(jmu3_ok);
            x_mov_rbpN_r64(-16,6);

            x_mov_qword_rbpN_imm32(-24,16);

            x_mov_r64_rbpN(7,-8);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,mu_recvbuf_off); emit_i32(0);
            x_mov_r64_rbpN(2,-16);
            x_mov_r10d_imm32(0);
            x_lea_r8_rbpN32(-48);
            x_lea_r9_rbpN32(-24);
            x_mov_r64_imm32(0,0x200001d); /* SYS_recvfrom (Darwin) */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int jmu3_norecv=x_jle_rel32();
            x_mov_rbpN_r64(-16,0);

            x_mov_r64_imm32(7,1);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,mu_recvbuf_off); emit_i32(0);
            x_mov_r64_rbpN(2,-16);
            x_mov_r64_imm32(0,0x2000004); /* SYS_write */
            emit2(0x0f,0x05);
            x_mov_r64_rbpN(0,-16);
            int jmu3_done=x_jmp_rel32();

            x_patch_here(jmu3_norecv);
            x_mov_r64_imm32(0,-1);

            x_patch_here(jmu3_done);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

        /* __ys_net_udp_recv_reply_print(rdi=sock, rsi=maxlen,
           rdx=reply_ptr, rcx=reply_len) -> rax=bytes received or -1 */
        sym_define("__ys_net_udp_recv_reply_print",code_len);
        {
            int mur_recvbuf_off=data_len;
            static const int MUR_RECVBUF_CAP=4096;
            for(int i=0;i<MUR_RECVBUF_CAP;i++) data_buf[data_len++]=0;

            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(96);
            x_mov_rbpN_r64(-8,7);
            emit3(0x48,0x81,0xfe); emit_i32(MUR_RECVBUF_CAP);
            int jmur_ok=x_jl_rel32();
            x_mov_r64_imm32(6,MUR_RECVBUF_CAP);
            x_patch_here(jmur_ok);
            x_mov_rbpN_r64(-16,6);
            x_mov_rbpN_r64(-24,2);
            x_mov_rbpN_r64(-32,1);

            x_mov_qword_rbpN_imm32(-40,16);

            x_mov_r64_rbpN(7,-8);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,mur_recvbuf_off); emit_i32(0);
            x_mov_r64_rbpN(2,-16);
            x_mov_r10d_imm32(0);
            x_lea_r8_rbpN32(-96);
            x_lea_r9_rbpN32(-40);
            x_mov_r64_imm32(0,0x200001d); /* SYS_recvfrom (Darwin) */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int jmur_norecv=x_jle_rel32();
            x_mov_rbpN_r64(-16,0);

            x_mov_r64_imm32(7,1);
            emit3(0x48,0x8d,0x35); add_reloc(RELOC_DATA,code_len,mur_recvbuf_off); emit_i32(0);
            x_mov_r64_rbpN(2,-16);
            x_mov_r64_imm32(0,0x2000004); /* SYS_write */
            emit2(0x0f,0x05);

            x_mov_r64_rbpN(7,-8);
            x_mov_r64_rbpN(6,-24);
            x_mov_r64_rbpN(2,-32);
            x_mov_r10d_imm32(0);
            x_lea_r8_rbpN32(-96);
            x_mov_r9d_imm32(16);
            x_mov_r64_imm32(0,0x2000085); /* SYS_sendto (Darwin) */
            emit2(0x0f,0x05);

            x_mov_r64_rbpN(0,-16);
            int jmur_done=x_jmp_rel32();

            x_patch_here(jmur_norecv);
            x_mov_r64_imm32(0,-1);

            x_patch_here(jmur_done);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
        sym_define("__ys_net_connect_host",code_len);
        x_mov_r64_imm32(0,-1); x_ret();
        sym_define("__ys_net_connect_host6",code_len);
        x_mov_r64_imm32(0,-1); x_ret();
        sym_define("__ys_net_udp_send_host",code_len);
        x_mov_r64_imm32(0,-1); x_ret();
}

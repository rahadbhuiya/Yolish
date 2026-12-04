

#define YS_TLS_MAX_CONN 4
#define YS_TLS_SLOT_SIZE 24   /* per-slot layout: [fd:8][ctx:8][ssl:8] */
#define YS_TLS_RBUF_CAP 4096

static int g_tls_table_off = -1; /* YS_TLS_MAX_CONN * YS_TLS_SLOT_SIZE bytes, zeroed */
static int g_tls_next_off  = -1; /* 8-byte round-robin handle counter, starts at 0 */
static int g_tls_rbuf_off  = -1; /* YS_TLS_RBUF_CAP-byte scratch buffer for tls_recv_print */
static int g_tls_argbuf_off = -1;
#define YS_TLSSRV_MAX 2
#define YS_TLSSRV_SLOT_SIZE 16 /* per-slot layout: [listen_fd:8][ctx:8] */
static int g_tlssrv_table_off = -1; /* YS_TLSSRV_MAX * YS_TLSSRV_SLOT_SIZE bytes, zeroed */
static int g_tlssrv_next_off  = -1; /* 8-byte round-robin server-handle counter */

static void tls_state_ensure(void){
    if(g_tls_table_off>=0) return;
    static const uint8_t zero_table[YS_TLS_MAX_CONN*YS_TLS_SLOT_SIZE] = {0};
    g_tls_table_off = data_add_bytes(zero_table, sizeof(zero_table));
    static const uint8_t zero8[8] = {0};
    g_tls_next_off = data_add_bytes(zero8, 8);
    static const uint8_t zero_rbuf[YS_TLS_RBUF_CAP] = {0};
    g_tls_rbuf_off = data_add_bytes(zero_rbuf, YS_TLS_RBUF_CAP);
    static const uint8_t zero32[32] = {0};
    g_tls_argbuf_off = data_add_bytes(zero32, 32);
    static const uint8_t zero_srv[YS_TLSSRV_MAX*YS_TLSSRV_SLOT_SIZE] = {0};
    g_tlssrv_table_off = data_add_bytes(zero_srv, sizeof(zero_srv));
    g_tlssrv_next_off = data_add_bytes(zero8, 8);
}

static void x_store_rip_slot(int off){
    emit3(0x48,0x89,0x05); add_reloc(RELOC_DATA,code_len,off); emit_i32(0); /* mov [rip+off],rax */
}
static void x_load_rip_slot(int off){
    emit3(0x48,0x8b,0x05); add_reloc(RELOC_DATA,code_len,off); emit_i32(0); /* mov rax,[rip+off] */
}

static void x_call_got(int got_off){
    emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,got_off); emit_i32(0); /* lea r11,[rip+got_off] */
    emit3(0x49,0x8b,0x03); /* mov rax,[r11] */
    emit2(0xff,0xd0);      /* call rax */
}

static void x_mov_rax8_r64(int8_t disp, int reg){
    emit2(0x48,0x89); emit1((uint8_t)(0x40|(reg<<3))); emit1((uint8_t)disp);
}
static void x_mov_r64_rax8(int reg, int8_t disp){
    emit2(0x48,0x8b); emit1((uint8_t)(0x40|(reg<<3))); emit1((uint8_t)disp);
}

static void x_tls_slot_addr(void){
    emit3(0x48,0x69,0xc0); emit_i32(YS_TLS_SLOT_SIZE); /* imul rax,rax,24 */
    emit3(0x4c,0x8d,0x1d); add_reloc(RELOC_DATA,code_len,g_tls_table_off); emit_i32(0); /* lea r11,[rip+table] */
    emit3(0x4c,0x01,0xd8); /* add rax,r11 */
}

static void emit_net_helpers(void){
    if(g_target==TARGET_LINUX){
       
        sym_define("__ys_net_connect",code_len);
        x_push_rbp(); x_mov_rbp_rsp();
        emit3(0x48,0x81,0xec); emit_i32(112); /* sub rsp,112 */

        x_mov_rbpN_r64(-8,7);  /* [rbp-8]=rdi (str ptr) */
        x_mov_r64_rbpN(0,-8);  /* rax = str ptr */
        emit3(0x48,0x01,0xf0); /* add rax,rsi -> end ptr */
        x_mov_rbpN_r64(-16,0); /* [rbp-16] = end ptr */
        x_mov_rbpN_r64(-24,2); /* [rbp-24] = rdx (port) */
        x_mov_qword_rbpN_imm32(-32,0); /* octet=0 */
        x_mov_qword_rbpN_imm32(-40,0); /* octet_idx=0 */

        int loop_start=code_len;
        x_mov_r64_rbpN(0,-8);  /* rax = cur ptr */
        x_mov_r64_rbpN(1,-16); /* rcx = end ptr */
        emit3(0x48,0x39,0xc8); /* cmp rax,rcx */
        int j_loop_end=x_jge_rel32();

        x_mov_r64_rbpN(2,-8);         /* rdx = cur ptr */
        emit3(0x0f,0xb6,0x02);        /* movzx eax, byte [rdx] */
        emit2(0x3c,0x2e);             /* cmp al, '.' */
        int j_digit=x_jnz_rel32();

        /* dot case */
        x_mov_r64_rbpN(1,-40);        /* rcx = octet_idx */
        x_mov_r64_rbpN(2,-32);        /* rdx = octet */
        x_lea_r64_rbpN(3,-48);        /* rbx = &ipbuf[0] */
        emit3(0x88,0x14,0x0b);        /* mov [rbx+rcx], dl */
        emit3(0x48,0xff,0x45); emit1((uint8_t)-40); /* inc qword [rbp-40] */
        x_mov_qword_rbpN_imm32(-32,0);/* octet=0 */
        int j_next1=x_jmp_rel32();

        x_patch_here(j_digit);
        emit2(0x2c,0x30);             /* sub al,'0' */
        emit3(0x0f,0xb6,0xc0);        /* movzx eax,al */
        x_mov_r64_rbpN(2,-32);        /* rdx = octet */
        emit4(0x48,0x6b,0xd2,0x0a);   /* imul rdx,rdx,10 */
        emit3(0x48,0x01,0xc2);        /* add rdx,rax */
        x_mov_rbpN_r64(-32,2);        /* octet = rdx */

        x_patch_here(j_next1);
        emit3(0x48,0xff,0x45); emit1((uint8_t)-8); /* inc qword [rbp-8] (cur ptr) */
        int j_back=x_jmp_rel32();
        patch_i32(j_back,(int32_t)(loop_start-(j_back+4)));

        x_patch_here(j_loop_end);
        /* final octet */
        x_mov_r64_rbpN(1,-40);
        x_mov_r64_rbpN(2,-32);
        x_lea_r64_rbpN(3,-48);
        emit3(0x88,0x14,0x0b);

        /* build sockaddr_in at [rbp-96] */
        x_lea_r64_rbpN(3,-96);              /* rbx = &sockaddr */
        emit4(0x66,0xc7,0x03,0x02); emit1(0x00); /* mov word [rbx],2 (AF_INET) */
        x_mov_r64_rbpN(0,-24);               /* rax = port */
        emit2(0x86,0xc4);                    /* xchg al,ah (htons) */
        emit4(0x66,0x89,0x43,0x02);          /* mov word [rbx+2],ax */
        x_lea_r64_rbpN(1,-48);                /* rcx = &ipbuf */
        emit2(0x8b,0x01);                     /* mov eax,[rcx] */
        emit3(0x89,0x43,0x04);                /* mov [rbx+4],eax */
        emit3(0x48,0xc7,0x43); emit1(0x08); emit_i32(0); /* mov qword [rbx+8],0 */

        /* socket(AF_INET=2, SOCK_STREAM=1, 0) */
        x_mov_r64_imm32(7,2);  /* rdi=2 */
        x_mov_r64_imm32(6,1);  /* rsi=1 */
        x_mov_r64_imm32(2,0);  /* rdx=0 */
        x_mov_r64_imm32(0,41); /* rax=SYS_socket */
        emit2(0x0f,0x05);
        emit4(0x48,0x83,0xf8,0x00); /* cmp rax,0 */
        int j_fail1=x_jl_rel32();
        x_mov_rbpN_r64(-56,0); /* [rbp-56]=fd */

        /* connect(fd,&sockaddr,16) */
        x_mov_r64_rbpN(7,-56);      /* rdi=fd */
        x_lea_r64_rbpN(6,-96);      /* rsi=&sockaddr */
        x_mov_r64_imm32(2,16);      /* rdx=16 */
        x_mov_r64_imm32(0,42);      /* rax=SYS_connect */
        emit2(0x0f,0x05);
        emit4(0x48,0x83,0xf8,0x00);
        int j_fail2=x_jl_rel32();

        x_mov_r64_rbpN(0,-56); /* rax=fd (return value) */
        int j_done1=x_jmp_rel32();

        x_patch_here(j_fail2);
        x_mov_r64_rbpN(7,-56);
        x_mov_r64_imm32(0,3); /* SYS_close */
        emit2(0x0f,0x05);
        x_mov_r64_imm32(0,-1);
        int j_done2=x_jmp_rel32();

        x_patch_here(j_fail1);
        x_mov_r64_imm32(0,-1);

        x_patch_here(j_done1);
        x_patch_here(j_done2);
        x_mov_rsp_rbp(); x_pop_rbp(); x_ret();

       
        sym_define("__ys_net_connect6",code_len);
        x_push_rbp(); x_mov_rbp_rsp();
        emit3(0x48,0x81,0xec); emit_i32(64); /* sub rsp,64 */

        x_mov_rbpN_r64(-8,7);   /* addr_ptr = rdi */
        x_mov_rbpN_r64(-16,6);  /* port = rsi */

        x_lea_r64_rbpN(3,-56);              /* rbx = &sockaddr_in6 */
        emit4(0x66,0xc7,0x03,0x0a); emit1(0x00); /* mov word[rbx],10 (AF_INET6) */
        x_mov_r64_rbpN(0,-16);               /* rax = port */
        emit2(0x86,0xc4);                    /* xchg al,ah (htons) */
        emit4(0x66,0x89,0x43,0x02);          /* mov word[rbx+2],ax */
        emit1(0xc7); emit1(0x43); emit1(0x04); emit_i32(0); /* mov dword[rbx+4],0 (flowinfo) */

        x_mov_r64_rbpN(1,-8);                /* rcx = addr_ptr */
        emit3(0x48,0x8b,0x01);               /* mov rax,[rcx] (address bytes 0-7) */
        emit3(0x48,0x89,0x43); emit1(0x08);  /* mov [rbx+8],rax */
        emit4(0x48,0x8b,0x41,0x08);          /* mov rax,[rcx+8] (address bytes 8-15) */
        emit3(0x48,0x89,0x43); emit1(0x10);  /* mov [rbx+16],rax */
        emit1(0xc7); emit1(0x43); emit1(0x18); emit_i32(0); /* mov dword[rbx+24],0 (scope_id) */

        /* socket(AF_INET6=10, SOCK_STREAM=1, 0) */
        x_mov_r64_imm32(7,10);
        x_mov_r64_imm32(6,1);
        x_mov_r64_imm32(2,0);
        x_mov_r64_imm32(0,41); /* SYS_socket */
        emit2(0x0f,0x05);
        emit4(0x48,0x83,0xf8,0x00);
        int j6_fail1=x_jl_rel32();
        x_mov_rbpN_r64(-24,0); /* fd */

        /* connect(fd, &sockaddr_in6, 28) */
        x_mov_r64_rbpN(7,-24);
        x_lea_r64_rbpN(6,-56);
        x_mov_r64_imm32(2,28);
        x_mov_r64_imm32(0,42); /* SYS_connect */
        emit2(0x0f,0x05);
        emit4(0x48,0x83,0xf8,0x00);
        int j6_fail2=x_jl_rel32();

        x_mov_r64_rbpN(0,-24); /* rax=fd (return value) */
        int j6_done1=x_jmp_rel32();

        x_patch_here(j6_fail2);
        x_mov_r64_rbpN(7,-24);
        x_mov_r64_imm32(0,3); /* SYS_close */
        emit2(0x0f,0x05);
        x_mov_r64_imm32(0,-1);
        int j6_done2=x_jmp_rel32();

        x_patch_here(j6_fail1);
        x_mov_r64_imm32(0,-1);

        x_patch_here(j6_done1);
        x_patch_here(j6_done2);
        x_mov_rsp_rbp(); x_pop_rbp(); x_ret();

       
        sym_define("__ys_net_connect_host",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(960); /* sub rsp,960 */

            x_mov_rbpN32_r64(-8,7);   /* [rbp-8]  = rdi (query ptr) */
            x_mov_rbpN32_r64(-16,6);  /* [rbp-16] = rsi (query len) */
            x_mov_rbpN32_r64(-24,2);  /* [rbp-24] = rdx (port) */

            /* resolver_ip defaults to 8.8.8.8 */
            x_mov_r64_imm32(0,8); x_mov_byte_rbpN32_al(-32);
            x_mov_r64_imm32(0,8); x_mov_byte_rbpN32_al(-31);
            x_mov_r64_imm32(0,8); x_mov_byte_rbpN32_al(-30);
            x_mov_r64_imm32(0,8); x_mov_byte_rbpN32_al(-29);

           
            int resolv_path_off = data_add_str("/etc/resolv.conf");
            x_lea_arg1_data(resolv_path_off); /* rdi = &path (Linux-only fn, arg1=rdi) */
            x_mov_r64_imm32(6,0);             /* rsi = O_RDONLY */
            x_mov_r64_imm32(2,0);             /* rdx = mode */
            x_mov_r64_imm32(0,2);             /* rax = SYS_open */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);       /* cmp rax,0 */
            int j_conf_open_fail = x_jl_rel32();
            x_mov_rbpN32_r64(-48,0);          /* conf_fd = rax */

            x_mov_r64_rbpN32(7,-48);          /* rdi = conf_fd */
            x_lea_r64_rbpN32(6,-432);         /* rsi = &resolv_buf */
            x_mov_r64_imm32(2,255);           /* rdx = 255 */
            x_mov_r64_imm32(0,0);             /* rax = SYS_read */
            emit2(0x0f,0x05);
            x_mov_rbpN32_r64(-56,0);          /* bytes_read = rax */

            x_mov_r64_rbpN32(7,-48);          /* rdi = conf_fd */
            x_mov_r64_imm32(0,3);             /* rax = SYS_close */
            emit2(0x0f,0x05);

            x_mov_r64_rbpN32(0,-56);
            emit4(0x48,0x83,0xf8,0x00);       /* cmp rax,0 */
            int j_bytesread_le0 = x_jle_rel32();

            /* search resolv_buf for "nameserver " (11 bytes) */
            x_mov_qword_rbpN32_imm32(-88,0);  /* loop_i = 0 */
            int search_loop = code_len;
            x_mov_r64_rbpN32(0,-88);          /* rax = i */
            x_mov_r64_rbpN32(1,-56);          /* rcx = bytes_read */
            emit4(0x48,0x83,0xe9,0x0b);       /* sub rcx,11 */
            emit3(0x48,0x39,0xc8);            /* cmp rax,rcx */
            int j_search_end = x_jge_rel32(); /* i >= bytes_read-11 -> not found */

            x_lea_r64_rbpN32(3,-432);         /* rbx = &resolv_buf */
            x_mov_r64_rbpN32(0,-88);          /* rax = i */
            emit3(0x48,0x01,0xc3);            /* add rbx,rax -> &resolv_buf[i] */

            int needle_off = data_add_str("nameserver ");
            emit3(0x48,0x8d,0x35);            /* lea rsi,[rip+needle] */
            add_reloc(RELOC_DATA,code_len,needle_off); emit_i32(0);

            x_mov_r64_imm32(1,0);             /* rcx = j = 0 */
            int cmp_loop = code_len;
            emit4(0x48,0x83,0xf9,0x0b);       /* cmp rcx,11 */
            int j_cmp_done = x_jge_rel32();   /* j>=11 -> full match */
            x_mov_al_rbx_idx(1);              /* al = [rbx+rcx] */
            emit3(0x8a,0x14,0x0e);            /* dl = [rsi+rcx] */
            emit2(0x38,0xd0);                 /* cmp al,dl */
            int j_byte_ne = x_jnz_rel32();
            emit3(0x48,0xff,0xc1);            /* inc rcx */
            int j_cmp_back = x_jmp_rel32();
            patch_i32(j_cmp_back,(int32_t)(cmp_loop-(j_cmp_back+4)));

            x_patch_here(j_byte_ne);          /* no_match: */
            x_mov_r64_rbpN32(0,-88);
            emit3(0x48,0xff,0xc0);            /* inc rax */
            x_mov_rbpN32_r64(-88,0);
            int j_search_back = x_jmp_rel32();
            patch_i32(j_search_back,(int32_t)(search_loop-(j_search_back+4)));

            x_patch_here(j_cmp_done);         /* match_found: rbx = &resolv_buf[i] */
            emit3(0x48,0x8d,0x4b); emit1(0x0b); /* rcx = rbx+11 (first char after "nameserver ") */

            x_mov_qword_rbpN32_imm32(-72,0);  /* octet accumulator (reusing pos slot) */
            x_mov_qword_rbpN32_imm32(-80,0);  /* octet_idx (reusing ancount slot) */

            int parse_ip_loop = code_len;
           
            x_lea_r64_rbpN32(2,-432);         /* rdx = &resolv_buf */
            x_mov_r64_rbpN32(0,-56);          /* rax = bytes_read */
            emit3(0x48,0x01,0xc2);            /* rdx += rax -> end pointer */
            emit3(0x48,0x39,0xd1);            /* cmp rcx,rdx */
            int j_parse_ip_ge = x_jge_rel32();
            emit3(0x0f,0xb6,0x01);            /* movzx eax,byte[rcx] */
            emit2(0x3c,0x2e);                 /* cmp al,'.' */
            int j_not_dot = x_jnz_rel32();

            x_mov_r64_rbpN32(0,-80);          /* rax = octet_idx */
            x_lea_r64_rbpN32(3,-32);          /* rbx = &resolver_ip */
            x_mov_r64_rbpN32(2,-72);          /* rdx = accumulator */
            x_mov_rbx_idx_dl(0);              /* [rbx+rax] = dl */
            x_mov_r64_rbpN32(0,-80);
            emit3(0x48,0xff,0xc0);            /* inc rax */
            x_mov_rbpN32_r64(-80,0);          /* octet_idx++ */
            x_mov_qword_rbpN32_imm32(-72,0);  /* accumulator = 0 */
            int j_to_next1 = x_jmp_rel32();

            x_patch_here(j_not_dot);
            emit2(0x3c,0x30);                 /* cmp al,'0' */
            int j_lt0 = x_jl_rel32();
            emit2(0x3c,0x39);                 /* cmp al,'9' */
            int j_gt9 = x_jg_rel32();
            emit2(0x2c,0x30);                 /* sub al,'0' */
            emit3(0x0f,0xb6,0xc0);            /* movzx eax,al */
            x_mov_r64_rbpN32(2,-72);          /* rdx = accumulator */
            emit4(0x48,0x6b,0xd2,0x0a);       /* imul rdx,rdx,10 */
            emit3(0x48,0x01,0xc2);            /* add rdx,rax */
            x_mov_rbpN32_r64(-72,2);          /* accumulator = rdx */

            x_patch_here(j_to_next1);
            emit3(0x48,0xff,0xc1);            /* inc rcx */
            int j_parse_back = x_jmp_rel32();
            patch_i32(j_parse_back,(int32_t)(parse_ip_loop-(j_parse_back+4)));

            x_patch_here(j_parse_ip_ge);
            x_patch_here(j_lt0);
            x_patch_here(j_gt9);

            x_mov_r64_rbpN32(0,-80);          /* rax = octet_idx */
            emit4(0x48,0x83,0xf8,0x03);       /* cmp rax,3 */
            int j_bad_octetcount = x_jnz_rel32(); /* not exactly 3 dots -> malformed, keep 8.8.8.8 */
            x_lea_r64_rbpN32(3,-32);          /* rbx = &resolver_ip */
            x_mov_r64_rbpN32(2,-72);          /* rdx = accumulator (4th octet) */
            x_mov_rbx_idx_dl(0);              /* [rbx+rax] = dl  (rax still = 3) */
            x_patch_here(j_bad_octetcount);

            /* skip_resolv_conf: resolver_ip is now set (parsed, or 8.8.8.8) */
            int skip_resolv_conf = code_len;
            x_patch_here(j_conf_open_fail);
            x_patch_here(j_bytesread_le0);
            x_patch_here(j_search_end);
            (void)skip_resolv_conf;

           
            x_mov_r64_imm32(7,2);  /* AF_INET */
            x_mov_r64_imm32(6,2);  /* SOCK_DGRAM */
            x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,41); /* SYS_socket */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j_udp_fail = x_jl_rel32();
            x_mov_rbpN32_r64(-40,0); /* udp_fd = rax */

            /* SO_RCVTIMEO = 3s, so a dropped/unanswered query can't hang forever */
            x_mov_qword_rbpN32_imm32(-128,3); /* tv_sec */
            x_mov_qword_rbpN32_imm32(-120,0); /* tv_usec */
            x_mov_r64_rbpN32(7,-40);
            x_mov_r64_imm32(6,1);   /* SOL_SOCKET */
            x_mov_r64_imm32(2,20);  /* SO_RCVTIMEO */
            x_lea_r10_rbpN32(-128);
            x_mov_r8d_imm32(16);
            x_mov_r64_imm32(0,54);  /* SYS_setsockopt */
            emit2(0x0f,0x05);       /* ignore result — best-effort */

            /* sockaddr_in for resolver, port 53 */
            x_lea_r64_rbpN32(3,-144);
            emit4(0x66,0xc7,0x03,0x02); emit1(0x00); /* AF_INET */
            x_mov_r64_imm32(0,53);
            emit2(0x86,0xc4);                        /* xchg al,ah (htons) */
            emit4(0x66,0x89,0x43,0x02);
            x_mov_r64_rbpN32(0,-32);                  /* eax = resolver_ip (low 4 bytes) */
            emit3(0x89,0x43,0x04);
            emit3(0x48,0xc7,0x43); emit1(0x08); emit_i32(0);

            /* sendto(udp_fd, query_ptr, query_len, 0, &sockaddr_resolver, 16) */
            x_mov_r64_rbpN32(7,-40);
            x_mov_r64_rbpN32(6,-8);
            x_mov_r64_rbpN32(2,-16);
            x_mov_r10d_imm32(0);
            x_lea_r8_rbpN32(-144);
            x_mov_r9d_imm32(16);
            x_mov_r64_imm32(0,44); /* SYS_sendto */
            emit2(0x0f,0x05);

            /* recvfrom(udp_fd, resp_buf, 512, 0, NULL, NULL) */
            x_mov_r64_rbpN32(7,-40);
            x_lea_r64_rbpN32(6,-944);
            x_mov_r64_imm32(2,512);
            x_mov_r10d_imm32(0);
            x_mov_r8d_imm32(0);
            x_mov_r9d_imm32(0);
            x_mov_r64_imm32(0,45); /* SYS_recvfrom */
            emit2(0x0f,0x05);
            x_mov_rbpN32_r64(-64,0); /* recv_len = rax */

            x_mov_r64_rbpN32(7,-40);
            x_mov_r64_imm32(0,3);  /* SYS_close (udp) */
            emit2(0x0f,0x05);

            x_mov_r64_rbpN32(0,-64);
            emit4(0x48,0x83,0xf8,0x00);
            int j_recv_fail = x_jle_rel32();

           
            x_mov_qword_rbpN32_imm32(-72,12); /* pos = 12 */
            int qname_loop = code_len;
            x_mov_r64_rbpN32(0,-72);
            x_mov_r64_rbpN32(1,-64);
            emit3(0x48,0x39,0xc8);            /* cmp pos,recv_len */
            int j_qname_oob = x_jge_rel32();
            x_lea_r64_rbpN32(3,-944);
            x_mov_r64_rbpN32(0,-72);
            x_mov_al_rbx_idx(0);              /* al = resp_buf[pos] */
            emit2(0x84,0xc0);                 /* test al,al */
            int j_qname_end = x_jz_rel32();
            emit3(0x0f,0xb6,0xc0);            /* movzx eax,al */
            emit3(0x48,0xff,0xc0);            /* inc rax (label_len+1) */
            x_mov_r64_rbpN32(1,-72);
            emit3(0x48,0x01,0xc8);            /* rax += pos */
            x_mov_rbpN32_r64(-72,0);          /* pos = rax */
            int j_qname_back = x_jmp_rel32();
            patch_i32(j_qname_back,(int32_t)(qname_loop-(j_qname_back+4)));

            x_patch_here(j_qname_oob);
            x_patch_here(j_qname_end);
            x_mov_r64_rbpN32(0,-72);
            emit4(0x48,0x83,0xc0,0x05);       /* pos += 1(terminator)+4(qtype+qclass) */
            x_mov_rbpN32_r64(-72,0);

            /* ancount = (resp[6]<<8)|resp[7] */
            x_lea_r64_rbpN32(3,-944);
            emit3(0x0f,0xb6,0x43); emit1(0x06);
            emit3(0x48,0xc1,0xe0); emit1(0x08);
            x_mov_rbpN32_r64(-80,0);
            emit3(0x0f,0xb6,0x43); emit1(0x07);
            x_mov_r64_rbpN32(1,-80);
            emit3(0x48,0x01,0xc8);
            x_mov_rbpN32_r64(-80,0);          /* ancount = full */

            x_mov_qword_rbpN32_imm32(-88,0);  /* loop_i = 0 */

            int rr_loop = code_len;
            x_mov_r64_rbpN32(0,-88);
            x_mov_r64_rbpN32(1,-80);
            emit3(0x48,0x39,0xc8);            /* cmp loop_i,ancount */
            int j_rr_done1 = x_jge_rel32();
            x_mov_r64_rbpN32(0,-72);
            x_mov_r64_rbpN32(1,-64);
            emit3(0x48,0x39,0xc8);            /* cmp pos,recv_len (safety) */
            int j_rr_done2 = x_jge_rel32();

            /* NAME: compression pointer (0xC0 top bits) -> pos+=2; else walk labels */
            x_lea_r64_rbpN32(3,-944);
            x_mov_r64_rbpN32(2,-72);
            x_mov_al_rbx_idx(2);              /* al = resp_buf[pos] */
            emit2(0x24,0xc0);                 /* and al,0xC0 */
            emit2(0x3c,0xc0);                 /* cmp al,0xC0 */
            int j_not_ptr = x_jnz_rel32();
            x_mov_r64_rbpN32(0,-72);
            emit4(0x48,0x83,0xc0,0x02);       /* pos += 2 */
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

            /* pointer walk: rdx = &resp_buf[pos], read TYPE(2 BE), skip CLASS+TTL(6), read RDLENGTH(2 BE) */
            x_mov_r64_rbpN32(0,-72);
            x_lea_r64_rbpN32(3,-944);
            emit3(0x48,0x89,0xda);            /* mov rdx,rbx */
            emit3(0x48,0x01,0xc2);            /* add rdx,rax -> rdx = &resp_buf[pos] */

            emit2(0x8a,0x02);                 /* al = [rdx] */
            emit3(0x0f,0xb6,0xc0);
            emit3(0x48,0xc1,0xe0); emit1(0x08);
            x_mov_rbpN32_r64(-168,0);
            emit3(0x48,0xff,0xc2);            /* inc rdx */
            emit2(0x8a,0x02);
            emit3(0x0f,0xb6,0xc0);
            x_mov_r64_rbpN32(1,-168);
            emit3(0x48,0x01,0xc8);
            x_mov_rbpN32_r64(-168,0);         /* rr_type = full */
            emit3(0x48,0xff,0xc2);            /* inc rdx -> at CLASS */

            emit4(0x48,0x83,0xc2,0x06);       /* rdx += 6 (skip CLASS+TTL) */

            emit2(0x8a,0x02);
            emit3(0x0f,0xb6,0xc0);
            emit3(0x48,0xc1,0xe0); emit1(0x08);
            x_mov_rbpN32_r64(-176,0);
            emit3(0x48,0xff,0xc2);
            emit2(0x8a,0x02);
            emit3(0x0f,0xb6,0xc0);
            x_mov_r64_rbpN32(1,-176);
            emit3(0x48,0x01,0xc8);
            x_mov_rbpN32_r64(-176,0);         /* rr_rdlen = full */
            emit3(0x48,0xff,0xc2);            /* inc rdx -> rdx now points at RDATA */

            /* pos = (rdx - rbx) so it now marks the RDATA start, consistent for the advance-by-rdlength path below */
            emit3(0x48,0x89,0xd0);            /* mov rax,rdx */
            emit3(0x48,0x29,0xd8);            /* sub rax,rbx */
            x_mov_rbpN32_r64(-72,0);          /* pos = rax */

            x_mov_r64_rbpN32(0,-168);
            emit4(0x48,0x83,0xf8,0x01);       /* cmp rr_type,1 (A) */
            int j_type_no = x_jnz_rel32();
            x_mov_r64_rbpN32(0,-176);
            emit4(0x48,0x83,0xf8,0x04);       /* cmp rr_rdlen,4 */
            int j_rdlen_no = x_jnz_rel32();

           
            x_lea_r64_rbpN32(1,-104);         /* rcx = &found_ip */
            emit2(0x8b,0x02);                 /* eax = [rdx] (RDATA) */
            emit2(0x89,0x01);                 /* found_ip = eax */

            x_lea_r64_rbpN32(3,-160);         /* sockaddr_tcp */
            emit4(0x66,0xc7,0x03,0x02); emit1(0x00);
            x_mov_r64_rbpN32(0,-24);          /* port */
            emit2(0x86,0xc4);
            emit4(0x66,0x89,0x43,0x02);
            x_mov_r64_rbpN32(0,-104);         /* found_ip */
            emit3(0x89,0x43,0x04);
            emit3(0x48,0xc7,0x43); emit1(0x08); emit_i32(0);

           
            x_mov_r64_imm32(7,2);
            x_mov_r64_imm32(6,1|0x800); /* SOCK_STREAM|SOCK_NONBLOCK */
            x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,41); /* SYS_socket */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j_this_socket_fail = x_jl_rel32(); /* -> advance (no fd to close) */
            x_mov_rbpN32_r64(-112,0);         /* tcp_fd */

            x_mov_r64_rbpN32(7,-112);
            x_lea_r64_rbpN32(6,-160);
            x_mov_r64_imm32(2,16);
            x_mov_r64_imm32(0,42);
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j_connect_immediate_ok = x_jge_rel32(); /* rare, but possible */

           
            x_mov_r64_rbpN32(0,-112);        
            emit1(0x89); emit1(0x85); emit_i32(-168); /* pollfd.fd (32-bit) = tcp_fd */
            emit1(0x66); emit1(0xc7); emit1(0x85); emit_i32(-164); emit1(0x04); emit1(0x00); /* pollfd.events = POLLOUT */
            emit1(0x66); emit1(0xc7); emit1(0x85); emit_i32(-162); emit1(0x00); emit1(0x00); /* pollfd.revents = 0 */
            x_lea_r64_rbpN32(7,-168);         /* rdi = &pollfd */
            x_mov_r64_imm32(6,1);             /* rsi = nfds = 1 */
            x_mov_r64_imm32(2,3000);          /* rdx = timeout_ms = 3000 */
            x_mov_r64_imm32(0,7);             /* rax = SYS_poll */
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x01);       /* cmp rax,1 (exactly one fd became ready) */
            int j_poll_fail = x_jnz_rel32();  /* 0=timeout, <0=error -> close, advance */

            emit1(0x0f); emit1(0xb7); emit1(0x85); emit_i32(-162); /* movzx eax, word[pollfd.revents] */
            emit1(0xa9); emit_i32(4);         /* test eax, POLLOUT */
            int j_no_pollout = x_jz_rel32();  /* POLLERR/POLLHUP only -> close, advance */

           
            x_mov_r64_rbpN32(7,-112);         /* rdi = tcp_fd */
            x_mov_r64_imm32(6,1);             /* rsi = SOL_SOCKET */
            x_mov_r64_imm32(2,4);             /* rdx = SO_ERROR */
            x_lea_r10_rbpN32(-176);           /* r10 = &so_error */
            emit1(0xc7); emit1(0x85); emit_i32(-172); emit_i32(4); /* so_error_len = 4 */
            x_lea_r8_rbpN32(-172);            /* r8 = &so_error_len */
            x_mov_r64_imm32(0,55);            /* rax = SYS_getsockopt */
            emit2(0x0f,0x05);
            emit1(0x8b); emit1(0x85); emit_i32(-176); /* eax = so_error */
            emit2(0x85,0xc0);                 /* test eax,eax */
            int j_so_error = x_jnz_rel32();   /* nonzero -> connect actually failed */

            x_patch_here(j_connect_immediate_ok);
           
            x_mov_r64_rbpN32(7,-112);
            x_mov_r64_imm32(6,4);   /* F_SETFL */
            x_mov_r64_imm32(2,0);   /* flags = 0 (blocking) */
            x_mov_r64_imm32(0,72);  /* SYS_fcntl */
            emit2(0x0f,0x05);       /* best-effort, ignore result */

            x_mov_r64_rbpN32(0,-112);         /* rax = tcp_fd (success return value) */
            int j_final_ok = x_jmp_rel32();

            x_patch_here(j_poll_fail);
            x_patch_here(j_no_pollout);
            x_patch_here(j_so_error);
            x_mov_r64_rbpN32(7,-112);
            x_mov_r64_imm32(0,3);  /* SYS_close the failed attempt */
            emit2(0x0f,0x05);
            int j_after_close = x_jmp_rel32();

            x_patch_here(j_type_no);
            x_patch_here(j_rdlen_no);
            x_patch_here(j_this_socket_fail);
            x_patch_here(j_after_close);
           
            x_mov_r64_rbpN32(0,-72);          /* rax = pos (RDATA start) */
            x_mov_r64_rbpN32(1,-176);         /* rcx = rdlength */
            emit3(0x48,0x01,0xc8);
            x_mov_rbpN32_r64(-72,0);          /* pos += rdlength */

            x_mov_r64_rbpN32(0,-88);
            emit3(0x48,0xff,0xc0);
            x_mov_rbpN32_r64(-88,0);          /* loop_i++ */
            int j_rr_back = x_jmp_rel32();
            patch_i32(j_rr_back,(int32_t)(rr_loop-(j_rr_back+4)));

            /* every answer record scanned (or the safety bounds hit) with
               no A record we could actually connect to -> -1 */
            x_patch_here(j_udp_fail);
            x_patch_here(j_recv_fail);
            x_patch_here(j_rr_done1);
            x_patch_here(j_rr_done2);
            x_mov_r64_imm32(0,-1);

            x_patch_here(j_final_ok);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
        sym_define("__ys_net_connect_host6",code_len);
        {
            x_push_rbp(); x_mov_rbp_rsp();
            emit3(0x48,0x81,0xec); emit_i32(1040); /* sub rsp,1040 */

            x_mov_rbpN32_r64(-8,7);
            x_mov_rbpN32_r64(-16,6);
            x_mov_rbpN32_r64(-24,2);

            x_mov_r64_imm32(0,8); x_mov_byte_rbpN32_al(-32);
            x_mov_r64_imm32(0,8); x_mov_byte_rbpN32_al(-31);
            x_mov_r64_imm32(0,8); x_mov_byte_rbpN32_al(-30);
            x_mov_r64_imm32(0,8); x_mov_byte_rbpN32_al(-29);

            int resolv_path_off6 = data_add_str("/etc/resolv.conf");
            x_lea_arg1_data(resolv_path_off6);
            x_mov_r64_imm32(6,0);
            x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,2);
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j6_conf_open_fail = x_jl_rel32();
            x_mov_rbpN32_r64(-48,0);

            x_mov_r64_rbpN32(7,-48);
            x_lea_r64_rbpN32(6,-432);
            x_mov_r64_imm32(2,255);
            x_mov_r64_imm32(0,0);
            emit2(0x0f,0x05);
            x_mov_rbpN32_r64(-56,0);

            x_mov_r64_rbpN32(7,-48);
            x_mov_r64_imm32(0,3);
            emit2(0x0f,0x05);

            x_mov_r64_rbpN32(0,-56);
            emit4(0x48,0x83,0xf8,0x00);
            int j6_bytesread_le0 = x_jle_rel32();

            x_mov_qword_rbpN32_imm32(-88,0);
            int search_loop6 = code_len;
            x_mov_r64_rbpN32(0,-88);
            x_mov_r64_rbpN32(1,-56);
            emit4(0x48,0x83,0xe9,0x0b);
            emit3(0x48,0x39,0xc8);
            int j6_search_end = x_jge_rel32();

            x_lea_r64_rbpN32(3,-432);
            x_mov_r64_rbpN32(0,-88);
            emit3(0x48,0x01,0xc3);

            int needle_off6 = data_add_str("nameserver ");
            emit3(0x48,0x8d,0x35);
            add_reloc(RELOC_DATA,code_len,needle_off6); emit_i32(0);

            x_mov_r64_imm32(1,0);
            int cmp_loop6 = code_len;
            emit4(0x48,0x83,0xf9,0x0b);
            int j6_cmp_done = x_jge_rel32();
            x_mov_al_rbx_idx(1);
            emit3(0x8a,0x14,0x0e);
            emit2(0x38,0xd0);
            int j6_byte_ne = x_jnz_rel32();
            emit3(0x48,0xff,0xc1);
            int j6_cmp_back = x_jmp_rel32();
            patch_i32(j6_cmp_back,(int32_t)(cmp_loop6-(j6_cmp_back+4)));

            x_patch_here(j6_byte_ne);
            x_mov_r64_rbpN32(0,-88);
            emit3(0x48,0xff,0xc0);
            x_mov_rbpN32_r64(-88,0);
            int j6_search_back = x_jmp_rel32();
            patch_i32(j6_search_back,(int32_t)(search_loop6-(j6_search_back+4)));

            x_patch_here(j6_cmp_done);
            emit3(0x48,0x8d,0x4b); emit1(0x0b);

            x_mov_qword_rbpN32_imm32(-72,0);
            x_mov_qword_rbpN32_imm32(-80,0);

            int parse_ip_loop6 = code_len;
            x_lea_r64_rbpN32(2,-432);
            x_mov_r64_rbpN32(0,-56);
            emit3(0x48,0x01,0xc2);
            emit3(0x48,0x39,0xd1);
            int j6_parse_ip_ge = x_jge_rel32();
            emit3(0x0f,0xb6,0x01);
            emit2(0x3c,0x2e);
            int j6_not_dot = x_jnz_rel32();

            x_mov_r64_rbpN32(0,-80);
            x_lea_r64_rbpN32(3,-32);
            x_mov_r64_rbpN32(2,-72);
            x_mov_rbx_idx_dl(0);
            x_mov_r64_rbpN32(0,-80);
            emit3(0x48,0xff,0xc0);
            x_mov_rbpN32_r64(-80,0);
            x_mov_qword_rbpN32_imm32(-72,0);
            int j6_to_next1 = x_jmp_rel32();

            x_patch_here(j6_not_dot);
            emit2(0x3c,0x30);
            int j6_lt0 = x_jl_rel32();
            emit2(0x3c,0x39);
            int j6_gt9 = x_jg_rel32();
            emit2(0x2c,0x30);
            emit3(0x0f,0xb6,0xc0);
            x_mov_r64_rbpN32(2,-72);
            emit4(0x48,0x6b,0xd2,0x0a);
            emit3(0x48,0x01,0xc2);
            x_mov_rbpN32_r64(-72,2);

            x_patch_here(j6_to_next1);
            emit3(0x48,0xff,0xc1);
            int j6_parse_back = x_jmp_rel32();
            patch_i32(j6_parse_back,(int32_t)(parse_ip_loop6-(j6_parse_back+4)));

            x_patch_here(j6_parse_ip_ge);
            x_patch_here(j6_lt0);
            x_patch_here(j6_gt9);

            x_mov_r64_rbpN32(0,-80);
            emit4(0x48,0x83,0xf8,0x03);
            int j6_bad_octetcount = x_jnz_rel32();
            x_lea_r64_rbpN32(3,-32);
            x_mov_r64_rbpN32(2,-72);
            x_mov_rbx_idx_dl(0);
            x_patch_here(j6_bad_octetcount);

            x_patch_here(j6_conf_open_fail);
            x_patch_here(j6_bytesread_le0);
            x_patch_here(j6_search_end);

           
            x_mov_r64_imm32(7,2);
            x_mov_r64_imm32(6,2);
            x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,41);
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j6_udp_fail = x_jl_rel32();
            x_mov_rbpN32_r64(-40,0);

            x_mov_qword_rbpN32_imm32(-128,3);
            x_mov_qword_rbpN32_imm32(-120,0);
            x_mov_r64_rbpN32(7,-40);
            x_mov_r64_imm32(6,1);
            x_mov_r64_imm32(2,20);
            x_lea_r10_rbpN32(-128);
            x_mov_r8d_imm32(16);
            x_mov_r64_imm32(0,54);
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
            x_mov_r64_imm32(0,44);
            emit2(0x0f,0x05);

            x_mov_r64_rbpN32(7,-40);
            x_lea_r64_rbpN32(6,-944);
            x_mov_r64_imm32(2,512);
            x_mov_r10d_imm32(0);
            x_mov_r8d_imm32(0);
            x_mov_r9d_imm32(0);
            x_mov_r64_imm32(0,45);
            emit2(0x0f,0x05);
            x_mov_rbpN32_r64(-64,0);

            x_mov_r64_rbpN32(7,-40);
            x_mov_r64_imm32(0,3);
            emit2(0x0f,0x05);

            x_mov_r64_rbpN32(0,-64);
            emit4(0x48,0x83,0xf8,0x00);
            int j6_recv_fail = x_jle_rel32();

            x_mov_qword_rbpN32_imm32(-72,12);
            int qname_loop6 = code_len;
            x_mov_r64_rbpN32(0,-72);
            x_mov_r64_rbpN32(1,-64);
            emit3(0x48,0x39,0xc8);
            int j6_qname_oob = x_jge_rel32();
            x_lea_r64_rbpN32(3,-944);
            x_mov_r64_rbpN32(0,-72);
            x_mov_al_rbx_idx(0);
            emit2(0x84,0xc0);
            int j6_qname_end = x_jz_rel32();
            emit3(0x0f,0xb6,0xc0);
            emit3(0x48,0xff,0xc0);
            x_mov_r64_rbpN32(1,-72);
            emit3(0x48,0x01,0xc8);
            x_mov_rbpN32_r64(-72,0);
            int j6_qname_back = x_jmp_rel32();
            patch_i32(j6_qname_back,(int32_t)(qname_loop6-(j6_qname_back+4)));

            x_patch_here(j6_qname_oob);
            x_patch_here(j6_qname_end);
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
            x_mov_rbpN32_r64(-80,0);

            x_mov_qword_rbpN32_imm32(-88,0);

            int rr_loop6 = code_len;
            x_mov_r64_rbpN32(0,-88);
            x_mov_r64_rbpN32(1,-80);
            emit3(0x48,0x39,0xc8);
            int j6_rr_done1 = x_jge_rel32();
            x_mov_r64_rbpN32(0,-72);
            x_mov_r64_rbpN32(1,-64);
            emit3(0x48,0x39,0xc8);
            int j6_rr_done2 = x_jge_rel32();

            x_lea_r64_rbpN32(3,-944);
            x_mov_r64_rbpN32(2,-72);
            x_mov_al_rbx_idx(2);
            emit2(0x24,0xc0);
            emit2(0x3c,0xc0);
            int j6_not_ptr = x_jnz_rel32();
            x_mov_r64_rbpN32(0,-72);
            emit4(0x48,0x83,0xc0,0x02);
            x_mov_rbpN32_r64(-72,0);
            int j6_name_done = x_jmp_rel32();

            x_patch_here(j6_not_ptr);
            int name_walk_loop6 = code_len;
            x_lea_r64_rbpN32(3,-944);
            x_mov_r64_rbpN32(2,-72);
            x_mov_al_rbx_idx(2);
            emit2(0x84,0xc0);
            int j6_name_walk_zero = x_jz_rel32();
            emit3(0x0f,0xb6,0xc0);
            emit3(0x48,0xff,0xc0);
            x_mov_r64_rbpN32(1,-72);
            emit3(0x48,0x01,0xc8);
            x_mov_rbpN32_r64(-72,0);
            int j6_name_walk_back = x_jmp_rel32();
            patch_i32(j6_name_walk_back,(int32_t)(name_walk_loop6-(j6_name_walk_back+4)));
            x_patch_here(j6_name_walk_zero);
            x_mov_r64_rbpN32(0,-72);
            emit3(0x48,0xff,0xc0);
            x_mov_rbpN32_r64(-72,0);
            x_patch_here(j6_name_done);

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
            x_mov_rbpN32_r64(-168,0);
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
            x_mov_rbpN32_r64(-176,0);
            emit3(0x48,0xff,0xc2);

            emit3(0x48,0x89,0xd0);
            emit3(0x48,0x29,0xd8);
            x_mov_rbpN32_r64(-72,0);

            x_mov_r64_rbpN32(0,-168);
            emit4(0x48,0x83,0xf8,0x1c);       /* cmp rr_type,28 (AAAA) */
            int j6_type_no = x_jnz_rel32();
            x_mov_r64_rbpN32(0,-176);
            emit4(0x48,0x83,0xf8,0x10);       /* cmp rr_rdlen,16 */
            int j6_rdlen_no = x_jnz_rel32();

           
            x_lea_r64_rbpN32(1,-976);         /* rcx = &found_ip6 */
            emit3(0x48,0x8b,0x02);            /* rax = [rdx] (bytes 0-7) */
            emit3(0x48,0x89,0x01);            /* [rcx] = rax */
            emit4(0x48,0x8b,0x42,0x08);       /* rax = [rdx+8] (bytes 8-15) */
            emit3(0x48,0x89,0x41); emit1(0x08); /* [rcx+8] = rax */

            x_lea_r64_rbpN32(3,-1024);        /* sockaddr_in6 */
            emit4(0x66,0xc7,0x03,0x0a); emit1(0x00); /* family = AF_INET6 */
            x_mov_r64_rbpN32(0,-24);          /* port */
            emit2(0x86,0xc4);
            emit4(0x66,0x89,0x43,0x02);
            emit1(0xc7); emit1(0x43); emit1(0x04); emit_i32(0); /* flowinfo = 0 */
            x_lea_r64_rbpN32(1,-976);         /* rcx = &found_ip6 (again, rbx got overwritten above) */
            emit3(0x48,0x8b,0x01);            /* rax = found_ip6[0..7] */
            emit3(0x48,0x89,0x43); emit1(0x08); /* sockaddr+8 = rax */
            emit4(0x48,0x8b,0x41,0x08);       /* rax = found_ip6[8..15] */
            emit3(0x48,0x89,0x43); emit1(0x10); /* sockaddr+16 = rax */
            emit1(0xc7); emit1(0x43); emit1(0x18); emit_i32(0); /* scope_id = 0 */

            /* non-blocking connect + poll(3s) + SO_ERROR, identical
               shape to the A-record version, just AF_INET6/28 bytes */
            x_mov_r64_imm32(7,10);            /* AF_INET6 */
            x_mov_r64_imm32(6,1|0x800);       /* SOCK_STREAM|SOCK_NONBLOCK */
            x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,41);
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j6_this_socket_fail = x_jl_rel32();
            x_mov_rbpN32_r64(-112,0);

            x_mov_r64_rbpN32(7,-112);
            x_lea_r64_rbpN32(6,-1024);
            x_mov_r64_imm32(2,28);            /* sizeof(sockaddr_in6) */
            x_mov_r64_imm32(0,42);
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x00);
            int j6_connect_immediate_ok = x_jge_rel32();

            x_mov_r64_rbpN32(0,-112);
            emit1(0x89); emit1(0x85); emit_i32(-168);
            emit1(0x66); emit1(0xc7); emit1(0x85); emit_i32(-164); emit1(0x04); emit1(0x00);
            emit1(0x66); emit1(0xc7); emit1(0x85); emit_i32(-162); emit1(0x00); emit1(0x00);
            x_lea_r64_rbpN32(7,-168);
            x_mov_r64_imm32(6,1);
            x_mov_r64_imm32(2,3000);
            x_mov_r64_imm32(0,7);
            emit2(0x0f,0x05);
            emit4(0x48,0x83,0xf8,0x01);
            int j6_poll_fail = x_jnz_rel32();

            emit1(0x0f); emit1(0xb7); emit1(0x85); emit_i32(-162);
            emit1(0xa9); emit_i32(4);
            int j6_no_pollout = x_jz_rel32();

            x_mov_r64_rbpN32(7,-112);
            x_mov_r64_imm32(6,1);
            x_mov_r64_imm32(2,4);
            x_lea_r10_rbpN32(-176);
            emit1(0xc7); emit1(0x85); emit_i32(-172); emit_i32(4);
            x_lea_r8_rbpN32(-172);
            x_mov_r64_imm32(0,55);
            emit2(0x0f,0x05);
            emit1(0x8b); emit1(0x85); emit_i32(-176);
            emit2(0x85,0xc0);
            int j6_so_error = x_jnz_rel32();

            x_patch_here(j6_connect_immediate_ok);
            x_mov_r64_rbpN32(7,-112);
            x_mov_r64_imm32(6,4);
            x_mov_r64_imm32(2,0);
            x_mov_r64_imm32(0,72);
            emit2(0x0f,0x05);

            x_mov_r64_rbpN32(0,-112);
            int j6_final_ok = x_jmp_rel32();

            x_patch_here(j6_poll_fail);
            x_patch_here(j6_no_pollout);
            x_patch_here(j6_so_error);
            x_mov_r64_rbpN32(7,-112);
            x_mov_r64_imm32(0,3);
            emit2(0x0f,0x05);
            int j6_after_close = x_jmp_rel32();

            x_patch_here(j6_type_no);
            x_patch_here(j6_rdlen_no);
            x_patch_here(j6_this_socket_fail);
            x_patch_here(j6_after_close);
            x_mov_r64_rbpN32(0,-72);
            x_mov_r64_rbpN32(1,-176);
            emit3(0x48,0x01,0xc8);
            x_mov_rbpN32_r64(-72,0);

            x_mov_r64_rbpN32(0,-88);
            emit3(0x48,0xff,0xc0);
            x_mov_rbpN32_r64(-88,0);
            int j6_rr_back = x_jmp_rel32();
            patch_i32(j6_rr_back,(int32_t)(rr_loop6-(j6_rr_back+4)));

            x_patch_here(j6_udp_fail);
            x_patch_here(j6_recv_fail);
            x_patch_here(j6_rr_done1);
            x_patch_here(j6_rr_done2);
            x_mov_r64_imm32(0,-1);

            x_patch_here(j6_final_ok);
            x_mov_rsp_rbp(); x_pop_rbp(); x_ret();
        }

       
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

   
    if(g_target==TARGET_MACOS){
       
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

}


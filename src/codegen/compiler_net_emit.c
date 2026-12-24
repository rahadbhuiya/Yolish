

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


static void emit_net_helpers(void) {
    if (g_target == TARGET_LINUX) {
        emit_net_linux_tcp();
        emit_net_linux_udp();
    }
    if (g_target == TARGET_MACOS) {
        emit_net_macos();
    }
}

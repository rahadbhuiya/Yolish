#include "yolish.h"
#include "vm.h"
#include "bcompiler.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

char g_src_dir[512] = {0};

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
    if (size > 65536) return 0;

    char *src = (char *)malloc(size + 1);
    if (!src) return 0;
    if (size > 0) memcpy(src, data, size);
    src[size] = '\0';

    ys_parse_error_reset();
    parser_pool_save();

    Lexer l;
    lex_init(&l, src, (int)size);
    Node *prog = parse_program(&l);
    if (prog && ys_parse_error_count() == 0) {
        (void)ys_emit_c(prog, "/dev/null");
        Chunk chunk;
        chunk_init(&chunk);
        (void)bcompile_program(prog, &chunk);
        for (int i = 0; i < chunk.kcount; i++) {
            if ((chunk.constants[i].type == YS_STR || chunk.constants[i].type == YS_ERR ||
                 chunk.constants[i].type == YS_ENUM) &&
                chunk.constants[i].sval) {
                free(chunk.constants[i].sval);
            }
        }
        free(chunk.code);
        free(chunk.lines);
        free(chunk.constants);
    }

    parser_pool_restore();
    free(src);
    return 0;
}

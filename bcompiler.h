#ifndef YOLISH_BCOMPILER_H
#define YOLISH_BCOMPILER_H

#include "bytecode.h"

int bcompile_program(Node *prog, Chunk *out_chunk);

#endif
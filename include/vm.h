#ifndef YOLISH_VM_H
#define YOLISH_VM_H

#include "bytecode.h"

typedef enum { VM_OK, VM_COMPILE_ERROR, VM_RUNTIME_ERROR } VMResult;

VMResult vm_interpret(Node *prog);

#endif
#ifndef TABLE_H
#define TABLE_H
#include "cpu.h"
typedef struct { u32 addr; GuestFn fn; int root; } Entry;
extern const Entry g_table[];
extern const unsigned g_count;
extern const char *const g_imports[];
/* shared libraries (FMOD): the generated table.c of a module defines g_table_<name> and so on */
typedef struct { const char *name; u32 addr; } ModuleExport;
#endif

/* Internal checked memory access; not part of the public mod ABI. */
#pragma once
#include "e1400core.h"
int e1400_memory_read(const void *address, void *out, size_t size);
E1400Result e1400_memory_write(void *address, const void *bytes, size_t size);
/* Continuing after a failed rollback would expose a half-patched process. */
void e1400_changes_fatal(const char *operation);
#ifdef E1400PATCH_TESTING
/* Test-runtime only: fail the nth protect/write/flush/restore/hook operation.
 * The high bit of nth requests a persistent failure for fatal-rollback tests. */
__declspec(dllexport) void __cdecl e1400_test_fail_operation(int operation, unsigned nth);
int e1400_test_should_fail(int operation);
#else
#define e1400_test_should_fail(operation) 0
#endif
E1400Result e1400_memory_flush(const void *address, size_t size);
int e1400_memory_protections(const void *address, size_t size, DWORD out[2]);
/* Restore the captured protections; an unrecoverable error terminates safely. */
E1400Result e1400_memory_restore_protections(void *address, size_t size, const DWORD old[2]);

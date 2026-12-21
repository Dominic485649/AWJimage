// The pinned static libaom exports its four memory entry points together
// in aom_mem.c.obj. Resolve them together here, before the archive, so the
// encoder can report a rejected request without parsing a diagnostic string.
// Keep the upstream size guard and alignment. Each synchronous submitter
// owns its ledger; never charge a concurrent conversion to a different job.
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>

#ifdef _MSC_VER
#define AWJ_LOCAL __declspec(thread)
#else
#define AWJ_LOCAL _Thread_local
#endif

typedef struct {
    uint64_t generation, available;
    int enabled, denied;
} GridLedger;
static AWJ_LOCAL GridLedger ledger;

void awjGridBegin(uint64_t available)
{
    ++ledger.generation;
    ledger.available = available;
    ledger.enabled = available != UINT64_MAX;
    ledger.denied = 0;
}

int awjGridEnd(void)
{
    ledger.enabled = 0;
    return ledger.denied;
}

typedef struct {
    void *base;
    GridLedger *owner;
    uint64_t generation;
    size_t bytes;
} Allocation;

static void *allocate(size_t alignment, size_t bytes, int zero)
{
    const uint64_t maximum = sizeof(size_t) == 8 ? UINT64_C(8589934592) : UINT64_C(2147418112);
    if (alignment < sizeof(void *)) alignment = sizeof(void *);
    if ((alignment & (alignment - 1)) || alignment > maximum - sizeof(Allocation) ||
        bytes > maximum - sizeof(Allocation) - alignment + 1) return NULL;
    const size_t total = bytes + sizeof(Allocation) + alignment - 1;
    if (ledger.enabled && total > ledger.available) {
        ledger.denied = 1;
        return NULL;
    }
    void *base = zero ? calloc(1, total) : malloc(total);
    if (!base) {
        if (ledger.enabled) ledger.denied = 1;
        return NULL;
    }
    const uintptr_t aligned = ((uintptr_t)base + sizeof(Allocation) + alignment - 1) & ~(uintptr_t)(alignment - 1);
    Allocation *record = (Allocation *)aligned - 1;
    record->base = base;
    record->bytes = total;
    record->generation = ledger.generation;
    record->owner = ledger.enabled ? &ledger : NULL;
    if (ledger.enabled) ledger.available -= total;
    return (void *)aligned;
}

void *aom_memalign(size_t alignment, size_t bytes) { return allocate(alignment, bytes, 0); }
void *aom_malloc(size_t bytes) { return allocate(32, bytes, 0); }
void *aom_calloc(size_t count, size_t bytes)
{
    if (count && bytes > SIZE_MAX / count) return NULL;
    return allocate(32, count * bytes, 1);
}

void aom_free(void *pointer)
{
    if (!pointer) return;
    Allocation *record = (Allocation *)pointer - 1;
    if (ledger.enabled && record->owner == &ledger && record->generation == ledger.generation)
        ledger.available += record->bytes;
    free(record->base);
}

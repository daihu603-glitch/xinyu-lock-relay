#include "lock_diag.h"
#include <stdatomic.h>
#include "esp_timer.h"

static atomic_uint s_seen[DIAG_COUNT];

static unsigned seconds(void)
{
    return (unsigned)(esp_timer_get_time() / 1000000) + 1;
}

void lock_diag_mark(lock_diag_item_t item, bool observed)
{
    atomic_store(&s_seen[item], observed ? seconds() : 0);
}

uint32_t lock_diag_snapshot(void)
{
    static const unsigned limit[DIAG_COUNT] = {4, 0, 2};
    const unsigned now = seconds();
    uint32_t flags = 0;
    for (unsigned i = 0; i < DIAG_COUNT; ++i) {
        unsigned seen = atomic_load(&s_seen[i]);
        if (seen && (!limit[i] || now - seen <= limit[i])) flags |= 1U << i;
    }
    return flags;
}

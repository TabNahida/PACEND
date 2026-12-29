#pragma once

#ifdef PACEND_MIMALLOC
#include <mimalloc.h>
#include <sys/prctl.h>
#endif

namespace pacend
{
// Use the same Linux allocation policy in the server and the standalone PACE control.
inline void configure_allocator()
{
#ifdef PACEND_MIMALLOC
    mi_option_set_default(mi_option_allow_thp, 0);
    mi_option_set_default(mi_option_purge_delay, 25);
#ifdef PR_SET_THP_DISABLE
    // mimalloc may have already initialized before main.
    if (!mi_option_is_enabled(mi_option_allow_thp))
    {
        (void)::prctl(PR_SET_THP_DISABLE, 1L, 0L, 0L, 0L);
    }
#endif
#endif
}
} // namespace pacend

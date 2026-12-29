#pragma once
#include <sys/syscall.h>
#include <unistd.h>

// glibc < 2.25 lacks this wrapper. PACE already handles EINTR and ENOSYS.
static inline ssize_t getrandom(void *buffer, size_t length, unsigned int flags)
{
    return syscall(SYS_getrandom, buffer, length, flags);
}

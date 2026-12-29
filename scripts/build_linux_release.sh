#!/usr/bin/env bash
# Run inside the temporary source tree created by build_release.sh.
set -euo pipefail
arch=$(uname -m)
case "$arch" in
    x86_64) platform=linux-64; digest=ac4e93e4e20c41525042e7c789efc6a3a615a954dfed52afebe83ddafe4199ad ;;
    aarch64) platform=linux-aarch64; digest=e36cb66243374ea21d98a635e5ed697f270e0b0d4007972512bab2a10bad2174 ;;
    *) echo "Unsupported Linux architecture" >&2; exit 2 ;;
esac

# The EL7 compiler cannot build C++23. Keep GCC and the target libc independent.
export MAMBA_ROOT_PREFIX="$PWD/mamba"
curl -fsSL --retry 3 "https://micro.mamba.pm/api/micromamba/$platform/2.10.0" -o mamba.tar.bz2
echo "$digest  mamba.tar.bz2" | sha256sum -c -
tar xjf mamba.tar.bz2 bin/micromamba
bin/micromamba create --no-rc -y -p "$PWD/toolchain" --override-channels -c conda-forge \
    "gxx_${platform}=14.4.0" "libstdcxx-devel_${platform}=14.4.0" "sysroot_${platform}=2.17"

# Use GCC's built-in specs. The conda override embeds its temporary prefix as RPATH.
triple="$arch-conda-linux-gnu"
compiler="$PWD/toolchain/bin/$triple"
specs="$PWD/toolchain/lib/gcc/$triple/14.4.0/specs"
mv "$specs" "$specs.conda"
for tool in gcc g++ cc c++ ar ranlib strip ld; do
    ln -s "$compiler-$tool" "bin/$tool"
done
export PATH="$PWD/bin:$PATH"
inc=$(gcc -print-sysroot)/usr/include
test "$inc" -ef "$PWD/toolchain/$triple/sysroot/usr/include"

# PACE uses newer rtnetlink attributes. Only replace kernel UAPI headers, never
# the glibc headers or libraries. Some distributions still ship a C-only cast.
for name in linux asm-generic asm; do
    source="/usr/include/$name"
    if [[ ! -d $source ]]; then source="/usr/include/$arch-linux-gnu/$name"; fi
    mv "$inc/$name" "$inc/$name.el7"
    cp -RL "$source" "$inc/$name"
done
sed -i 's/return (void \*)e + e->target_offset;/return (struct xt_entry_target *)((char *)e + e->target_offset);/' \
    "$inc/linux/netfilter_ipv6/ip6_tables.h"

# Supply the missing libc wrapper for PACE 1.4.1 in this private sysroot only.
if [[ ! -f $inc/sys/random.h ]]; then
    cp scripts/glibc217/random.h "$inc/sys/random.h"
fi
bash scripts/build_release_binary.sh "$1" "$2" "--ldflags=-static-libstdc++ -static-libgcc"

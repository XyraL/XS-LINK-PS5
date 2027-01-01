#!/bin/sh
# Builds link-host.dll for the Windows program, on Linux. Needs clang, lld-link and llvm-dlltool, and nothing of Windows.
#     server/windows/build.sh <folder for the DLL>
set -e
cd "$(dirname "$0")/../.."
OUT=${1:-build}
V=${LLVM_VERSION:+-$LLVM_VERSION}
rm -rf "$OUT/windows"
mkdir -p "$OUT/windows"
library() { # name, then what is in it
    name=$1
    shift
    { echo "LIBRARY $name.dll"; echo EXPORTS; printf '%s\n' "$@"; } > "$OUT/windows/$name.def"
    "llvm-dlltool$V" -m i386:x86-64 -d "$OUT/windows/$name.def" -l "$OUT/windows/$name.lib"
}
library kernel32 GetTickCount64
library ws2_32 WSAStartup WSAIoctl WSAGetLastError socket closesocket ioctlsocket setsockopt bind connect getsockname recvfrom sendto send recv htons ntohs
library bcrypt BCryptGenRandom
library msvcrt memcpy memmove memset memcmp strlen strcmp strncmp strchr strstr
for file in link/*.c server/host.c server/windows/start.c; do
    "clang$V" --target=x86_64-pc-windows-msvc -std=c11 -O2 -Wall -Wextra -Werror -Wno-incompatible-library-redeclaration \
        -DXL_NO_WINDOWS_HEADERS -DLINK_DLL -mno-stack-arg-probe -isystem server/windows -c "$file" \
        -o "$OUT/windows/$(basename "$file" .c).obj"
done
"lld-link$V" /nologo /dll /entry:start /nodefaultlib /Brepro /noimplib "/out:$OUT/link-host.dll" \
    "$OUT"/windows/*.obj "$OUT"/windows/*.lib
ls -l "$OUT/link-host.dll"

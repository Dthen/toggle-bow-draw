#!/usr/bin/env bash
set -euo pipefail
cd -- "$(dirname -- "$0")"
mkdir -p out/obj out/SKSE/Plugins
clang++ -std=c++20 -Wall -Wextra -Werror tests.cpp -o out/obj/toggle-tests
out/obj/toggle-tests
clang++ -std=c++20 -fdeclspec -Wno-ignored-attributes -fno-strict-aliasing \
    -Wall -Wextra -Werror hook_tests.cpp -o out/obj/hook-tests
out/obj/hook-tests
llvm-dlltool -m i386:x86-64 -d kernel32.def -l out/obj/kernel32.lib
clang++ --target=x86_64-pc-windows-msvc -std=c++20 -O2 -ffreestanding \
    -fno-exceptions -funwind-tables -fno-rtti -fno-stack-protector -fno-threadsafe-statics \
    -fno-strict-aliasing -fms-extensions -Wall -Wextra -Werror -c plugin.cpp -o out/obj/plugin.obj
lld-link /dll /noentry /nodefaultlib /dynamicbase /nxcompat /machine:x64 \
    /out:out/SKSE/Plugins/ToggleBowDraw.dll /implib:out/obj/ToggleBowDraw.lib \
    out/obj/plugin.obj out/obj/kernel32.lib
llvm-readobj --file-headers --coff-exports --coff-imports out/SKSE/Plugins/ToggleBowDraw.dll

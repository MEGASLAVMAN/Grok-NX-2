#!/bin/sh
# compila os modulos, gera a tabela de simbolos do carregador e depois o carregador
set -e
export PATH=/opt/devkitpro/devkitA64/bin:$PATH
export DEVKITPRO=/opt/devkitpro
cd "$(dirname "$0")"
LIBNX=$DEVKITPRO/libounce
mkdir -p gen build
for src in module/*.cpp; do
    aarch64-none-elf-g++ -O2 -Wall -march=armv8-a -mtp=soft -fPIC -shared -nostdlib -fno-exceptions -fno-rtti \
        -fno-stack-protector -fvisibility=hidden -std=gnu++17 -D__SWITCH__ -I$LIBNX/include -Imodule \
        -Wl,-T,module/module.ld -Wl,--build-id=none "$src" -o "${src%.cpp}.elf"
done
# simbolos: lista fixa + libnx/libstdc++ uteis + o que os modulos atuais pedem
{
    tr ' ' '\n' < exports.txt
    aarch64-none-elf-nm --defined-only $LIBNX/lib/libounce_core.a 2>/dev/null |
        awk '$2=="T" && $3 ~ /^(svc|sm[A-Z]|service|virtmem|thread|mutex|condvar|caps|hid|pad|armD|armI|armGet|fs[A-Z]|psm|ts[A-Z]|pmdmnt|pminfo)/ {print $3}'
    aarch64-none-elf-nm --defined-only "$(aarch64-none-elf-g++ -march=armv8-a -mtp=soft -fPIE -print-file-name=libstdc++.a)" 2>/dev/null |
        awk '$2 ~ /^[TW]$/ && $3 ~ /^(_Znwm$|_Znam$|_ZdlPv|_ZdaPv|__cxa_guard|_ZNK?St7__cxx1112basic_stringIc|_ZSt[0-9]+__throw_)/ {print $3}'
    for m in module/*.elf; do aarch64-none-elf-nm -D --undefined-only "$m" | awk '$1=="U" && $2!="gb_log" {print $2}'; done
    echo gb_log
} | grep -v '^$' | sort -u > gen/symbols.txt
awk 'BEGIN { print "    .section .data.rel.ro,\"aw\"\n    .balign 8\n    .global g_gbExports\ng_gbExports:" }
     { printf "    .quad .Ln%d\n    .quad %s\n", NR, $1; name[NR]=$1; n=NR }
     END { print "    .global g_gbExportCount\ng_gbExportCount:\n    .quad " n "\n    .section .rodata";
           for (i=1;i<=n;i++) printf ".Ln%d: .asciz \"%s\"\n", i, name[i] }' gen/symbols.txt > gen/exports.s
make
ls -l grok-loader.nso module/*.elf

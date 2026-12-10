#!/usr/bin/env bash
# ============================================================================
# Calculadora (.app externo) - compila SO este aplicativo.
#
# NAO faz parte do compilar.sh principal: o resultado nao entra na ISO nem no
# pacote de atualizacao. O calculadora.app gerado aqui e instalado no Mailos
# em runtime (pasta /aplicativos) e o sistema so o conhece depois disso.
# ============================================================================
set -euo pipefail

RAIZ="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
cd "$RAIZ"

CFLAGS=(
    -m32 -std=gnu11 -O2 -ffreestanding -fno-pie -fno-pic -fwrapv
    -fno-stack-protector -fno-builtin -fno-omit-frame-pointer
    -mno-sse -mno-mmx -mno-80387 -msoft-float -nostdlib
    -Wall -Wextra
    -I../../src/include
)

gcc "${CFLAGS[@]}" -c calculadora.c -o calculadora.o
ld -m elf_i386 -T ../../src/userspace/programa.ld -o calculadora.elf calculadora.o
objcopy -O binary calculadora.elf calculadora.app
rm -f calculadora.o calculadora.elf

echo "gerado: $RAIZ/calculadora.app ($(stat -c %s calculadora.app) bytes)"
echo "para publicar no GitHub Releases (a pagina web recusa .app, a API nao):"
echo "  gh release upload <tag> calculadora.app --repo MailonSuszek/Mailos-pacotes"

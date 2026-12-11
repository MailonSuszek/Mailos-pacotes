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
    -I../../src/include -I../../grafico
)

gcc "${CFLAGS[@]}" -c calculadora.c -o calculadora.o
ld -m elf_i386 -T ../../src/userspace/app_externo.ld -o calculadora.elf calculadora.o
objcopy -O binary calculadora.elf calculadora.app
rm -f calculadora.o calculadora.elf

# .comp (arquivo compactado do sistema, formato do kernel): so é regravado
# quando o .app muda. O LZSS é determinístico - se o conteúdo novo for igual
# ao atual, o arquivo fica intacto (nada para commitar).
COMP=calculadora.app.comp
if [ -f ../../ferramentas/comp.py ]; then
    python3 ../../ferramentas/comp.py compactar calculadora.app \
        /tmp/calculadora.app.comp.novo >/dev/null
    if cmp -s /tmp/calculadora.app.comp.novo "$COMP"; then
        rm -f /tmp/calculadora.app.comp.novo
        echo "mantido: $RAIZ/$COMP (sem alteracao)"
    else
        mv /tmp/calculadora.app.comp.novo "$COMP"
        echo "gerado:  $RAIZ/$COMP ($(stat -c %s "$COMP") bytes)"
    fi
else
    echo "AVISO: ferramentas/comp.py nao encontrado; $COMP nao regenerado." >&2
fi

echo "gerado: $RAIZ/calculadora.app ($(stat -c %s calculadora.app) bytes)"
echo "para publicar no GitHub Releases: rode o compilar.sh do Mailos"
echo "  (ele envia o calculadora.app.comp para a release calculadora.app)"

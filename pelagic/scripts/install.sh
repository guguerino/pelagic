#!/bin/bash
# Instala a build atual como UNICA versao: /Applications/Pelagic.app (substitui a anterior).
# Uso: pelagic/scripts/install.sh [arm64|x86_64]
set -euo pipefail
ARCH="${1:-arm64}"; ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SRC="$ROOT/build/$ARCH/OrcaSlicer/OrcaSlicer.app"; DST="/Applications/Pelagic.app"
[ -d "$SRC" ] || { echo "ERRO: $SRC nao existe. Rode ./build_release_macos.sh -s -a $ARCH -x" >&2; exit 1; }
# o plugin oficial precisa estar dentro do app e bater com o lock
"$ROOT/pelagic/scripts/require-plugin.sh" "$SRC/Contents/MacOS/libFlashNetwork.dylib" "$ARCH"
[ -f "$SRC/Contents/Resources/data/FLASHNETWORK9.DAT" ] || { echo "ERRO: DAT do plugin ausente no app" >&2; exit 1; }
# encerra somente o Pelagic instalado (o executavel interno ainda se chama OrcaSlicer; nao mexe em outro OrcaSlicer)
pkill -f "/Applications/Pelagic.app/Contents/MacOS/" 2>/dev/null || true
rm -rf "$DST"
ditto "$SRC" "$DST"
xattr -dr com.apple.quarantine "$DST" 2>/dev/null || true
codesign --verify --deep "$DST" >/dev/null 2>&1 && echo "assinatura ad hoc ok" || echo "AVISO: assinatura nao verificada"
echo "OK: instalado em $DST"

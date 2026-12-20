#!/bin/bash
# Coloca o plugin oficial Flashforge (e o .DAT que ele exige) dentro de um Pelagic.app.
# Uso: bundle-plugin.sh <Pelagic.app|OrcaSlicer.app> <arm64|x86_64>
# Falha (e nada e empacotado) se o plugin oficial estiver ausente ou fora do plugin.lock.
set -euo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$(cd "$HERE/../.." && pwd)"
APP="${1:?uso: bundle-plugin.sh <app> <arch>}"; ARCH="${2:?uso: bundle-plugin.sh <app> <arch>}"
case "$ARCH" in arm64) DIR=macos-arm64 ;; x86_64) DIR=macos-x86_64 ;; *) echo "arch invalida: $ARCH" >&2; exit 1 ;; esac
LIB="$ROOT/third_party/flashforge/$DIR/libFlashNetwork.dylib"
DAT="$ROOT/third_party/flashforge/data/FLASHNETWORK9.DAT"
"$HERE/require-plugin.sh" "$LIB" "$ARCH"
[ -f "$DAT" ] || { echo "ERRO: $DAT ausente." >&2; exit 4; }
[ -d "$APP/Contents/MacOS" ] || { echo "ERRO: $APP nao parece um .app" >&2; exit 5; }
cp -f "$LIB" "$APP/Contents/MacOS/libFlashNetwork.dylib"
mkdir -p "$APP/Contents/Resources/data"
cp -f "$DAT" "$APP/Contents/Resources/data/FLASHNETWORK9.DAT"
# O dylib oficial NAO e reassinado: mantem a assinatura/notarizacao da Flashforge.
# O app e assinado (ad hoc, sem --deep) depois de modificado, para o macOS aceitar o bundle local.
codesign --force --sign - "$APP" >/dev/null 2>&1 || echo "AVISO: nao consegui assinar $APP (ad hoc)" >&2
codesign --verify "$APP/Contents/MacOS/libFlashNetwork.dylib" >/dev/null 2>&1 && echo "OK: assinatura original da Flashforge preservada no plugin"
echo "OK: plugin oficial empacotado em $APP"

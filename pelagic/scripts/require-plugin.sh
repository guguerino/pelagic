#!/bin/bash
# Portao: falha se o plugin oficial Flashforge nao estiver presente e valido.
# Uso: require-plugin.sh <caminho-da-libFlashNetwork.dylib> [arquitetura-esperada]
# Chamado por build, empacotamento e release. Sem plugin valido, nada e gerado nem publicado.
set -euo pipefail
LOCK="$(cd "$(dirname "$0")/.." && pwd)/plugin.lock"
LIB="${1:-}"; WANT_ARCH="${2:-}"
[ -n "$LIB" ] && [ -f "$LIB" ] || { echo "ERRO: plugin oficial ausente ($LIB). Build/release bloqueado." >&2; exit 1; }
HASH=$(shasum -a 256 "$LIB" | awk '{print $1}')
if ! grep -q "^sha256=$HASH$" "$LOCK" && ! grep -q "^accepted_sha256=$HASH$" "$LOCK"; then
  echo "ERRO: hash do plugin ($HASH) nao consta em plugin.lock. Revise e atualize o lock conscientemente." >&2; exit 2
fi
ARCHS=$(lipo -archs "$LIB" 2>/dev/null || true)
if [ -n "$WANT_ARCH" ] && ! echo "$ARCHS" | grep -qw "$WANT_ARCH"; then
  echo "ERRO: plugin tem arquitetura '$ARCHS', mas a build exige '$WANT_ARCH'." >&2; exit 3
fi
echo "OK: plugin oficial valido ($ARCHS, sha256 ${HASH:0:12}...)"

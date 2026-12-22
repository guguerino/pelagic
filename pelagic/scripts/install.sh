#!/bin/bash
# Instala a build atual. Dois canais, que nunca se misturam:
#   stable (azul)    -> /Applications/Pelagic.app       so quando o Gustavo pedir uma versao estavel nova
#   test   (vermelho)-> /Applications/Pelagic Test.app  padrao: todo teste de desenvolvimento vai para ca
# Uso: pelagic/scripts/install.sh [arm64|x86_64] [test|stable]
set -euo pipefail
ARCH="${1:-arm64}"; CHANNEL="${2:-test}"; ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
SRC="$ROOT/build/$ARCH/OrcaSlicer/OrcaSlicer.app"
case "$CHANNEL" in
  stable) DST="/Applications/Pelagic.app" ;;
  test)   DST="/Applications/Pelagic Test.app" ;;
  *) echo "canal invalido: $CHANNEL (use test ou stable)" >&2; exit 1 ;;
esac
[ -d "$SRC" ] || { echo "ERRO: $SRC nao existe. Rode ./build_release_macos.sh -s -a $ARCH -x" >&2; exit 1; }
# o plugin oficial precisa estar dentro do app e bater com o lock
"$ROOT/pelagic/scripts/require-plugin.sh" "$SRC/Contents/MacOS/libFlashNetwork.dylib" "$ARCH"
[ -f "$SRC/Contents/Resources/data/FLASHNETWORK9.DAT" ] || { echo "ERRO: DAT do plugin ausente no app" >&2; exit 1; }
# encerra somente o app do canal que esta sendo instalado (nao mexe no outro canal, nem em OrcaSlicer/Flash Studio)
pkill -f "$DST/Contents/MacOS/" 2>/dev/null || true
rm -rf "$DST"
ditto "$SRC" "$DST"
xattr -dr com.apple.quarantine "$DST" 2>/dev/null || true
# o executavel tambem se chama Pelagic (aparece no firewall do macOS, Monitor de Atividade, relatorios de erro)
if [ -f "$DST/Contents/MacOS/OrcaSlicer" ]; then
  mv "$DST/Contents/MacOS/OrcaSlicer" "$DST/Contents/MacOS/Pelagic"
  /usr/libexec/PlistBuddy -c "Set :CFBundleExecutable Pelagic" "$DST/Contents/Info.plist"
fi
# o catalogo de traducao e carregado como "Pelagic" (SLIC3R_APP_KEY); os .mo vem nomeados OrcaSlicer.mo
for d in "$DST"/Contents/Resources/i18n/*/; do [ -f "$d/OrcaSlicer.mo" ] && cp "$d/OrcaSlicer.mo" "$d/Pelagic.mo"; done
# pt_BR: recompila a partir do .po do repositorio (traducoes ajustadas do Pelagic)
if command -v msgfmt >/dev/null && [ -f "$ROOT/localization/i18n/pt_BR/OrcaSlicer_pt_BR.po" ]; then
  msgfmt -o "$DST/Contents/Resources/i18n/pt_BR/Pelagic.mo" "$ROOT/localization/i18n/pt_BR/OrcaSlicer_pt_BR.po" 2>/dev/null || true
fi
# canal de teste: icone, imagens e cores em vermelho + nome "Pelagic Test" (so na copia instalada)
if [ "$CHANNEL" = test ]; then python3 "$ROOT/pelagic/scripts/make-test-channel.py" "$DST"; fi
# Assinatura estavel (pelagic/scripts/setup-signing.sh): mantem o "Permitir sempre" do Chaveiro entre instalacoes.
if security find-identity -p codesigning 2>/dev/null | grep -q "Pelagic Local Signing"; then
  codesign --force --deep --identifier com.guguerino.pelagic --sign "Pelagic Local Signing" "$DST" >/dev/null 2>&1 \
    && echo "assinado com 'Pelagic Local Signing' (estavel)" || echo "AVISO: falha ao assinar com a identidade local; ficou ad hoc"
else
  echo "AVISO: sem identidade local de assinatura; o Chaveiro vai perguntar a cada instalacao. Rode pelagic/scripts/setup-signing.sh uma vez."
fi
codesign --verify --deep "$DST" >/dev/null 2>&1 && echo "assinatura ok" || echo "AVISO: assinatura nao verificada"
echo "OK: instalado em $DST (canal $CHANNEL)"

# Os .app da pasta de build (e os validadores de perfil) entram no Launch Services e aparecem
# como "Orca Slicer" no "Abrir com". Tira todos do registro; so os de /Applications devem ficar.
LSREG=/System/Library/Frameworks/CoreServices.framework/Frameworks/LaunchServices.framework/Support/lsregister
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
find "$ROOT/build" -name "*.app" -maxdepth 5 -prune 2>/dev/null | while read -r a; do "$LSREG" -u "$a" >/dev/null 2>&1; done
echo "Launch Services: apps da pasta de build removidos do 'Abrir com'"

#!/bin/bash
# Teste de ABI do plugin oficial: sobe uma impressora falsa em 127.0.0.1:18898 e chama o plugin real com os structs
# que o Pelagic usa. Confere (1) a leitura do /detail e (2) o JSON que o plugin envia nos comandos de controle e envio.
# Uso: run.sh [arm64|x86_64]   (precisa de clang++ e python3; nao toca em nenhuma impressora real)
set -euo pipefail
ARCH="${1:-arm64}"; HERE="$(cd "$(dirname "$0")" && pwd)"; ROOT="$(cd "$HERE/../../.." && pwd)"
LIB="$ROOT/third_party/flashforge/macos-$ARCH/libFlashNetwork.dylib"; DAT="$ROOT/third_party/flashforge/data/FLASHNETWORK9.DAT"
"$ROOT/pelagic/scripts/require-plugin.sh" "$LIB" "$ARCH"
W="$(mktemp -d)"; trap 'lsof -ti :18898 | xargs kill 2>/dev/null || true; rm -rf "$W"' EXIT
clang++ -std=c++17 -arch "$ARCH" -I"$ROOT/src" -o "$W/detail" "$HERE/abi_detail_ctrl.cpp"
clang++ -std=c++17 -arch "$ARCH" -I"$ROOT/src" -o "$W/send" "$HERE/abi_send.cpp"
head -c 20000 /dev/urandom > "$W/test.3mf"
python3 "$HERE/mock_printer.py" 2> "$W/server.log" & sleep 1
"$W/detail" "$LIB" "$DAT" | tee "$W/detail.out"
"$W/send" "$LIB" "$DAT" "$W/test.3mf" | grep -v '^progress' | tee "$W/send.out"
fail=0
grep -q "cap=123456789012 location=lab status=printing" "$W/detail.out" || { echo "FALHA: layout do detail"; fail=1; }
grep -q "right=211.50/215.00 plat=61.50/65.00 chamber=33.25/40.00" "$W/detail.out" || { echo "FALHA: temperaturas"; fail=1; }
grep -q "slot 2 has=1 PETG #00FF00" "$W/detail.out" || { echo "FALHA: slots IFS"; fail=1; }
grep -q '"zAxisCompensation":7E-2,"speed":125,"chamberFan":33,"coolingFan":71,"coolingLeftFan":52' "$W/server.log" || { echo "FALHA: ctrl print"; fail=1; }
grep -q '"cmd":"temperatureCtl_cmd","args":{"platform":61,"rightNozzle":212' "$W/server.log" || { echo "FALHA: ctrl temp"; fail=1; }
grep -q '/uploadGcode {"serialNumber": "SN123"' "$W/server.log" || { echo "FALHA: upload"; fail=1; }
[ "$(grep -c ' rc=0' "$W/detail.out")" -ge 17 ] || { echo "FALHA: algum comando retornou erro"; fail=1; }
[ "$fail" = 0 ] && echo "OK: ABI do plugin confere com os structs do Pelagic" || exit 1

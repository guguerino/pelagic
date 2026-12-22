#!/bin/bash
# Captura cada aba principal do Pelagic (so a janela do app) para revisao visual.
# Uso: pelagic/scripts/ui-tour.sh <pasta-de-saida> [modelo.obj|3mf]
set -euo pipefail
OUT="${1:?pasta de saida}"; MODEL="${2:-}"; mkdir -p "$OUT"
START=30; GAP=9
pkill -f "/Applications/Pelagic Test.app/Contents/MacOS/" 2>/dev/null || true; sleep 2
ENVARGS=(--env PELAGIC_TOUR=$START --env PELAGIC_DEMO=1)
[ -n "${ACCOUNTS:-}" ] && ENVARGS+=(--env PELAGIC_TOUR_ACCOUNTS=1)
[ -n "$MODEL" ] && ENVARGS+=(--env PELAGIC_TOUR_MODEL="$MODEL")
open -a "/Applications/Pelagic Test.app" "${ENVARGS[@]}"
cat > /tmp/pelagic_wid.swift <<'SW'
import CoreGraphics
// uso: wid [trecho-do-titulo]  (sem argumento: janela principal, isto e, a que nao e o painel da maquina)
let want = CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : ""
let l = CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as! [[String:Any]]
for w in l where ((w["kCGWindowOwnerName"] as? String) ?? "").hasPrefix("Pelagic") {  // o painel flutua (camada diferente de 0)
  let n = (w["kCGWindowName"] as? String) ?? ""
  if want.isEmpty ? (!n.contains("quina") && (w["kCGWindowLayer"] as? Int) == 0) : n.contains(want) { print(w["kCGWindowNumber"]!); break }
}
SW
names=(prepare preview device marca detalhes home)
for i in 0 1 2 3 4 5; do
  sleep $(( i == 0 ? START + 6 : GAP ))
  if [ "$i" = 4 ]; then ID=$(swift /tmp/pelagic_wid.swift "K2 Plus" 2>/dev/null | head -1); else ID=$(swift /tmp/pelagic_wid.swift 2>/dev/null | head -1); fi
  [ -n "$ID" ] && screencapture -x -o -l "$ID" "$OUT/${names[$i]}.png" && echo "ok ${names[$i]}"
done
# painel da maquina (modo demonstracao): espera o titulo da janela indicar a pagina antes de capturar
titles=("Visão geral" "Temperaturas" "Movimento" "Filamentos" "Arquivos" "Conta")
pages=(visao-geral temperaturas movimento filamentos arquivos conta)
for i in 0 1 2 3 4 5; do
  ID=""
  for try in $(seq 1 40); do
    ID=$(swift /tmp/pelagic_wid.swift "Flashforge — ${titles[$i]}" 2>/dev/null | head -1)
    [ -n "$ID" ] && break
    sleep 1
  done
  if [ -n "$ID" ]; then sleep 2; screencapture -x -o -l "$ID" "$OUT/maquina_${pages[$i]}.png" && echo "ok maquina_${pages[$i]}"; fi
done

# vistas remotas (so nuvem) das maquinas de demonstracao
for b in Creality Anycubic; do
  ID=""
  for try in $(seq 1 60); do
    ID=$(swift /tmp/pelagic_wid.swift "Pelagic — $b" 2>/dev/null | head -1)
    [ -n "$ID" ] && break
    sleep 1
  done
  if [ -n "$ID" ]; then sleep 2; screencapture -x -o -l "$ID" "$OUT/remoto_$(echo $b | tr A-Z a-z).png" && echo "ok remoto_$b"; fi
done

# telas de entrar nas contas (cada uma fecha sozinha ~11 s depois de aparecer)
frag=("Entrar na conta Creality" "Entrar na conta Flashforge" "Anycubic · página de login" "Flashforge · página de login" "Creality · página de login")
outn=(login_creality login_intro_flashforge login_web_anycubic login_web_flashforge login_web_creality)
for i in 0 1 2 3 4; do
  ID=""
  for try in $(seq 1 60); do
    ID=$(swift /tmp/pelagic_wid.swift "${frag[$i]}" 2>/dev/null | head -1)
    [ -n "$ID" ] && break
    sleep 1
  done
  if [ -n "$ID" ]; then sleep 3; screencapture -x -o -l "$ID" "$OUT/${outn[$i]}.png" && echo "ok ${outn[$i]}"; fi
done

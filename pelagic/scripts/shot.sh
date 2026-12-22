#!/bin/bash
# Captura um dialogo do Pelagic (so a janela do app). Uso: shot.sh <login|guide> <arquivo.png> [trecho-do-titulo]
set -euo pipefail
WHAT="${1:?login|guide}"; OUT="${2:?arquivo.png}"; TITLE="${3:-}"
pkill -f "/Applications/Pelagic Test.app/Contents/MacOS/" 2>/dev/null || true; sleep 2
open -a "/Applications/Pelagic Test.app" --env PELAGIC_SHOT="$WHAT"
cat > /tmp/pelagic_wid2.swift <<'SW'
import CoreGraphics
let want = CommandLine.arguments.count > 1 ? CommandLine.arguments[1] : ""
let l = CGWindowListCopyWindowInfo([.optionOnScreenOnly], kCGNullWindowID) as! [[String:Any]]
var best = ""; var area = 0.0
for w in l where ((w["kCGWindowOwnerName"] as? String) ?? "").hasPrefix("Pelagic") {
  let n = (w["kCGWindowName"] as? String) ?? ""
  if !want.isEmpty && !n.contains(want) { continue }
  let b = w["kCGWindowBounds"] as? [String:Any]; let a = ((b?["Width"] as? Double) ?? 0) * ((b?["Height"] as? Double) ?? 0)
  if want.isEmpty { if (w["kCGWindowLayer"] as? Int) == 0 && a > area { area = a; best = "\(w["kCGWindowNumber"]!)" } } else { best = "\(w["kCGWindowNumber"]!)"; break }
}
print(best)
SW
sleep 40
ID=$(swift /tmp/pelagic_wid2.swift "$TITLE" 2>/dev/null | head -1)
[ -n "$ID" ] && screencapture -x -o -l "$ID" "$OUT" && echo "ok $OUT"

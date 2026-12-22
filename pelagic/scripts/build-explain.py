#!/usr/bin/env python3
"""Junta os blocos de explicacoes (out/chunk_*.json) em resources/pelagic/explain/settings_pt.json,
acrescentando o padrao e o intervalo de cada opcao (extraidos de PrintConfig.cpp)."""
import json, re, sys, glob, os
src_dir, meta_file, out_file = sys.argv[1], sys.argv[2], sys.argv[3]
meta = json.load(open(meta_file))
def num(s):
    try:
        f = float(s)
    except Exception:
        return None
    return ('%g' % f).replace('.', ',')
def default_of(m):
    d = m.get('default', '')
    unit = m.get('sidetext', '').replace(' or ', ' ou ')
    mm = re.match(r'new ConfigOption(\w+)(?:<[^>]*>)?\s*\{?\(?\s*(.*?)\s*\)?\}?\s*\)?$', d)
    if not mm: return None
    kind, val = mm.group(1), mm.group(2)
    val = val.strip().rstrip(')').strip()
    if kind.startswith('Bool'):
        v = val.split(',')[0].strip()
        return 'Sim' if v == 'true' else 'Não' if v == 'false' else None
    if kind.startswith(('Float', 'Int', 'Percent')):
        v = val.split(',')[0].strip()
        n = num(v)
        if n is None: return None
        u = '%' if kind.startswith('Percent') else unit
        return n + (' ' + u if u else '')
    if kind.startswith('String'):
        v = val.strip('"')
        return v if v and len(v) < 40 else None
    return None
out = {}
for f in sorted(glob.glob(os.path.join(src_dir, 'chunk_*.json'))):
    out.update(json.load(open(f)))
for k, e in out.items():
    m = meta.get(k, {})
    md = {}
    d = default_of(m)
    if d: md['def'] = d
    if 'min' in m or 'max' in m:
        lo, hi = num(m.get('min', '')), num(m.get('max', ''))
        u = (' ' + m['sidetext'].replace(' or ', ' ou ')) if m.get('sidetext') else ''
        if lo is not None and hi is not None: md['range'] = lo + ' a ' + hi + u
        elif lo is not None: md['range'] = 'a partir de ' + lo + u
        elif hi is not None: md['range'] = 'até ' + hi + u
    if md: e['meta'] = md
json.dump(out, open(out_file, 'w'), ensure_ascii=False, separators=(',', ':'))
print(len(out), 'entradas ->', out_file, os.path.getsize(out_file) // 1024, 'KB')

# lang_data.h üretir: master.json + ceviri/<dil>/*.tsv  ("id<TAB>metin", C kaçışlarıyla)
import json,glob,re,sys,os
D=os.path.dirname(os.path.abspath(__file__))
M=json.load(open(os.path.join(D,'master.json'),encoding='utf-8'))
LANGS=['tr','en','de','fr','es','pt','it','nl','ru','ar','hi','zh','ja','ko']
ids={e['id']:i for i,e in enumerate(M)}
FMT=re.compile(r'%(?:%|[-+ #0]*(?:\d+|\*)?(?:\.(?:\d+|\*))?(?:I64|ll|l|h)?[sdiuxXcSfp])')
TOG=['AÇIK','KAPALI','EVET','HAYIR','GÖSTER','GİZLE']
def dec(s):  # C kaçışlarını çöz (karşılaştırma için)
    return s.encode('utf-8').decode('unicode_escape').encode('latin-1').decode('utf-8') if '\\' in s else s
def icon(s):
    m=re.match(r'^(\\u[0-9A-Fa-f]{4}|[\ue000-\uf8ff])',s); return m.group(1) if m else ''
errs=[]; tab={}
for L in LANGS[1:]:
    tab[L]=[None]*len(M)
    for f in sorted(glob.glob(os.path.join(D,'ceviri',L,'*.tsv'))):
        for n,line in enumerate(open(f,encoding='utf-8').read().split('\n'),1):
            if not line.strip(): continue
            if len(line)<8 or line[7] not in ' \t': errs.append(f'{f}:{n} biçim hatalı'); continue
            k,v=line[:7],line[8:]
            v=re.sub('[\ue000-\uf8ff]',lambda m:'\\u%04X'%ord(m.group()),v)
            if k not in ids: errs.append(f'{f}:{n} bilinmeyen id {k}'); continue
            src=M[ids[k]]['tr']
            # geçerli C dizgi içeriği mi
            if re.search(r'(?<!\\)(?:\\\\)*"',v): errs.append(f'{f}:{n} kaçışsız tırnak'); continue
            if re.search(r'(?<!\\)(?:\\\\)*\\$',v): errs.append(f'{f}:{n} sonda ters bölü'); continue
            fa=lambda x:[f for f in FMT.findall(x) if f!='%%']
            if fa(src)!=fa(v) or FMT.findall(src).count('%%')!=FMT.findall(v).count('%%'): errs.append(f'{f}:{n} {k} biçim farkı {FMT.findall(src)} != {FMT.findall(v)}'); continue
            if src.count('\\0')!=v.count('\\0'): errs.append(f'{f}:{n} {k} \\0 sayısı farklı'); continue
            nsrc=re.sub('[\ue000-\uf8ff]',lambda m:'\\u%04X'%ord(m.group()),src)
            if icon(nsrc) and not icon(v): v=icon(nsrc)+v
            if icon(nsrc).upper()!=icon(v).upper(): errs.append(f'{f}:{n} {k} simge farkı'); continue
            if src.count('\\t')!=v.count('\\t'): errs.append(f'{f}:{n} {k} \\t sayısı farklı'); continue
            tab[L][ids[k]]=v
# anahtar düğmeler: "X: AÇIK" -> çevirisi ": " + AÇIK çevirisiyle bitmeli
tid={e['tr']:i for i,e in enumerate(M)}
for L in LANGS[1:]:
    for i,e in enumerate(M):
        v=tab[L][i]
        if v is None: continue
        for w in TOG:
            if e['tr'].endswith(': '+w) and w in tid and tab[L][tid[w]]:
                if not v.endswith(': '+tab[L][tid[w]]): errs.append(f'{L} {e["id"]} anahtar sonu "{tab[L][tid[w]]}" olmalı: {v}')
for e in errs: print('HATA',e)
miss={L:sum(1 for x in tab[L] if x is None) for L in LANGS[1:]}
print('eksik:',miss)
out=['// Bu dosya araclar/dil_uret.py ile üretilir; elle düzenleme.',f'#define LD_N {len(M)}','static const wchar_t *const LD_SRC[LD_N] = {']
out+=[f'    L"{e["tr"]}",' for e in M]+['};']
for L in LANGS[1:]:
    out.append(f'static const wchar_t *const LD_{L}[LD_N] = {{')
    out+=[f'    L"{v}",' if v is not None else '    0,' for v in tab[L]]
    out.append('};')
out.append('static const wchar_t *const *const LD_TAB[] = { 0, '+', '.join('LD_'+L for L in LANGS[1:])+' };')
open(os.path.join(D,'..','src','lang_data.h'),'w',encoding='utf-8',newline='\n').write('\n'.join(out)+'\n')
sys.exit(1 if errs and '--strict' in sys.argv else 0)

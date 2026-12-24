import json,re,collections,sys
d=json.load(open(sys.argv[1])); print('open',len(d['unconnected_items']),'parity',len(d['schematic_parity']),collections.Counter(x['type'] for x in d['violations']))
S={}
for v in d['violations']:
    if v['type']!='hole_clearance': continue
    a=float(re.search(r'actual ([\d.]+)',v['description']).group(1)); k=tuple(sorted(i['description'].split(' on ')[0][:55]+' @%.2f,%.2f'%(i['pos']['x'],i['pos']['y']) for i in v['items'])); S[k]=a
print('unique pairs',len(S),'below .17:',sum(a<.17 for a in S.values()))
g=collections.Counter()
for k,a in sorted(S.items(),key=lambda t:t[1]):
    t=' '.join(k); c='U301 ball' if 'of U301' in t else 'pad' if 'Pad' in t else 'zone' if 'Zone' in t else 'track' if 'Track' in t else 'via-via'; g[c,round(a,3)]+=1
    if c!='U301 ball': print(a,c,k)
print(sorted(g.items()))

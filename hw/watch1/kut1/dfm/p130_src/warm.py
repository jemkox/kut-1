import sys
i,o,d=sys.argv[1:4]; L=[l for l in open(i) if not (l[0] in 'SV' and l.split()[-1]=='0')]
for l in open(o):
    t=l.split()
    if t[0]=='S': L.append(' '.join(t)+' 0\n')
    elif t[0]=='V': L.append(' '.join(t)+' 0\n')
open(d,'w').writelines(L)

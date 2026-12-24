import sys
HC="BQ_SYS VBAT RX_OUT RX_RECT RX_AC1 RX_AC2 SPK_P B18_SW VCHG RX_L LRA_P LRA_N SPK_N BB_LX1 BB_LX2 B10_SW".split()
L=[l.split() for l in open(sys.argv[1])]; name={t[1]:t[2] for t in L if t[0]=='n'}; ok={i for i,n in name.items() if n in HC}; out=[]
for t in L:
    if t[0]=='P' and t[1] not in ok: t=['O']+t[1:]
    if t[0] in 'SV' and t[-1]=='0': continue
    if t[0]=='n': t=t[:4]+['0']
    if t[0]=='n' and t[1] not in ok: t[3]=t[3]
    out.append(' '.join(t))
open(sys.argv[2],'w').write('\n'.join(out)+'\n')

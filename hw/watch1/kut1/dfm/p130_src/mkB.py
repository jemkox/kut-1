import sys
HC=set("BQ_SYS VBAT RX_OUT RX_RECT RX_AC1 RX_AC2 SPK_P B18_SW VCHG RX_L LRA_P LRA_N SPK_N BB_LX1 BB_LX2 B10_SW".split())
L=open('B/in.txt').read().split('\n'); name={l.split()[1]:l.split()[2] for l in L if l[:2]=='n '}
base=[l for l in L if l and not (l[0] in 'SV' and l.split()[-1]=='0' )]
import math
def STUB(l):
    t=l.split()
    if t[0]!='S' or name[t[1]]!='1V8_SW' or t[2]!='0': return False
    return min(math.hypot(float(t[k])/40+13.45,float(t[k+1])/40+4.3) for k in (3,5))<.35
base=[l for l in base if not STUB(l)]
fx=[' '.join(l.split())+' 1' for l in open(sys.argv[1]) if l[0] in 'SV']
w=[' '.join(l.split())+' 0' for l in open('W3/FINAL_ROUTE.txt') if l[0] in 'SV' and name[l.split()[1]] not in HC]
open('B/fix.txt','w').write('\n'.join(base+fx)+'\n'); open('B/warm.txt','w').write('\n'.join(base+fx+w)+'\n'); print(len(fx))

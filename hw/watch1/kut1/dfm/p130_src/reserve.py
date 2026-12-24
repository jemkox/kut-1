import math
HC=set("BQ_SYS VBAT RX_OUT RX_RECT RX_AC1 RX_AC2 SPK_P B18_SW VCHG RX_L LRA_P LRA_N SPK_N BB_LX1 BB_LX2 B10_SW".split())
L=[l for l in open('B/in.txt').read().split('\n') if l]; name={l.split()[1]:l.split()[2] for l in L if l[:2]=='n '}
spots=[(-9.65,8.5,1.4),(-13.2,-4.4,.8),(-4.8,4.2,.9),(-4.75,.25,2.2)]
def near(t):
    x,y=(float(t[3]),float(t[4])) if t[0]=='S' else (float(t[2]),float(t[3])); return any(math.hypot(x/40-a,y/40-b)<r for a,b,r in spots)
res=[]
for l in open('W3/FINAL_ROUTE.txt'):
    t=l.split()
    if t[0] in 'SV' and name[t[1]] not in HC and near(t): res.append(' '.join(t)+' 1')
A=open('A/in.txt').read().rstrip().split('\n'); open('A/in2.txt','w').write('\n'.join(A+res)+'\n'); print('reserved',len(res))

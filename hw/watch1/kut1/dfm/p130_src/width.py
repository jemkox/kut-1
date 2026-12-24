import pcbnew,sys,collections,heapq,math
# widest-path (bottleneck) width between the main pads of each high-current net
N="BQ_SYS VBAT VCHG RX_OUT RX_RECT RX_AC1 RX_AC2 RX_L BB_LX1 BB_LX2 B10_SW B18_SW 3V3_SW 1V8_SW 1V2_SW LRA_P LRA_N SPK_P SPK_N".split()
def run(f):
    b=pcbnew.LoadBoard(f); o={}
    for n in N:
        T=[t for t in b.GetTracks() if t.GetNetname()==n and t.Type()!=pcbnew.PCB_VIA_T]; L=collections.Counter()
        for t in T: L[round(t.GetWidth()/1e6,2)]+=t.GetLength()/1e6
        o[n]=(round(sum(L.values()),1),round(sum(v for w,v in L.items() if w<.15),1),min(L) if L else None)
    return o
a=run(sys.argv[1]); c=run(sys.argv[2]); print('net: P129 total/thin(<0.15) mm -> new')
for n in N: print(n,a[n],'->',c[n])

s=open('heat.py').read(); a=s.index("import sys\nV={}"); s=s[:a]
s=s.replace("def run(name,P,amb,wrist,h=10.):","def run(name,P,amb,wrist,h=10.,pad=4.):").replace("(4.,amb)","(pad,amb)"); exec(s)
c250=dict(U101=.33,U801=.15,coil=.15,metal=.10,U201=.02); c150=dict(U101=.20,U801=.09,coil=.07,metal=.08,U201=.02); c100=dict(U101=.13,U801=.06,coil=.04,metal=.06,U201=.02)
for n,P in (('250 mA',c250),('150 mA',c150),('100 mA',c100)):
    for pad in (4.,15.): run(n+' charge, 25 C, pad h=%g'%pad,P,25,0,10.,pad)

import sys,struct,os,glob,math
sys.path.insert(0,'C:/Users/tyler/Documents/qpr2-decomp/tools'); sys.path.insert(0,'C:/Users/tyler/AppData/Local/Temp/claude/s/693000777718/scratchpad')
import romwalk, vehicles
S='C:/Users/tyler/AppData/Local/Temp/claude/s/693000777718/scratchpad/edmods/files/Cars/Generic/'
os.makedirs(S,exist_ok=True)
def cyls(specs,n=20):
    P,N,U,T=[],[],[],[]
    def v(p,nm,uv): P.append(p);N.append(nm);U.append(uv); return len(P)-1
    for xc,r,w in specs:
        h=w/2
        for i in range(n):
            a0=i/n*2*math.pi; a1=(i+1)/n*2*math.pi
            y0,z0,y1,z1=math.cos(a0)*r,math.sin(a0)*r,math.cos(a1)*r,math.sin(a1)*r
            a=v((xc-h,y0,z0),(0,y0/r,z0/r),(i/n,0)); b=v((xc+h,y0,z0),(0,y0/r,z0/r),(i/n,1))
            c=v((xc+h,y1,z1),(0,y1/r,z1/r),((i+1)/n,1)); d=v((xc-h,y1,z1),(0,y1/r,z1/r),((i+1)/n,0))
            T+=[(a,b,c),(a,c,d)]
            for s,sg in ((xc-h,-1),(xc+h,1)):
                o=v((s,0,0),(sg,0,0),(.5,.5)); p=v((s,y0,z0),(sg,0,0),(.5,.5)); q=v((s,y1,z1),(sg,0,0),(.5,.5))
                T.append((o,p,q) if sg>0 else (o,q,p))
    return P,N,U,T
def make(f,specs):
    d=open(f,'rb').read(); m,end,ok=romwalk.walk(d); assert ok
    out=bytearray(d[:m[0][0]])
    for at,h,size in m:
        keep=48+12*h[5]+56*h[8]+4*h[7]
        hh=bytearray(d[at:at+48]); struct.pack_into('<i',hh,24,0)
        out+=hh+d[at+48:at+keep]
    out=bytes(out); spans=vehicles.part_spans(out)
    big=max(range(len(spans)),key=lambda i:spans[i][2])
    P,N,U,T=cyls(specs); out=vehicles.replace_mesh(out,big,P,N,U,T)
    open(S+os.path.basename(f),'wb').write(out)
    shm=f[:-4]+'.shm'
    if os.path.exists(shm): open(S+os.path.basename(shm),'wb').write(open(shm,'rb').read())
G='C:/qpr2build/recomp/game/ATV/Cars/Generic/'
for surf in ('road','sand','snow'):
    make(G+surf+'_wheel_rear_left.rom',[(0.0,0.26,0.3)])
    make(G+surf+'_wheel_rear_right.rom',[(0.0,0.26,0.3)])

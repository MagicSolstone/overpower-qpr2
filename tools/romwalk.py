import struct,glob,os,collections
def walk(d):
    w=struct.unpack_from('<12I',d,0)
    ntex,n2,n3,n4,n5,nm=w[3],w[4],w[5],w[6],w[7],w[8]
    at=0x48+0x8c*ntex+0x7c*n2+0x2c*n3+0x68*n4+32*n5
    out=[]
    for i in range(nm):
        if at<0 or at+48>len(d): return out,at,False
        h=struct.unpack_from('<12i',d,at)
        if min(h[5],h[6],h[7],h[8])<0: return out,at,False
        size=48+12*h[5]+56*(h[8]+12*h[6])+4*h[7]
        out.append((at,h,size)); at+=size
    return out,at,at==len(d)
if __name__=='__main__':
    res=collections.Counter()
    for f in glob.glob('C:/qpr2build/recomp/game/ATV/Cars/*/*.rom'):
        d=open(f,'rb').read()
        m,end,ok=walk(d); res[ok]+=1
        if ok is not True: print(os.path.basename(os.path.dirname(f)),os.path.basename(f),ok,len(d),end,len(m))
    print(res)
    d=open('C:/qpr2build/recomp/game/ATV/Cars/Generic/road_wheel_front_left.rom','rb').read()
    for at,h,s in walk(d)[0]: print(hex(at),h,s)

# SVG (vtracer, stacked) -> SWF library: shapes in image pixels, sprites
# portrait_fresh, map_fresh, menu_fresh and menu_icon placing them over the
# vanilla portrait rects (menu_icon is a clipped crop).
#   python3 tools/svg2swf.py art/portrait.svg portrait.swf
# Each ring is filled on the side that is inside it (clockwise on screen ->
# fill style 1), so holes cut out of the shape below them.
import re,sys,struct,math
svg_path,out_path=sys.argv[1],sys.argv[2]
W,H=None,None
# target rect (x0,x1,y0,y1) in the sprite; optional crop (u0, v0, width fraction) of the picture, clipped
RECTS={'portrait_fresh':(-115.0,112.0,-224.4,216.7),'map_fresh':(-121.5,115.3,-232.9,227.6),
       'menu_fresh':(-85.1,34.35,-82.0,150.3)}
CROPS={'menu_icon':((-45.2,17.7,-2.5,64.6),(0.0,0.12,1.0))}
svg=open(svg_path).read()
W,H=(float(v) for v in re.search(r'width="([\d.]+)" height="([\d.]+)"',svg).groups())
paths=[]
for m in re.finditer(r'<path d="([^"]+)" fill="#([0-9A-Fa-f]{6})"(?: transform="translate\(([-\d.]+),([-\d.]+)\)")?',svg):
    d,col=m.group(1),int(m.group(2),16); tx=float(m.group(3) or 0); ty=float(m.group(4) or 0)
    toks=re.findall(r'[MmLlHhVvCcSsQqZz]|-?\d*\.?\d+(?:e-?\d+)?',d)
    subs=[];cur=None;x=y=0;sx=sy=0;i=0;cmd=None
    def num():
        global i
        v=float(toks[i]); i+=1; return v
    while i<len(toks):
        t=toks[i]
        if re.match(r'[A-Za-z]',t): cmd=t; i+=1
        if cmd in 'Mm':
            a,b=num(),num()
            if cmd=='m': a+=x;b+=y
            x,y=a,b; sx,sy=x,y; cur=[('M',x,y)]; subs.append(cur); cmd='l' if cmd=='m' else 'L'
        elif cmd in 'Ll':
            a,b=num(),num()
            if cmd=='l': a+=x;b+=y
            x,y=a,b; cur.append(('L',x,y))
        elif cmd in 'Hh':
            a=num(); x= a+x if cmd=='h' else a; cur.append(('L',x,y))
        elif cmd in 'Vv':
            b=num(); y= b+y if cmd=='v' else b; cur.append(('L',x,y))
        elif cmd in 'Cc':
            v=[num() for _ in range(6)]
            if cmd=='c': v=[v[0]+x,v[1]+y,v[2]+x,v[3]+y,v[4]+x,v[5]+y]
            cur.append(('C',x,y,*v)); x,y=v[4],v[5]
        elif cmd in 'Zz':
            if (x,y)!=(sx,sy): cur.append(('L',sx,sy))
            x,y=sx,sy
        else: raise SystemExit('cmd '+str(cmd))
    paths.append((col,[[(s[0],)+tuple(v+(tx if k%2==0 else ty) for k,v in enumerate(s[1:])) for s in sub] for sub in subs]))

class BW:
    def __init__(s): s.b=bytearray(); s.n=0
    def u(s,v,n):
        for k in range(n-1,-1,-1):
            if s.n==0: s.b.append(0)
            if (v>>k)&1: s.b[-1]|=0x80>>s.n
            s.n=(s.n+1)&7
    def s_(s,v,n): s.u(v&((1<<n)-1),n)
    def align(s): s.n=0
def sbits(*vs):
    n=1
    for v in vs:
        m= ~v if v<0 else v
        k=1
        while m: k+=1; m>>=1
        n=max(n,k)
    return n
def rect(w,vals):
    n=sbits(*vals); w.u(n,5)
    for v in vals: w.s_(v,n)
    w.align()
def tw(v): return int(round(v*20))
def quads(p0,p1,p2,p3,depth=0):
    # cubic -> quads: split until the single-quad approximation is close
    q=((3*(p1[0]+p2[0])-p0[0]-p3[0])/4,(3*(p1[1]+p2[1])-p0[1]-p3[1])/4)
    err=math.hypot(p3[0]-3*p2[0]+3*p1[0]-p0[0],p3[1]-3*p2[1]+3*p1[1]-p0[1])*math.sqrt(3)/36
    if err<0.15 or depth>4: return [(q,p3)]
    m01=((p0[0]+p1[0])/2,(p0[1]+p1[1])/2); m12=((p1[0]+p2[0])/2,(p1[1]+p2[1])/2); m23=((p2[0]+p3[0])/2,(p2[1]+p3[1])/2)
    a=((m01[0]+m12[0])/2,(m01[1]+m12[1])/2); b=((m12[0]+m23[0])/2,(m12[1]+m23[1])/2); m=((a[0]+b[0])/2,(a[1]+b[1])/2)
    return quads(p0,m01,a,m,depth+1)+quads(m,b,m23,p3,depth+1)

def ringarea(sub):
    pts=[(s[-2],s[-1]) for s in sub]
    return sum(pts[i-1][0]*pts[i][1]-pts[i][0]*pts[i-1][1] for i in range(len(pts)))
def shape(sid,group):
    xs=[];ys=[]
    for col,subs in group:
        for sub in subs:
            for s in sub: xs+= [s[k] for k in range(1,len(s),2)]; ys+=[s[k] for k in range(2,len(s),2)]
    w=BW(); w.b+=struct.pack('<H',sid)
    rect(w,[tw(min(xs))-20,tw(max(xs))+20,tw(min(ys))-20,tw(max(ys))+20])
    n=len(group)
    if n<255: w.b.append(n)
    else: w.b.append(255); w.b+=struct.pack('<H',n)
    for col,_ in group: w.b+=bytes([0,col>>16&255,col>>8&255,col&255,255])
    w.b.append(0)
    fb=1
    while (1<<fb)<=n: fb+=1
    w.u(fb,4); w.u(0,4)
    for idx,(col,subs) in enumerate(group):
        areas=[ringarea(sub) for sub in subs]
        outer=max(range(len(subs)),key=lambda i:abs(areas[i]))
        for si,sub in enumerate(subs):
            x0,y0=tw(sub[0][1]),tw(sub[0][2])
            mb=sbits(x0,y0)
            # game convention: forward edges belong to fill1 when the filled region is clockwise on screen
            cw=areas[si]>0
            if si!=outer: cw=not cw
            w.u(0,1); w.u(0x01|0x02|0x04,5); w.u(mb,5); w.s_(x0,mb); w.s_(y0,mb)
            w.u(0 if cw else idx+1,fb); w.u(idx+1 if cw else 0,fb)
            cx,cy=x0,y0
            for s in sub[1:]:
                if s[0]=='L':
                    nx,ny=tw(s[1]),tw(s[2]); dx,dy=nx-cx,ny-cy
                    if dx==0 and dy==0: continue
                    k=max(sbits(dx,dy),2); w.u(1,1); w.u(1,1); w.u(k-2,4); w.u(1,1); w.s_(dx,k); w.s_(dy,k); cx,cy=nx,ny
                else:
                    for (q,e) in quads((s[1],s[2]),(s[3],s[4]),(s[5],s[6]),(s[7],s[8])):
                        qx,qy=tw(q[0]),tw(q[1]); ex,ey=tw(e[0]),tw(e[1])
                        a,b,c,d=qx-cx,qy-cy,ex-qx,ey-qy
                        if a==b==c==d==0: continue
                        k=max(sbits(a,b,c,d),2); w.u(1,1); w.u(0,1); w.u(k-2,4)
                        for v in (a,b,c,d): w.s_(v,k)
                        cx,cy=ex,ey
            dx,dy=x0-cx,y0-cy
            if dx or dy:
                k=max(sbits(dx,dy),2); w.u(1,1); w.u(1,1); w.u(k-2,4); w.u(1,1); w.s_(dx,k); w.s_(dy,k)
    w.u(0,1); w.u(0,5); w.align()
    return bytes(w.b)

def tag(code,payload):
    if len(payload)<63: return struct.pack('<H',code<<6|len(payload))+payload
    return struct.pack('<HI',code<<6|63,len(payload))+payload

def bbox(subs):
    xs=[v for sub in subs for s in sub for v in s[1::2]]; ys=[v for sub in subs for s in sub for v in s[2::2]]
    return min(xs),min(ys),max(xs),max(ys)
groups=[];cur=[];boxes=[]
for p in paths:
    b=bbox(p[1])
    if any(not(b[2]<o[0] or o[2]<b[0] or b[3]<o[1] or o[3]<b[1]) for o in boxes) or len(cur)>=1000:
        groups.append(cur); cur=[];boxes=[]
    cur.append(p); boxes.append(b)
if cur: groups.append(cur)
tags=b'';sid=1;ids=[]
for g in groups:
    tags+=tag(32,shape(sid,g)); ids.append(sid); sid+=1
def matrix(sx,sy,tx,ty):
    w=BW(); w.u(1,1); a,b=int(round(sx*65536)),int(round(sy*65536)); n=sbits(a,b); w.u(n,5); w.s_(a,n); w.s_(b,n)
    w.u(0,1); c,d=tw(tx),tw(ty); n=sbits(c,d); w.u(n,5); w.s_(c,n); w.s_(d,n); w.align(); return bytes(w.b)
exports=[]
for name,(x0,x1,y0,y1) in RECTS.items():
    m=matrix((x1-x0)/W,(y1-y0)/H,x0,y0)
    body=struct.pack('<HH',sid,1)
    for depth,i in enumerate(ids,1): body+=tag(26,bytes([0x06])+struct.pack('<HH',depth,i)+m)
    body+=tag(1,b'')+tag(0,b'')
    tags+=tag(39,body); exports.append((sid,name)); sid+=1
for name,((x0,x1,y0,y1),(u0,v0,cu)) in CROPS.items():
    sc=(x1-x0)/(W*cu)
    m=matrix(sc,sc,x0-u0*W*sc,y0-v0*H*sc)
    tags+=tag(32,shape(sid,[(0xffffff,[[('M',x0,y0),('L',x1,y0),('L',x1,y1),('L',x0,y1)]])])); mask=sid; sid+=1
    body=struct.pack('<HH',sid,1)
    body+=tag(26,bytes([0x42])+struct.pack('<HHH',1,mask,len(ids)+1))
    for depth,i in enumerate(ids,2): body+=tag(26,bytes([0x06])+struct.pack('<HH',depth,i)+m)
    body+=tag(1,b'')+tag(0,b'')
    tags+=tag(39,body); exports.append((sid,name)); sid+=1
ex=struct.pack('<H',len(exports))+b''.join(struct.pack('<H',i)+n.encode()+b'\0' for i,n in exports)
tags+=tag(56,ex)+tag(1,b'')+tag(0,b'')
w=BW(); rect(w,[0,int(W*20),0,int(H*20)])
body=bytes(w.b)+bytes([0,30])+struct.pack('<H',1)+tags
swf=b'FWS'+bytes([8])+struct.pack('<I',8+len(body))+body
open(out_path,'wb').write(swf)
print(out_path,len(swf),'bytes',len(paths),'paths',len(groups),'shapes')

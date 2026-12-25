# Makes engine/assets/touchdown.pack: the pictures of the celebration, drawn beforehand.
# Each is a JPEG: the colours on the left half, how solid they are on the right half.
import io,struct,sys,glob,os
import numpy as np
from PIL import Image,ImageFilter
D=os.path.join(os.environ['ART'],'');out=[]
rng=np.random.default_rng(11)
def add(name,im,q=86,cells=1):
    a=np.asarray(im.convert('RGBA')).astype('f4');al=a[...,3:]/255
    # Spread the colours past the edges, so that nothing dark bleeds in.
    pm=Image.fromarray((a[...,:3]*al).clip(0,255).astype('u1'));m=Image.fromarray((al[...,0]*255).astype('u1'))
    c=a[...,:3].copy();done=al[...,0]>.5
    for r in (2,6,20):
        w=np.asarray(m.filter(ImageFilter.GaussianBlur(r))).astype('f4')/255;b=np.asarray(pm.filter(ImageFilter.GaussianBlur(r))).astype('f4')
        k=(~done)&(w>.02);c[k]=(b[k]/w[k][:,None]);done|=k
    c[~done]=c[done].mean(0) if done.any() else 0
    s=np.concatenate([c,np.repeat(al*255,3,2)],1).clip(0,255).astype('u1');f=io.BytesIO();Image.fromarray(s).save(f,'JPEG',quality=q,subsampling=0,optimize=True);out.append((name,f.getvalue()))
def light(rgb): # brightness becomes solidity, for what only adds light
    a=np.asarray(rgb.convert('RGB')).astype('f4');m=a.max(2,keepdims=True);return Image.fromarray(np.concatenate([np.where(m>0,a/np.maximum(m,1)*255,255),m],2).clip(0,255).astype('u1'),'RGBA')
def box(paths):
    bs=[Image.open(p).getbbox() for p in paths];return min(b[0] for b in bs),min(b[1] for b in bs),max(b[2] for b in bs),max(b[3] for b in bs)
def blurx(im,n):
    a=np.asarray(im).astype('f4');a[...,:3]*=a[...,3:]/255;a=np.pad(a,((0,0),(2,n+2),(0,0)));c=np.cumsum(np.pad(a,((0,0),(n,0),(0,0))),1);o=(c[:,n:]-c[:,:-n])/n;k=np.maximum(o[...,3:],1);o[...,:3]=o[...,:3]/k*255;return Image.fromarray(o.clip(0,255).astype('u1'),'RGBA')
for w in ('TOUCHDOWN','GOAL'):
    st=[D+(f'a/steel_{i:02d}.png' if w=='TOUCHDOWN' else f'g/steel_GOAL_{i:02d}.png') for i in range(1,8)]
    if not all(map(os.path.exists,st)): print('no',w);continue
    b=box(st);k=1400/1800
    for i,p in enumerate(st): im=Image.open(p).crop(b);add(f'{w}/{i}',im.resize((round(im.width*k),round(im.height*k)),Image.LANCZOS))
    if not os.path.exists(D+f'g/edge_{w}_04.png'): print('no letters',w);continue
    f=[D+f'g/face_{w}_{i:02d}.png' for i in (2,5)];e=D+f'g/edge_{w}_04.png';b=box(f+[e]);k=2500/3600
    sz=(round((b[2]-b[0])*k),round((b[3]-b[1])*k));lit,dark=[Image.open(p).crop(b).resize(sz,Image.LANCZOS) for p in f]
    X=np.arange(sz[0])[None]+np.arange(sz[1])[:,None]*.45
    v=.5+.5*np.sin(X/sz[1]*3.1);v=(v**1.8*(.75+.25*np.sin(X/sz[1]*1.3)))[...,None]
    A,B=np.asarray(lit).astype('f4'),np.asarray(dark).astype('f4')
    add(f'{w}/big',blurx(Image.fromarray((A*v+B*(1-v)).clip(0,255).astype('u1'),'RGBA'),26),84)
    ed=Image.open(e).crop(b).resize(sz,Image.LANCZOS);ea=np.asarray(ed).astype('f4');g=(ea[...,:3]*ea[...,3:]/255).max(2)
    g=np.clip(g/max(1,np.percentile(g[g>8],97))*235,0,255);L=np.dstack([np.full_like(g,255)]*3+[g]).astype('u1')
    add(f'{w}/big-edge',blurx(Image.fromarray(L,'RGBA'),26),84)
    print(w,sz)
for i in range(24): # the ball: a turn in 24 steps
    if not os.path.exists(D+f'a/ball24_{i:02d}.png'): break
    im=Image.open(D+f'a/ball24_{i:02d}.png');add(f'ball/{i}',im.resize((600,456),Image.LANCZOS),84)
for i in range(48): add(f'sparks/{i}',light(Image.open(D+f'sp/{i:02d}.png').resize((200,500),Image.LANCZOS)),80)
puffs=[Image.open(D+f'a/p_{i:02d}.png') for i in range(6)]
def bank(W,H,n,floor,seed,size):
    r=np.random.default_rng(seed);o=Image.new('RGBA',(W,H))
    for i in range(n):
        y=H*(1-floor*r.random()**1.5);z=int(size*(.7+.7*r.random()));p=puffs[r.integers(6)].resize((z,z)).rotate(360*r.random(),Image.BICUBIC);a=np.asarray(p).astype('f4').copy();a[...,3]*=.5+.35*r.random();a[...,:3]=(a[...,:3]/205)**4.2*225*(.5+.5*r.random());p=Image.fromarray(a.clip(0,255).astype('u1'),'RGBA')
        x=int(r.random()*W)
        for dx in (0,-W,W):
            t=Image.new('RGBA',(W,H));t.paste(p,(x+dx-z//2,int(y)-z//2));o=Image.alpha_composite(o,t)
    a=np.asarray(o).astype('f4').copy();a[...,3]*=np.clip(np.arange(H)[:,None]/(H*.7),0,1)**1.6;return Image.fromarray(a.clip(0,255).astype('u1'),'RGBA') # nothing cut off at the top
add('smoke/0',bank(1024,512,60,.75,5,330),80);add('smoke/1',bank(1024,512,44,.62,9,300),80)
# Night in the stadium: haze under the lights, solid
W,H=1280,720;y=np.linspace(0,1,H)[:,None];x=np.linspace(-1,1,W)[None]
def fog(cells,seed): # soft uneven haze
    r=np.random.default_rng(seed);o=0
    for k,(c,g) in enumerate(((cells,1),(cells*2,.5),(cells*4,.22))): o=o+g*np.asarray(Image.fromarray(r.random((c*9//16+2,c+2)).astype('f4')).resize((W,H),Image.BICUBIC))
    return (o-o.min())/(o.max()-o.min())
hz=fog(5,3)
fall=np.exp(-((x*.8)**2+(y*1.25)**2)*1.3);v=7+(46*hz+30)*fall+(20*hz+4)*np.exp(-(y-1)**2*6)+34*np.exp(-(x*1.15)**2-((y-.15)*2.6)**2)
bg=np.dstack([v*.86,v*.95,v*1.08])+rng.normal(0,1.2,(H,W,1));add('night',Image.fromarray(bg.clip(0,255).astype('u1')),88)
P=struct.pack('<I',len(out))+b''.join(struct.pack('<24sI',n.encode(),len(d)) for n,d in out)+b''.join(d for _,d in out)
P+=b'\0'*(-len(P)%8);open(sys.argv[1],'wb').write(P);print(len(out),'pictures',len(P)/1e6,'MB')
for n,d in out: print(n,len(d)//1024,Image.open(io.BytesIO(d)).size) if not n[-1].isdigit() or n.endswith('/0') else None

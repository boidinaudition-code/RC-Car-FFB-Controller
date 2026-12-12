"""Orthographic z-buffer rendering of actual exported STL and envelope boxes."""
from pathlib import Path
import trimesh,numpy as np
from numba import njit
from PIL import Image,ImageDraw,ImageFont
D=Path(__file__).parent; P=D/'pieces'
def mesh(n,t=(0,0,0)):
 m=trimesh.load(P/(n+'.stl'));m.apply_translation(t);return m
def cube(d,c):
 m=trimesh.creation.box(extents=d);m.apply_translation(c);return m
@njit
def raster(p,faces,colors,zbuf,img):
 h,w=zbuf.shape
 for i in range(len(faces)):
  a,b,c=p[faces[i]];den=(b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1])
  if abs(den)<1e-8:continue
  for y in range(max(0,int(np.floor(min(a[1],b[1],c[1])))),min(h-1,int(np.ceil(max(a[1],b[1],c[1]))))+1):
   for x in range(max(0,int(np.floor(min(a[0],b[0],c[0])))),min(w-1,int(np.ceil(max(a[0],b[0],c[0]))))+1):
    u=((b[1]-c[1])*(x+.5-c[0])+(c[0]-b[0])*(y+.5-c[1]))/den
    v=((c[1]-a[1])*(x+.5-c[0])+(a[0]-c[0])*(y+.5-c[1]))/den
    t=1-u-v
    if u>=-1e-6 and v>=-1e-6 and t>=-1e-6:
     z=u*a[2]+v*b[2]+t*c[2]
     if z>zbuf[y,x]:zbuf[y,x]=z;img[y,x]=colors[i]
def render(objs,view,w=720,h=610):
 view=np.array(view,dtype=float);view/=np.linalg.norm(view);right=np.cross([0,0,1.],view);right/=np.linalg.norm(right);up=np.cross(view,right)
 proj=[np.column_stack([m.vertices@right,-m.vertices@up,m.vertices@view]) for m,c in objs]
 allp=np.concatenate(proj);lo=allp[:,:2].min(0);hi=allp[:,:2].max(0);scale=min((w-65)/(hi[0]-lo[0]),(h-50)/(hi[1]-lo[1]));ctr=(hi+lo)/2
 img=np.full((h,w,3),[246,248,250],dtype=np.uint8);zb=np.full((h,w),-1e12);light=np.array([-.45,-.5,.75]);light/=np.linalg.norm(light)
 for (m,c),p in zip(objs,proj):
  p[:,:2]=(p[:,:2]-ctr)*scale+[w/2,h/2];shade=.55+.45*np.clip(m.face_normals@light,0,1);cols=(shade[:,None]*np.array(c)).astype(np.uint8)
  raster(p,m.faces,cols,zb,img)
 return Image.fromarray(img)

# All printed pieces rendered from STL, components as simplified boxes within audited envelopes.
base=(mesh('02_socle_commande'),(88,100,112)); tray=(mesh('03_plateau_ESP32',(0,0,19.5)),(71,138,160))
stops=[(mesh('04_butee_ESP32_x4',(s*40.5,y,23)),(94,103,112)) for s in (-1,1) for y in (-14,14)]
def pcbs():
 o=[(cube([25.6,17.8,1.6],[-14,0,7.3]),(48,148,106)),(cube([5,4,1.2],[-14,0,8.7]),(50,56,62)),(cube([8,4,2.4],[-14,-6,9.3]),(212,215,209)),(cube([22.5,17.5,1.6],[14.5,0,7.3]),(56,112,185)),(cube([7,7,5.5],[14.5,0,10.85]),(53,58,66)),(cube([5,5,4.5],[22,3,10.35]),(45,115,190))]
 return o
def esp():
 o=[(cube([76,33,1.6],[0,0,28.8]),(43,111,85)),(cube([23,20,3.8],[22,0,31.5]),(168,175,183)),(cube([12,23,4],[32,0,31.6]),(35,42,49))]
 for y in (-13,13):
  o.append((cube([60,3,8],[-1,y,33.6]),(43,48,54)))
  for x in np.linspace(-29,27,22):o.append((cube([.7,.7,3],[x,y,39.1]),(196,174,113)))
 for y in (-6.5,6.5):o.append((cube([9,8,4],[-33,y,31.6]),(188,194,201)))
 return o
W,H=1800,1020;im=Image.new('RGB',(W,H),'#f6f8fa');d=ImageDraw.Draw(im)
def font(n,b=False):return ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans'+('-Bold' if b else '')+'.ttf',n)
def label(x,y,t,n=24,b=False):d.text((x,y),t,font=font(n,b),fill='#263847',anchor='mt')
label(W/2,32,'RUSTLER 4X4  /  V0.5 — PLATINE DE COMMANDE',36,True)
label(450,112,'Vue assemblée',28,True);label(1350,112,'Vue ouverte — IMU et buck',28,True)
im.paste(render([base,tray,*stops,*pcbs(),*esp()],[1,-1.7,1.5],840,620),(30,155))
im.paste(render([base,*pcbs()],[1,-1.7,1.7],840,620),(930,155))
label(450,790,'86 × 51,8 × 42 mm max. (hors câbles)',24,True)
label(450,832,'ESP32 sur plateau amovible ; butées réglables',20)
label(1350,790,'IMU à gauche · MP1584EN à droite',24,True)
label(1350,832,'Fixations M3 du socle : entraxe 44 mm',20)
label(W/2,922,'Supports issus des STL exportés · électronique simplifiée · châssis non représenté',22)
label(W/2,958,'Compatibilité simultanée avec le Moonlight à valider sur le véhicule.',20)
im.save(D/'apercu_commande.png')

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
W,H=1510,850;im=Image.new('RGB',(W,H),'#f6f8fa');d=ImageDraw.Draw(im)
def font(n,b=False):return ImageFont.truetype('/usr/share/fonts/truetype/dejavu/DejaVuSans'+('-Bold' if b else '')+'.ttf',n)
def center(x,y,t,n,b=False):d.text((x,y),t,font=font(n,b),fill='#263847',anchor='mt')
center(W/2,28,'RUSTLER 4X4  /  V0.4 — PLATINE AVANT MOONLIGHT',34,True)
for i,h in enumerate([40,55]):
 objs=[(mesh('02_platine_moonlight_20'),(85,104,126)),(mesh(f'0{3+i}_camera_H{h}',(0,0,8)),(58,145,160)),(cube([34.5,34.5,15.3],[0,36,15.65]),(165,173,184)),(cube([19.6,24,19],[0,8,8+h]),(68,75,84))]
 for x in [-25,25]:objs.append((mesh('10_pat_antenne_TPU',(x,54,7)),(58,166,135)))
 for x in np.linspace(-13,13,7):objs.append((cube([1.1,30,1.4],[x,36,24]),(190,198,208)))
 lens=trimesh.creation.cylinder(radius=7,height=2,sections=40);lens.apply_transform(trimesh.transformations.rotation_matrix(np.pi/2,[1,0,0]));lens.apply_translation([0,-4,8+h]);objs.append((lens,(25,31,37)))
 x=25+i*740;center(x+360,88,f'Axe caméra Z = {h+8} mm',25,True);im.paste(render(objs,[1,-1.7,1.45]),(x,130))
center(W/2,775,'Supports CAO réels • électronique simplifiée • sans châssis ni visserie',21)
im.save(D/'apercu_avant.png')

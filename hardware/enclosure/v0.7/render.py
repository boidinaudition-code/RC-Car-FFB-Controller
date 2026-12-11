"""Orthographic CPU render from reimported STEP assembly, no invented geometry."""
import cadquery as cq,numpy as np
from pathlib import Path
from PIL import Image
from numba import njit
P=Path(__file__).parent
@njit
def raster(img,depth,verts,faces,cols):
    h,w=depth.shape
    for i in range(len(faces)):
        a,b,c=verts[faces[i,0]],verts[faces[i,1]],verts[faces[i,2]]
        den=(b[1]-c[1])*(a[0]-c[0])+(c[0]-b[0])*(a[1]-c[1])
        if abs(den)<1e-10:continue
        for y in range(max(0,int(np.floor(min(a[1],b[1],c[1])))),min(h,int(np.ceil(max(a[1],b[1],c[1])))+1)):
            for x in range(max(0,int(np.floor(min(a[0],b[0],c[0])))),min(w,int(np.ceil(max(a[0],b[0],c[0])))+1)):
                u=((b[1]-c[1])*(x+.5-c[0])+(c[0]-b[0])*(y+.5-c[1]))/den
                v=((c[1]-a[1])*(x+.5-c[0])+(a[0]-c[0])*(y+.5-c[1]))/den
                t=1-u-v
                if u>=-1e-8 and v>=-1e-8 and t>=-1e-8:
                    z=u*a[2]+v*b[2]+t*c[2]
                    if z>depth[y,x]:
                        depth[y,x]=z;img[y,x]=cols[i]

def mesh(path):
    a=cq.Assembly.load(str(path));V=[];F=[];C=[];start=0
    for shape,name,loc,color in a:
        shape=shape.moved(loc);v,f=shape.tessellate(.35,.15);v=np.array([p.toTuple() for p in v]);f=np.array(f,dtype=np.int64)
        if not len(f):continue
        col=np.array(color.toTuple()[:3] if color else (.13,.14,.15));V.append(v);F.append(f+start);C.append(np.tile(col,(len(f),1)));start+=len(v)
    return np.concatenate(V),np.concatenate(F),np.concatenate(C)

def render(data,name,direction,up=(0,0,1),w=1440,h=1100):
    V,F,C=data;d=np.array(direction,dtype=float);d/=np.linalg.norm(d);u=np.cross(up,d);u/=np.linalg.norm(u);v=np.cross(d,u)
    p=V@np.array([u,-v,d]).T;lo=p.min(0);hi=p.max(0);scale=min(w*.86/(hi[0]-lo[0]),h*.86/(hi[1]-lo[1]));p[:,:2]=(p[:,:2]-(hi[:2]+lo[:2])/2)*scale+[w/2,h/2]
    tri=V[F];n=np.cross(tri[:,1]-tri[:,0],tri[:,2]-tri[:,0]);n/=np.maximum(np.linalg.norm(n,axis=1)[:,None],1e-12);light=d*.45-u*.35+v*.85;light/=np.linalg.norm(light);s=np.clip(.52+.70*np.maximum(n@light,0),0,1.3);rgb=np.clip((C*s[:,None])**.72*255,0,255).astype(np.uint8)
    grad=np.linspace(216,242,h).astype(np.uint8);img=np.empty((h,w,3),np.uint8);img[:,:,0]=grad[:,None];img[:,:,1]=np.minimum(grad.astype(int)+5,255)[:,None];img[:,:,2]=np.minimum(grad.astype(int)+10,255)[:,None]
    depth=np.full((h,w),-1e10);raster(img,depth,p,F,rgb);Image.fromarray(img).save(P/name)

if __name__=='__main__':
    data=mesh(P/'07_implantation_indicative.step')
    render(data,'rendu_trois_quarts.png',(.65,-1,.55),w=1200,h=900)
    render(data,'rendu_conducteur.png',(0,-1,.43),w=1200,h=900)
    render(data,'rendu_arriere.png',(.7,1,.5),w=1200,h=900)
    local=mesh(P/'00_boitier_assemblage.step');render(local,'rendu_boitier.png',(.65,.38,1),up=(0,1,0))
    opened=mesh(P/'08_boitier_ouvert.step');render(opened,'rendu_interieur_CYD.png',(.52,.38,1),up=(0,1,0))
    s3=mesh(P/'09_implantation_S3.step');render(s3,'rendu_interieur_S3.png',(.52,.38,1),up=(0,1,0))
    rear=mesh(P/'11_detail_coque_arriere.step');render(rear,'rendu_percage_arriere.png',(.18,-.12,-1),up=(0,1,0))
    render(local,'rendu_connecteur_arriere.png',(.45,.24,-1),up=(0,1,0))

    sup=mesh(P/'12_support_avec_patins.step');render(sup,'rendu_support.png',(.6,-1,.8),w=1200,h=650)

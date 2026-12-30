"""Usage: python measure.py <original mounting plate zip> <original FPV zip> <original ESC zip>. Units assumed mm per source application."""
import io,sys,zipfile,hashlib,json,pathlib
import numpy as np,trimesh
from shapely.geometry import Polygon
D=pathlib.Path(__file__).parent
sources=[('front',1,[.5,2,3.5,5.5]),('fpv',2,[.5,2]),('esc',2,[.5,2,4])]
res={};meshes={}
for (name,axis,levels),path in zip(sources,sys.argv[1:]):
 with zipfile.ZipFile(path) as z:
  n=next(n for n in z.namelist() if n.lower().endswith('.stl'));raw=z.read(n)
 m=trimesh.load(io.BytesIO(raw),file_type='stl');meshes[name]=m
 sections=[]
 for h in levels:
  vec=np.eye(3)[axis];s=m.section(plane_origin=h*vec,plane_normal=vec);loops=[]
  for l in s.discrete:
   p=np.delete(l[:-1],axis,1);a=np.c_[2*p,np.ones(len(p))];c=np.linalg.lstsq(a,(p*p).sum(1),rcond=None)[0][:2];r=np.linalg.norm(p-c,axis=1);loops.append({'center':c.round(5).tolist(),'diameter_mean':round(float(2*r.mean()),5),'radial_sd':round(float(r.std()),5),'area':round(float(Polygon(p).area),5),'bbox':np.stack((p.min(0),p.max(0))).round(5).tolist()})
  sections.append({'section_axis':axis,'section_mm':h,'loops':loops})
 res[name]={'source_file':n,'sha256':hashlib.sha256(raw).hexdigest(),'extent_mm':m.extents.round(5).tolist(),'watertight':bool(m.is_watertight),'bodies':int(m.body_count),'sections':sections}
# Compare external outline at mid-thickness, independent of changed holes.
s=meshes['front'].section(plane_origin=[0,1.5,0],plane_normal=[0,1,0]);old=max([Polygon(l[:,[0,2]]-np.array([21,0])) for l in s.discrete],key=lambda p:p.area)
newm=trimesh.load(D/'pieces/01_gabarit_avant_4pts.stl');s=newm.section(plane_origin=[0,0,1.5],plane_normal=[0,0,1]);new=max([Polygon(l[:,:2]) for l in s.discrete],key=lambda p:p.area)
res['outline_comparison']={'old_area_mm2':old.area,'new_area_mm2':new.area,'new_outside_old_mm2':new.difference(old).area,'old_outside_new_mm2':old.difference(new).area,'hausdorff_mm':old.hausdorff_distance(new)}
(D/'measurements.json').write_text(json.dumps(res,indent=2));print(res['outline_comparison'])

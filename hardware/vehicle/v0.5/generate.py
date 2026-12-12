"""Rustler 4x4 V0.5 control carrier. Native OBJ coordinates; mm. No full vehicle fit claim.
Usage: python generate.py '/path/to/Rusty RX box.obj.txt'
"""
import cadquery as cq, numpy as np, trimesh, math, json, pathlib, sys, hashlib
from shapely.geometry import Polygon
from shapely.ops import unary_union
D=pathlib.Path(__file__).resolve().parent
P=D/'pieces';P.mkdir(exist_ok=True)
SRC=pathlib.Path(sys.argv[1]) if len(sys.argv)>1 else D.parent/'Rusty RX box.obj.txt'
M=trimesh.load(SRC,file_type='obj',force='mesh',process=False);M.merge_vertices(merge_tex=True,merge_norm=True)
def box(a,b,c,x=0,y=0,z=0): return cq.Workplane('XY').box(a,b,c,centered=(True,True,False)).translate((x,y,z))
def roundbox(a,b,c,r,x=0,y=0,z=0):return box(a,b,c,x,y,z).edges('|Z').fillet(r)
def cyl(d,h,x=0,y=0,z=0):return cq.Workplane('XY').center(x,y).circle(d/2).extrude(h).translate((0,0,z))
def slot(x,y,l,w,a=0,h=8,z=-1):return cq.Workplane('XY').center(x,y).slot2D(l,w,a).extrude(h).translate((0,0,z))
def poly(coords,h,z=0):return cq.Workplane('XY').polyline(coords).close().extrude(h).translate((0,0,z))
def vol(a):return sum(s.Volume() for s in a.solids().vals())
def overlap(a,b):return vol(a.intersect(b))
def bbox(a):b=a.val().BoundingBox();return [round(x,4) for x in (b.xlen,b.ylen,b.zlen)]
ANCH=[(0,-22),(0,22)]
POSTS=[(x,y) for x in (-24,24) for y in (-12.8,12.8)]
IMX=-14;BUX=14.5; Z0=3;LOW=6.5;DECK=19.5;T=3.5;RAIL=5;PCB=DECK+T+RAIL
IH=[(IMX-10.16,6.35),(IMX+10.16,6.35)]
# Anchor reference: body at z0; ears z7-11. No metal hardware below z0.
def mount_base():
 p=roundbox(57.4,31.7,Z0,3.8)
 for side in (-1,1):
  # root lies inside lower reference contour, bridge/ear begins exactly at z7
  p=p.union(box(9.4,4.3,8,0,side*13.65,3))
  p=p.union(poly([(-4.65,side*15.3),(4.65,side*15.3),(3.75,side*22),(-3.75,side*22)],4,7))
  p=p.union(cyl(7.8,4,0,side*22,7))
  p=p.cut(cyl(3.4,6,0,side*22,6))
 return p

def base():
 p=mount_base()
 for x,y in POSTS:
  p=p.union(cyl(5.8,DECK-Z0,x,y,Z0))
  p=p.union(box(4.5 if x<0 and y<0 else 9,2.2,7,-23.5 if x<0 and y<0 else math.copysign(20,x),math.copysign(14.4,y),Z0))
  p=p.cut(cyl(2.5,6.0,x,y,DECK-5.8)) # blind pilot, 5.8 mm available
 for x,y in IH:
  p=p.union(cyl(5,LOW-Z0,x,y,Z0))
  p=p.cut(cyl(1.7,5.1,x,y,LOW-4.9)) # M2 pilot; no underside breakout
 # Third support under unpopulated IMU PCB edge: confirm underside before tightening.
 p=p.union(box(5,2.4,LOW-Z0,IMX,-6.8,Z0))
 # Two insulating supports for power board; no drilling of PCB.
 for x in (BUX-6.5,BUX+6.5):p=p.union(box(3,10,LOW-Z0,x,0,Z0))
 for y in (-11.6,11.6):
  # Raised closed strap tunnels: no strap or buckle below the chassis seating plane.
  p=p.union(box(9,4.6,3.5,BUX,y,Z0))
  p=p.cut(box(6,5.2,1.8,BUX,y,Z0+.55))
 # small cable tie reliefs as integral loops in middle of base, no underside ties
 # wire corridor between modules is narrow: route power outside right end and signal outside left.
 return p

def deck():
 p=roundbox(86,45,T,2.5)
 # Top screw access after board removal; head countersink flush.
 for x,y in POSTS:
  p=p.cut(cyl(3.4,T+2,x,y,-1))
  cone=cq.Solid.makeCone(1.7,3.15,1.45,cq.Vector(x,y,T-1.45),cq.Vector(0,0,1))
  p=p.cut(cone)
 # anchor screwdriver notches, remain clear even when PCB is in place
 for x,y in ANCH:p=p.cut(cyl(9,T+2,x,y,-1))
 # central support pads, 2 lateral strap bands, open ends USB and antenna
 for x in (-19,19):
  p=p.union(box(6,10,RAIL,x,0,T))
  for y in (-19.5,19.5):p=p.cut(slot(x,y,8,3.2,h=T+2,z=-1))
 # open cooling apertures, preserve posts and strap bands
 for x in (-33,0,33):p=p.cut(slot(x,0,23,5,90,h=T+2,z=-1))
 # Adjustable end blocks in pairs, clear central dual USB area.
 # Slots run longitudinally near corners; screws inserted from below, fit blocks before board.
 for x in (-36.9,36.9):
  for y in (-14,14):p=p.cut(slot(x,y,10.4,2.6,0,h=T+2,z=-1))
 return p

def stop():
 # slide-in PCB end bumper, print 4; screw from below into pilot, shim as required
 p=roundbox(4.4,5,RAIL+3,0.8)
 p=p.cut(cyl(1.7,5.1,0,0,-.1))
 return p

def gauge_height():
 # inexpensive printable gauge for upper footprint, attach instead of deck; Z gauge via vertical upright
 p=roundbox(86,45,2,2.5)
 p=p.cut(roundbox(74,33,4,2,0,0,-1))
 for x,y in POSTS:
  p=p.union(cyl(9,2,x,y))
  # small ribs connecting pads to frame in both directions (overlap assured)
  p=p.union(box(6,8,2,x,math.copysign(15.8,y)))
  p=p.cut(cyl(3.4,4,x,y,-1))
 for x,y in ANCH:p=p.cut(cyl(9,4,x,y,-1))
 # height probe at centre of short sides, full assembled height 42 mm from original floor
 for x in (-40,40):p=p.union(box(6,5,22.5,x,0,0))
 return p

parts={'01_gabarit_interface_44':mount_base(),'02_socle_commande':base(),'03_plateau_ESP32':deck(),'04_butee_ESP32_x4':stop(),'05_gabarit_encombrement_superieur':gauge_height()}
# electronic envelopes; no claim of actual clone headers or USB position.
refs={'ESP32':box(76,33,14,0,0,PCB),'IMU':box(25.6,17.8,4.6,IMX,0,LOW),'BUCK':box(22.5,17.5,8,BUX,0,LOW)}
# End stops are installed outside the PCB's nominal envelope; model positions for L=76 and L=63.
# y ±14 means USB connectors in middle remain accessible, subject to actual clone.
def stops(L):
 return [stop().translate((s*(L/2+2.2+.3),y,DECK+T)) for s in (-1,1) for y in (-14,14)]

checks={}
def ck(n,ok,details=None):checks[n]={'pass':bool(ok),'details':details}
for n,p in parts.items():
 ck(n+'_solid',p.val().isValid() and len(p.solids().vals())==1,{'bbox_mm':bbox(p),'volume_mm3':round(vol(p),3)})
 cq.exporters.export(p,str(P/(n+'.step')));cq.exporters.export(p,str(P/(n+'.stl')),tolerance=.035,angularTolerance=.15)
 q=cq.importers.importStep(str(P/(n+'.step')))
 ck(n+'_STEP',q.val().isValid() and abs(vol(q)-vol(p))<.02)
 m=trimesh.load(P/(n+'.stl'),force='mesh');err=abs(m.volume-vol(p))/vol(p)
 ck(n+'_STL',m.is_watertight and m.is_winding_consistent and m.body_count==1 and err<.015,{'relative_volume_error':err})
# fit circles at representative horizontal mesh vertex planes, least squares
fits=[]
for x,y,d,z in [(0,-22,3.2,7),(0,22,3.2,7),(-33.33,7.225,2.6,8),(33.33,-7.225,2.6,8)]:
 v=M.vertices; a=v[(abs(v[:,2]-z)<1e-6)&(abs(np.linalg.norm(v[:,:2]-[x,y],axis=1)-d/2)<.01),:2]
 c=np.linalg.lstsq(np.c_[2*a,np.ones(len(a))],(a*a).sum(axis=1),rcond=None)[0];r=math.sqrt(c[2]+c[0]**2+c[1]**2)
 fits.append({'center_xy_mm':c[:2].tolist(),'diameter_mm':2*r,'z_mm':z,'vertices':len(a)})
 ck('source_circle_'+str((x,y)),np.linalg.norm(c[:2]-[x,y])<.001 and abs(2*r-d)<.001)
ck('source_mesh',M.is_watertight and M.body_count==1,{'vertices':len(M.vertices),'faces':len(M.faces),'bounds_mm':M.bounds.tolist()})
# compare lower outer silhouettes to original OBJ at cross sections. Not actual chassis collision test.
basep=parts['02_socle_commande'];tray=parts['03_plateau_ESP32'].translate((0,0,DECK))
mesh=trimesh.load(P/'02_socle_commande.stl',force='mesh')
def outer(m,z):
 sec=m.section(plane_normal=[0,0,1],plane_origin=[0,0,z]);polys=[Polygon(a[:,:2]).buffer(0) for a in sec.discrete if len(a)>3];return unary_union(polys)
for z in [.2,2.8,3.2,5.2,6.8,7.2,8.5,10.8]:
 a,b=outer(mesh,z),outer(M,z);delta=a.difference(b.buffer(.05)).area
 ck('source_outer_z_'+str(z),delta<.1,{'outside_mm2_beyond_0.05mm':delta})
for x,y in ANCH:
 ck('M3_clearance_'+str(y),overlap(basep,cyl(3.2,6,x,y,6))<.001)
 ck('M3_tool_base_'+str(y),overlap(basep,cyl(7,40,x,y,11))<.001)
 ck('M3_tool_tray_'+str(y),overlap(tray,cyl(7,40,x,y,11))<.001)
 ck('M3_tool_esp_'+str(y),overlap(refs['ESP32'],cyl(7,40,x,y,11))<.001)
for x,y in POSTS:
 ck('deck_pilot_'+str((x,y)),overlap(basep,cyl(2.4,5.7,x,y,DECK-5.7))<.001)
 ck('deck_screw_'+str((x,y)),overlap(tray,cyl(3.3,4,x,y,DECK-.1))<.001)
 ck('deck_countersink_'+str((x,y)),overlap(tray,cq.Workplane(obj=cq.Solid.makeCone(1.65,3.05,1.4,cq.Vector(x,y,DECK+T-1.4),cq.Vector(0,0,1))))<.001)
for x,y in IH:ck('IMU_pilot_'+str(x),overlap(basep,cyl(1.6,4.8,x,y,LOW-4.8))<.001)
for name,ref in refs.items():
 for pn,part in [('base',basep),('tray',tray)]:ck(name+'_'+pn,overlap(ref,part)<.001)
for y in (-11.6,11.6):ck('buck_strap_tunnel_'+str(y),overlap(basep,box(4.8,4.5,1.2,BUX,y,Z0+.85))<.001)
for x in (-19,19):
 for y in (-19.5,19.5):ck('esp_strap_slot_'+str((x,y)),overlap(tray,box(5.5,2.4,4.5,x,y,DECK-.5))<.001)
ck('base_tray_no_collision',overlap(basep,tray)<.001)
# Lower component connector service envelopes representative only: no specific clone pads asserted.
# IMU opposite side and buck wire exit +X: validate clear horizontal approach above floor.
services={'IMU_connecteur_y_neg':box(12,9,5,IMX,-13,LOW),'buck_sortie_x_pos':box(12,8,5,31,0,LOW),'ESP_USB_x_neg':box(18,23,9,-45,0,PCB),'ESP_antenne_x_pos':box(18,23,9,45,0,PCB)}
for n,s in services.items():
 for pn,p in [('base',basep),('tray',tray)]:ck(n+'_'+pn,overlap(p,s)<.001)
for L in (63,76):
 pcb=box(L,33,14,0,0,PCB)
 for i,p in enumerate(stops(L)):
  ck(f'stop_{L}_{i}_pcb',overlap(p,pcb)<.001)
  ck(f'stop_{L}_{i}_tray',overlap(p,tray)<.001)
  # Center of stop screw lies within the corresponding slot.
  b=p.val().BoundingBox();x=(b.xmin+b.xmax)/2;y=(b.ymin+b.ymax)/2
  ck(f'stop_{L}_{i}_screw',overlap(tray,cyl(2,3.5,x,y,DECK))<.001)
  ck(f'stop_{L}_{i}_USB',overlap(p,services['ESP_USB_x_neg'])<.001)
# all assembly pair checks for solids excluding intended screws (not modelled)
assy={'socle':basep,'plateau':tray,**refs,**{f'butee_{i+1}':p for i,p in enumerate(stops(76))}}
from itertools import combinations
for (an,a),(bn,b) in combinations(assy.items(),2):ck('assembly_'+an+'__'+bn,overlap(a,b)<.001)
ck('max_height',abs(max(v.val().BoundingBox().zmax for v in assy.values())-42)<.001)
ck('lower_top_clearance',DECK-(LOW+8)>=5,DECK-(LOW+8))
# gauge checking upper deck envelope and mounting compatibility
hg=parts['05_gabarit_encombrement_superieur'].translate((0,0,DECK))
ck('gauge_base',overlap(hg,basep)<.001)
for x,y in POSTS:ck('gauge_hole_'+str((x,y)),overlap(hg,cyl(3.2,4,x,y,DECK-1))<.001)
colors={'socle':(.24,.30,.34),'plateau':(.20,.36,.44),'ESP32':(.13,.43,.27),'IMU':(.12,.48,.30),'BUCK':(.15,.35,.55)}
def saveassembly(name,items):
 a=cq.Assembly(name=name)
 for n,p in items.items():a.add(p,name=n,color=cq.Color(*colors.get(n,(.30,.32,.34))))
 a.save(str(D/(name+'.step')))
saveassembly('00_assemblage_commande',assy)
saveassembly('00_implantation_ouverte',{'socle':basep,'IMU':refs['IMU'],'BUCK':refs['BUCK']})
for n in ('00_assemblage_commande','00_implantation_ouverte'):
 q=cq.importers.importStep(str(D/(n+'.step')));ck(n+'_reimport',all(s.isValid() for s in q.solids().vals()),{'solids':len(q.solids().vals())})
report={'version':'V0.5','source_sha256':hashlib.sha256(SRC.read_bytes()).hexdigest(),'source_holes':fits,'checks':checks,'limitations':['44 mm interface is relocated RX box, not confirmed original 6724','no common chassis coordinate frame with V0.4; gauge required simultaneously','reference comparison outer silhouette only; no physical chassis or transmission model','PCB envelopes nominal, underside pads and cable positions to verify','no simulation of stress, slicer, heat or RF','mount screws engagement, body height and battery removal to verify']}
(D/'validation.json').write_text(json.dumps(report,indent=2));print('checks',sum(c['pass'] for c in checks.values()),'/',len(checks));print('FAIL',[(n,c['details']) for n,c in checks.items() if not c['pass']])

"""V0.4: original parametric engineering based on measured interfaces, mm.
+Y rear, +X transverse, Z upwards. Front datum is narrow edge of 3916276.
No full chassis CAD, no physical validation. Sources: see README.
"""
import cadquery as cq, math, json, pathlib
import trimesh
D=pathlib.Path(__file__).parent
P=D/'pieces';P.mkdir(exist_ok=True)
def box(l,w,h,x=0,y=0,z=0):return cq.Workplane('XY').box(l,w,h,centered=(True,True,False)).translate((x,y,z))
def cyl(d,h,x=0,y=0,z=0):return cq.Workplane('XY').center(x,y).circle(d/2).extrude(h).translate((0,0,z))
def slot(x,y,l,w,a=0,h=12,z=-4):return cq.Workplane('XY').center(x,y).slot2D(l,w,a).extrude(h).translate((0,0,z))
def poly(coords,h,z=0):return cq.Workplane('XY').polyline(coords).close().extrude(h).translate((0,0,z))
A=[(-16.5,4),(16.5,4),(-22.35,43.5),(22.35,43.5)]
# independent trapezoid matching measured outline within approx 0.2 mm
outline=[(-19.41,0),(19.41,0),(20.85,.61),(21.36,1.55),(34.43,57.55),(34.4,58.56),(33.87,59.43),(32.48,60),(-32.48,60),(-33.87,59.43),(-34.4,58.56),(-34.43,57.55),(-21.36,1.55),(-20.85,.61)]
def base():
 p=poly(outline,3)
 for x,y in A[2:]:p=p.union(cyl(7,3,x,y,-3))
 for x,y in A:p=p.cut(cyl(3.35,10,x,y,-4))
 return p
# front mounting interface unchanged beneath the original flat plate.
# Camera pad is separated from VTX and does not obstruct front chassis screw axes.
V=[(x,y) for x in [-10,10] for y in [26,46]]
C=[(x,y) for x in [-5.5,5.5] for y in [5,14]]
ANT=[(x,y) for x in [-25,25] for y in [51.5,56.5]]
def video(pitch=20):
 V=[(x,y) for x in [-pitch/2,pitch/2] for y in [36-pitch/2,36+pitch/2]]
 p=base()
 for x,y in V:p=p.union(cyl(7,5,x,y,3))
 for x,y in V:p=p.cut(cyl(1.7,5.3,x,y,3)) # blind pilot, qualify screw or drill for actual insert
 # camera mounting pad, sits on top. Width 15, leaves tool access to outer screws.
 p=p.union(box(24,17,5,0,9,3).edges('|Z').fillet(2))
 for x,y in C:p=p.cut(cyl(2.5,5.3,x,y,3))
 # airflow holes in flat plate only, clear of the standoffs, no hardware below plane
 for y in [26,36,46]:p=p.cut(slot(0,y,14,4,h=4,z=-.5))
 # cable ties along rear edges, outside VTX keepout
 for x in [-24,24]:p=p.union(box(8,11,4,x,54,3).edges("|Z").fillet(1.3))
 for x,y in ANT:p=p.cut(cyl(1.7,4.2,x,y,3))
 return p
# bracket local z=0 sits on top of camera pad (global Z=8), camera axis local Z=H.
# camera axis transverse X. gap 21 mm, shim actual camera width to avoid distortion.
def camera(H):
 p=box(28,17,4,0,9).edges('|Z').fillet(1.5)
 for x,y in C:p=p.cut(cyl(3.4,5,x,y,-.5))
 for x in [-12.1,12.1]:
  # tapered triangular ears, thick base, free sightline towards -Y
  w=cq.Workplane('YZ',origin=(x-1.6,0,0)).polyline([(1,2.5),(17.5,2.5),(17.5,H-8),(15,H+7),(2,H+7),(0,H-4),(5,12)]).close().extrude(3.2)
  p=p.union(w)
 # adjustment slot for unknown lateral pivot longitudinal position, 2.4 mm width.
 p=p.cut(cq.Workplane('YZ').center(8,H).slot2D(8,2.4,0).extrude(32,both=True))
 # cylindrical tool keepouts around chassis screw axes at front, in global XY.
 for x,y in A[:2]:p=p.cut(cyl(8,100,x,y,-1))
 return p
# Alternate plate for ESP: mutually exclusive with video plate on same four screws.
# Board length can overhang at rear: keepout unvalidated, print gauge first.
# PCB mounted across plate along Y, nominal envelope 76 x 33; centred y=30.
def esp_alt():
 p=base()
 # two narrow support rails 4mm above base, not full underside contact.
 for x in [-12,12]:p=p.union(box(5,44,4,x,30,3).edges('|Z').fillet(1))
 for x in [-19.5,19.5]:
  for y in [20,38]:p=p.cut(slot(x,y,7,3.2,90,h=10,z=-1))
 for y in [17,30,46]:p=p.cut(slot(0,y,12,4,h=5,z=-1))
 return p
# Rx universal carrier: standalone plate; four longitudinal slots allow adaptable anchor offset.
# NOT a confirmed 6724 bolt pattern. Separate ESP/IMU/buck locations.
def rx():
 # Narrow dedicated ESP tray, no asserted 6724 dimensions. Power and IMU remain separate.
 p=box(54,82,4,0,0).edges('|Z').fillet(3)
 for x in [-22,22]:
  for y in [-28,28]:p=p.cut(slot(x,y,20,3.5,90,h=6,z=-1))
 for x in [-20.5,20.5]:
  for y in [-10,10]:p=p.cut(slot(x,y,7,3.2,90,h=6,z=-1))
 for x in [-11,11]:p=p.union(box(5,42,3,x,0,4).edges('|Z').fillet(1))
 return p
# Exact FPV diamond pattern coupon only, not a simultaneous mounting claim.
F=[(-14.25,0),(14.25,0),(0,-16),(0,9)]
foutline=[(0,-20),(-3.16,-19.56),(-6.99,-17.38),(-15.76,-6.76),(-17.42,-3.8),(-18,-.45),(-18,17),(-17.42,18.77),(-15.94,19.85),(15,20),(16.65,19.5),(17.8,18.08),(18,-.45),(17.85,-2.15),(16.72,-5.35),(6.99,-17.38),(3.16,-19.56)]
def antenna_tab():
 p=box(12,21,3,0,5).edges("|Z").fillet(1.4)
 for y in [-2.5,2.5]:p=p.cut(cyl(2.4,5,0,y,-1))
 for y in [8,13]:p=p.cut(slot(0,y,7,3.2,h=5,z=-1))
 return p
def fpv_gauge():
 p=poly(foutline,3)
 for x,y in F:p=p.cut(cyl(3.5,5,x,y,-1))
 return p
E=[(-23.4,0),(23.4,0),(4,27.9)]
def esc_gauge():
 p=box(56,9,3,0,0).union(box(9,36,3,4,13.5)).edges('|Z').fillet(1)
 for x,y in E:p=p.cut(cyl(3.4,5,x,y,-1))
 return p
# pilot coupon: choose actual screws/inserts before production.
def coupon():
 p=box(52,15,3).edges('|Z').fillet(2)
 for x,d,pilot in [(-18,7,1.7),(-6,7,2.1),(6,8,2.5),(18,8,3.5)]:p=p.union(cyl(d,5,x,0,3)).cut(cyl(pilot,5.2,x,0,3))
 return p
parts={'01_gabarit_avant_4pts':base(),'02_platine_moonlight_20':video(20),'02b_platine_moonlight_25':video(25),'03_camera_H40':camera(40),'04_camera_H55':camera(55),'05_platine_ESP_alternative':esp_alt(),'06_platine_RX_adaptable_NON_VALIDEE':rx(),'07_gabarit_FPV_losange':fpv_gauge(),'08_gabarit_ESC_3pts':esc_gauge(),'09_coupon_vis_inserts':coupon(),'10_pat_antenne_TPU':antenna_tab()}
def volume(p):return sum(s.Volume() for s in p.solids().vals())
def inter(a,b):return volume(a.intersect(b))
def bb(p):b=p.val().BoundingBox();return [round(v,3) for v in [b.xlen,b.ylen,b.zlen]]
checks={}
def ck(n,ok,details=None):checks[n]={'pass':bool(ok),'details':details}
for n,p in parts.items():
 ck(n+'_solid',p.val().isValid() and len(p.solids().vals())==1,{'bbox_mm':bb(p),'volume_mm3':round(volume(p),3)})
 cq.exporters.export(p,str(P/(n+'.step')));cq.exporters.export(p,str(P/(n+'.stl')),tolerance=.04,angularTolerance=.15)
 q=cq.importers.importStep(str(P/(n+'.step')));ck(n+'_step',q.val().isValid() and abs(volume(q)-volume(p))<.01)
 m=trimesh.load(P/(n+'.stl'));err=abs(m.volume-volume(p))/volume(p);ck(n+'_stl',m.is_watertight and m.is_winding_consistent and m.body_count==1 and err<.02,{'relative_volume_error':err})
for n in ['01_gabarit_avant_4pts','02_platine_moonlight_20','02b_platine_moonlight_25','05_platine_ESP_alternative']:
 p=parts[n]
 for x,y in A:
  ck(n+f'_M3_{x}_{y}',inter(p,cyl(3,12,x,y,-4))<.001)
 ck(n+'_underside_preserved',inter(p,box(100,80,3,0,30,-3))-sum(inter(p,cyl(7,3,x,y,-3)) for x,y in A[2:])<.001)
v=parts['02_platine_moonlight_20'];vtx=box(34.5,34.5,15.3,0,36,8)
ck('VTX_body',inter(v,vtx)<.001)
for x,y in V:ck(f'VTX_pilot_{x}_{y}',inter(v,cyl(1.6,5,x,y,3))<.001)
for x,y in A:ck(f'VTX_tool_{x}_{y}',inter(vtx,cyl(7,80,x,y,3))<.001)
for H,n in [(40,'03_camera_H40'),(55,'04_camera_H55')]:
 c=parts[n].translate((0,0,8));ck(n+'_base',inter(c,v)<.001);ck(n+'_VTX',inter(c,vtx)<.001)
 for x,y in A:ck(n+f'_tool_{x}_{y}',inter(c,cyl(7,90,x,y,3))<.001)
 for x,y in C:ck(n+f'_M3_{x}_{y}',inter(c,cyl(3,5,x,y,7.5))<.001)
 sweep=[]
 for deg in [-20,-10,0,10,20]:
  for dy in [-2.5,0,2.5]:
   env=box(19.6,24,19,0,8,8+H-9.5).rotate((0,8,8+H),(1,8,8+H),deg).translate((0,dy,0))
   cable=box(10,12,7,0,25,8+H-4).rotate((0,8,8+H),(1,8,8+H),deg).translate((0,dy,0))
   sweep.append([deg,dy,round(inter(env,c),5),round(inter(env,vtx),5),round(inter(cable,c),5),round(inter(cable,vtx),5)])
 ck(n+'_camera_sweep',max(max(r[2:]) for r in sweep)<.001,sweep)
# Strap and tool access for alternative ESP: screw heads can be installed before PCB, tool access not assumed after.
e=parts['05_platine_ESP_alternative'];esp=box(33,76,14,0,30,7)
ck('ESP_envelope',inter(e,esp)<.001)
rxp=parts['06_platine_RX_adaptable_NON_VALIDEE'];rxesp=box(33,76,14,0,0,7)
ck('RX_ESP_envelope',inter(rxp,rxesp)<.001)
for x in [-22,22]:
 for y in [-36,-20,20,36]:ck(f'RX_washer_to_ESP_{x}_{y}',inter(rxesp,cyl(7,12,x,y,4))<.001)
for x,y in F:ck(f'FPV_coupon_{x}_{y}',inter(parts['07_gabarit_FPV_losange'],cyl(3,5,x,y,-1))<.001)
for x,y in E:ck(f'ESC_coupon_{x}_{y}',inter(parts['08_gabarit_ESC_3pts'],cyl(3,5,x,y,-1))<.001)
for x,y in C:ck(f'camera_blind_pilot_{x}_{y}',inter(v,cyl(2.4,5,x,y,3))<.001)
v25=parts['02b_platine_moonlight_25'];ck('VTX25_body',inter(v25,vtx)<.001)
for x in [-12.5,12.5]:
 for y in [23.5,48.5]:ck(f'VTX25_pilot_{x}_{y}',inter(v25,cyl(1.6,5,x,y,3))<.001)
for n in ['03_camera_H40','04_camera_H55']:ck(n+'_VTX25_base',inter(parts[n].translate((0,0,8)),v25)<.001)
for x in [-25,25]:ck(f'antenna_tab_VTX25_plate_{x}',inter(parts['10_pat_antenne_TPU'].translate((x,54,7)),v25)<.001)
# Nominal side plug/service envelopes, no claim of actual connector pin location.
for side in [-1,1]:
 for n in ['02_platine_moonlight_20','02b_platine_moonlight_25']:
  ck(n+f'_side_service_{side}',inter(parts[n],box(12,22,10,side*23.25,36,8))<.001)
# Top-side antenna tabs are optional; no through hardware in the front mount.
for x in [-25,25]:
 tab=parts['10_pat_antenne_TPU'].translate((x,54,7))
 ck(f'antenna_tab_plate_{x}',inter(tab,v)<.001)
 ck(f'antenna_tab_VTX_{x}',inter(tab,vtx)<.001)
 for yy in [51.5,56.5]:ck(f'antenna_pilot_{x}_{yy}',inter(v,cyl(1.6,4,x,yy,3))<.001)
# Assembly only includes front plate, VTX envelope and one camera bracket; no chassis claims.
for H,n in [(40,'03_camera_H40'),(55,'04_camera_H55')]:
 ass=cq.Assembly(name=f'front_H{H}')
 ass.add(v,name='plate',color=cq.Color(.18,.22,.28));ass.add(parts[n].translate((0,0,8)),name='camera_support',color=cq.Color(.22,.40,.48));
 for x in [-25,25]:ass.add(parts['10_pat_antenne_TPU'].translate((x,54,7)),name=f'antenna_tab_{x}',color=cq.Color(.18,.50,.53))
 ass.add(vtx,name='VTX_ENVELOPE',color=cq.Color(.45,.45,.48));ass.add(box(19.6,24,19,0,8,8+H-9.5),name='CAMERA_ENVELOPE',color=cq.Color(.2,.2,.2));ass.save(str(D/f'00_assemblage_avant_H{H}.step'))
report={'version':'V0.4','checks':checks,'limitations':['reference 3916276 measured, chassis actual not scanned','FPV and ESC patterns only independent reference coupons','RX slots unverified; not a 6724 fit claim','camera height and view under body unverified','actual screw engagement, inserts, cable connectors, airflow, antenna placement and dynamic steering untested','no FEA/thermal/physical test']}
(D/'validation.json').write_text(json.dumps(report,indent=2));print('checks',sum(c['pass'] for c in checks.values()),'/',len(checks));print('FAIL',[(n,c['details']) for n,c in checks.items() if not c['pass']])

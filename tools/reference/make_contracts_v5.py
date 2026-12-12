#!/usr/bin/env python3
"""Fabrication offline v5 : struct LE + CRC stdlib ; aucun import codec produit.
Les verdicts sont des données de conception explicites, jamais déduits d'un decode.
"""
import binascii
import json
import struct
from pathlib import Path
ROOT = Path(__file__).resolve().parents[2]

def seal(body):
    return bytes(body) + struct.pack('<H', binascii.crc_hqx(body, 0xffff))

def cobs(raw):
    # Partition par les zéros ; valide ici car nos trames font moins de 254 octets.
    return b''.join(bytes([len(part)+1])+part for part in raw.split(b'\0')) + b'\0'

def radio(kind, payload=b'', direction='S>V', seq=2, ack=0, flags=0, nonce=0x0807060504030201, epoch=0x1817161514131211):
    return seal(struct.pack('<HBBQQIIBBH',0x5243,5,kind,nonce,epoch,seq,ack,flags,0,len(payload))+payload)

def uart(kind, payload=b'', boot=0x0807060504030201, epoch=0x1817161514131211, seq=1):
    return seal(struct.pack('<HBBQQIH',0x4442,5,kind,boot,epoch,seq,len(payload))+payload)

def request(action, step, transaction=0x04030201, req=1):
    return struct.pack('<IHBB',transaction,req,action,step)

def status(step, phase, reason=0, progress=0, faces=0, flags=0, revision=0, transaction=0x04030201, req=1):
    return struct.pack('<IHBBBBBBI',transaction,req,step,phase,reason,progress,faces,flags,revision)

def snapshot(extension=None, step=0, total=0):
    # Offsets absolus du contrat, pas sizeof d'un DTO ni import de la fixture v4.
    p=bytearray(97)
    def put(at, fmt, value): struct.pack_into('<'+fmt,p,at-26,value)
    for at,v in [(26,1),(27,255),(37,5),(38,255),(39,2),(40,5),(61,30),(62,0),(63,20),(64,80),(65,25),(66,20),(67,15),(68,10),(69,30),(102,35),(103,50)]: put(at,'B',v)
    put(70,'H',270); put(72,'H',50); put(88,'b',-128)
    for at in [82,89,91,93,95,97]: put(at,'H',65535)
    put(100,'B',step); put(101,'B',total)
    if extension:
        transaction,req,st,phase,reason,progress,faces,flags,revision=struct.unpack('<IHBBBBBBI',extension)
        assert st==step
        p[81:]=struct.pack('<IIHBBBBBB',transaction,revision,req,phase,reason,progress,faces,flags&1,flags)
    return bytes(p)

cases=[]
def add(name, link, direction, raw, accept=True, rule='nominal', framed=None):
    item=dict(name=name,link=link,direction=direction,decoded_hex=raw.hex(),length=len(raw),expected_codec_accept=accept,rule=rule)
    if link=='uart': item['framed_hex']=(cobs(raw) if framed is None else framed).hex()
    cases.append(item)

def mutate(name, source, offset, fmt, value, rule, reseal=True):
    src=next(x for x in cases if x['name']==source)
    b=bytearray.fromhex(src['decoded_hex'])
    struct.pack_into('<'+fmt,b,offset,value)
    raw=seal(b[:-2]) if reseal else bytes(b)
    add(name,src['link'],src['direction'],raw,False,rule)

def build():
    add('radio_hello','radio','S>V',radio(1,seq=0,epoch=0))
    add('radio_offer','radio','V>S',radio(2,seq=0))
    add('radio_confirm','radio','S>V',radio(3,seq=1))
    add('command_arm','radio','S>V',radio(16,struct.pack('<hHHH',0,0,0,2),ack=1,flags=1))
    add('command_run_boundary','radio','S>V',radio(16,struct.pack('<hHHH',-1000,200,1000,16),ack=1,flags=1))
    add('command_stop_dominates','radio','S>V',radio(16,struct.pack('<hHHH',1000,200,1000,30)))
    telemetry=struct.pack('<hhhhhhHHHBIbHHBBI',0,0,0,0,0,0,65535,65535,65535,1,0,-128,0,65535,0,0,0)
    assert len(telemetry)==34
    add('telemetry_unknown','radio','V>S',radio(17,telemetry,ack=2,flags=1))
    for action,steps in [(1,[1]),(2,range(2,10)),(3,[10]),(4,[0]),(5,[0]),(6,[0])]:
        for step in steps: add(f'req_{action}_{step}','radio','S>V',radio(32,request(action,step)))
    for phase in range(1,10):
        steps=range(2,10) if phase<=3 else ([10] if phase<=6 else (range(1,11) if phase in [7,8] else [0]))
        for step in steps:
            faces=(1<<min(max(step-2,0),6))-1
            reasons={1:[0],2:[0],3:[1,3,4]+([2] if step<=7 else []),4:[0],5:[0],6:[0],7:[0,5,6,9],8:[3,4,5,6,8,9,10]+([7] if step==10 else []),9:[0]}[phase]
            for reason in reasons:
                for progress in ([0,50,100] if phase==2 else ([100] if phase in [4,5,6] else [0])):
                    payload=status(step,phase,reason,progress,faces,1 if phase==6 else 0)
                    add(f'status_{phase}_{step}_{reason}_{progress}','radio','V>S',radio(33,payload))
    for reason in [3,5,8,10]: add(f'query_error_{reason}','radio','V>S',radio(33,status(0,8,reason)))
    for flags in [0,1,2]: add(f'record_status_{flags}','radio','V>S',radio(33,status(0,9,flags=flags,revision=7)))
    add('uart_hello','uart','C>S',uart(1,boot=0,seq=0))
    add('uart_status','uart','C>S',uart(4,struct.pack('<IIBI',1,1,0,0)))
    add('uart_diag','uart','S>C',uart(3,struct.pack('<IHIiiiIIIBBHH',1,0,0,0,0,0,0,0,0,0,0,0,0)))
    add('snapshot_absent','uart','S>C',uart(2,snapshot()))
    # Témoins B2 : attentes explicites, CRC/COBS recalculés, jamais un codec oracle.
    def domain_case(name, changes, accept):
        p=bytearray(snapshot())
        for at,fmt,value in [(37,'B',1),(39,'B',0),(40,'B',0)]+changes:
            struct.pack_into('<'+fmt,p,at-26,value)
        add('domain_'+name,'uart','S>C',uart(2,bytes(p)),accept,'domaines SNAPSHOT/édition')
    domain_case('view',[],True)
    for value in [180,270,900]: domain_case(f'wheel_{value}',[(70,'H',value)],True)
    for value in [0,1,179,181,899,901]: domain_case(f'wheel_bad_{value}',[(70,'H',value)],False)
    domain_case('view_id',[(41,'H',15)],False)
    domain_case('view_candidate',[(43,'i',5)],False)
    # Tous les IDs hérités restent représentables : bornes et grilles du registre.
    domains=[(1,0,100,5),(2,0,2,1),(3,0,20,5),(4,0,100,10),
             *[(i,0,100,5) for i in range(5,10)],(10,180,900,30),
             (11,0,1,1),(12,0,150,5),(13,0,70,5),(14,0,100,5)]
    for ident,lo,hi,grid in domains:
        for value in sorted({lo,lo+grid,hi}):
            domain_case(f'edit_{ident}_{value}',[(39,'B',1),(41,'H',ident),(43,'i',value)],True)
        for value in sorted({lo-1,hi+1}|({lo+1} if grid>1 else set())):
            domain_case(f'edit_bad_{ident}_{value}',[(39,'B',1),(41,'H',ident),(43,'i',value)],False)
    for ident in [0,15,65535]:
        domain_case(f'edit_unknown_{ident}',[(39,'B',1),(41,'H',ident)],False)
    domain_case('edit_expo_36',[(39,'B',1),(41,'H',13),(43,'i',36)],False)
    for mode in [2,3,4]:
        domain_case(f'inactive_id_mode_{mode}',[(39,'B',mode),(41,'H',1)],False)
        domain_case(f'inactive_candidate_mode_{mode}',[(39,'B',mode),(43,'i',5)],False)
    domain_case('cap_grid_valid',[(72,'H',55)],True)
    domain_case('cap_offgrid',[(72,'H',51)],False)
    add('snapshot_local_wait','uart','S>C',uart(2,snapshot(step=1,total=10)))
    for name,payload,step,total in [
        ('query_valid',status(0,9,flags=1,revision=7),0,0),
        ('query_invalid',status(0,9,flags=2,revision=7),0,0),
        ('query_error',status(0,8,3),0,0),
        ('wait',status(2,1),2,10),
        ('committed_wrap',status(10,6,progress=100,faces=63,flags=1),10,10)]:
        add('snapshot_'+name,'uart','S>C',uart(2,snapshot(payload,step,total)))
    for link,source in [('radio','req_1_1'),('uart','snapshot_absent')]:
        for version in [1,2,3,4,6]: mutate(f'{link}_reject_v{version}',source,2,'B',version,'version stricte 5')
        mutate(link+'_magic',source,0,'H',0,'magic')
        mutate(link+'_crc',source,-1,'B',0,'CRC',False)
        src=next(x for x in cases if x['name']==source)
        raw=bytes.fromhex(src['decoded_hex'])
        add(link+'_truncated',link,src['direction'],raw[:-1],False,'taille exacte')
        add(link+'_trailing',link,src['direction'],raw+b'\x00',False,'taille exacte')
        add(link+'_wrong_direction',link,'V>S' if link=='radio' else 'C>S',raw,False,'sens')
        mutate(link+'_length',source,30 if link=='radio' else 24,'H',0,'payload_len')
    for name,offset,fmt,val,rule in [
        ('zero_transaction',32,'I',0,'transaction non nulle'),('zero_request',36,'H',0,'request non nulle'),
        ('begin_id',36,'H',2,'BEGIN ID1'),('action',38,'B',7,'action réservée'),('begin_step',39,'B',2,'BEGIN step1'),
        ('imu_ack_flag',28,'B',1,'ACK conduite distinct'),('imu_ack_seq',24,'I',1,'ACK absent zéro'),
        ('header_reserved',29,'B',1,'réservé'),('header_flags',28,'B',2,'réservé'),
        ('zero_nonce',4,'Q',0,'nonce'),('zero_epoch',12,'Q',0,'epoch')]: mutate('req_reject_'+name,'req_1_1',offset,fmt,val,rule)
    for name,offset,val in [('capture_low',39,1),('capture_high',39,10)]: mutate(name,'req_2_2',offset,'B',val,'CAPTURE 2..9')
    for name,offset,val in [('phase0',39,0),('phase10',39,10),('faces',42,1),('flags3',43,3),('flags4',43,4),('progress',41,1),('reason',40,1),('step',38,1)]:
        mutate('status_reject_'+name,'status_1_2_0_0',offset,'B',val,'table STATUS')
    mutate('status_reject_committed_not_durable','status_6_10_0_100',43,'B',0,'COMMITTED flags1')
    mutate('status_reject_retry_wrong_face_gyro','status_3_8_1_0',40,'B',2,'WRONG_FACE faces seulement')
    mutate('status_reject_save_failed_step','status_8_2_3_0',40,'B',7,'SAVE_FAILED step10')
    mutate('query_error_revision','query_error_3',44,'I',1,'ERROR consultation sans assertion durable')
    for name,offset,val in [('mirror',121,0),('flags',122,3),('phase0_nonzero',117,0),('total',101,10),('faces',120,1),('arm_allowed',60,16),('bench',60,4),('ffb_enabled',59,8)]:
        mutate('snapshot_reject_'+name,'snapshot_query_valid',offset,'B',val,'CAL_IMU projection stricte')
    mutate('snapshot_reject_outside','snapshot_query_valid',40,'B',0,'extension hors CAL_IMU')
    mutate('snapshot_reject_edit','snapshot_query_valid',41,'H',1,'aucune édition CAL_IMU')
    mutate('snapshot_reject_absent_valid','snapshot_absent',121,'B',1,'phase0 tout zéro')
    for name,source,offset,fmt,val,rule in [
        ('command_reserved','command_arm',38,'H',1,'bit0 réservé'),('arm_run','command_arm',38,'H',18,'ARM RUN incompatibles'),
        ('arm_not_neutral','command_arm',32,'h',1,'ARM neutre'),('accel201','command_run_boundary',34,'H',201,'plafond dur'),
        ('fault_reserved','telemetry_unknown',51,'I',4,'fault bit2'),('car_arm_pending','telemetry_unknown',50,'B',4,'état voiture'),
        ('telemetry_reserved','telemetry_unknown',61,'B',1,'réservé'),('telemetry_validity','telemetry_unknown',56,'H',128,'validité'),
        ('ui_fault','uart_status',34,'B',4,'render_fault'),('diag_reserved','uart_diag',64,'H',1,'réservé'),
        ('snapshot_reason2','snapshot_absent',36,'B',2,'reason réservé'),('snapshot_reserved','snapshot_absent',59,'H',128,'flag réservé')]:
        mutate(name,source,offset,fmt,val,rule)
    for name,source,offset,fmt,val,rule in [
        ('unknown_radio_type','req_1_1',3,'B',34,'type réservé'),('unknown_uart_type','snapshot_absent',3,'B',5,'type réservé'),
        ('steering1001','command_run_boundary',32,'h',1001,'direction bornée'),('brake1001','command_run_boundary',36,'H',1001,'frein borné'),
        ('hello_seq','radio_hello',20,'I',1,'HELLO seq0'),('confirm_seq','radio_confirm',20,'I',2,'CONFIRM seq1'),
        ('telemetry_invalid_imu_nonzero','telemetry_unknown',32,'h',1,'IMU invalide zéro'),
        ('telemetry_invalid_battery','telemetry_unknown',44,'H',7000,'batterie invalide sentinelle'),
        ('telemetry_valid_battery_sentinel','telemetry_unknown',56,'H',2,'sentinelle jamais valide'),
        ('telemetry_invalid_rssi','telemetry_unknown',55,'b',-50,'RSSI invalide sentinelle'),
        ('telemetry_invalid_cap','telemetry_unknown',60,'B',1,'cap invalide zéro'),
        ('query_error_flags','query_error_3',43,'B',1,'ERROR consultation sans assertion durable'),
        ('record_status_step','record_status_1',38,'B',1,'RECORD_STATUS step0'),
        ('snapshot_zero_transaction','snapshot_query_valid',107,'I',0,'transaction non nulle'),
        ('snapshot_zero_request','snapshot_query_valid',115,'H',0,'request non nulle'),
        ('snapshot_progress101','snapshot_query_valid',119,'B',101,'progression bornée'),
        ('snapshot_nonzero_candidate','snapshot_query_valid',43,'i',1,'aucune édition CAL_IMU'),
        ('snapshot_ffb_command','snapshot_query_valid',74,'h',1,'FFB interdit'),
        ('snapshot_invalid_axes','snapshot_absent',76,'h',1,'axes invalides zéro'),
        ('snapshot_invalid_state','snapshot_absent',27,'B',2,'état distant invalide inconnu'),
        ('snapshot_cap21','snapshot_absent',99,'B',21,'cap local borné'),
        ('snapshot_expo_offgrid','snapshot_absent',102,'B',36,'grille paramètres'),
        ('snapshot_operating_mode','snapshot_absent',105,'B',2,'mode réservé')]:
        mutate(name,source,offset,fmt,val,rule)
    base=next(x for x in cases if x['name']=='snapshot_absent')
    raw=bytes.fromhex(base['decoded_hex'])
    for name,framed in [('cobs_overrun',b'\xff\x01\x00'),('cobs_embedded_zero',b'\x02\x00\x00'),('cobs_missing_delimiter',cobs(raw)[:-1]),('cobs_overflow',b'\x01'*130+b'\x00')]:
        add(name,'uart','S>C',raw,False,'COBS/bornes',framed)
    assert len({x['name'] for x in cases})==len(cases)
    return dict(schema_version=1,contract_version=5,provenance='synthetic',production_codec=False,
                source='docs/contracts.md §§3–4 ; struct LE, binascii.crc_hqx ; verdicts explicites',cases=cases)

if __name__=='__main__':
    target=ROOT/'tests/fixtures/contracts/v5.json'
    data=build()
    target.write_text(json.dumps(data,indent=2,ensure_ascii=False)+'\n')
    print(f'{len(cases)} vecteurs v5 écrits ; v4 jamais lu ni écrit')

#include "rtos.hpp"
#include "steering.hpp"
#include "prototype_ffb.hpp"
#include <cstdio>

using namespace rc::usb;
namespace {
UsbRuntimeService service;
usb_host_client_config_t client{};
usb_device_desc_t descriptor{0x046d,0xc294,64,0x1350};
alignas(usb_config_desc_t) constexpr std::uint8_t compat[]{
  9,2,25,0,1,1,4,0x80,0x64,
  9,4,0,0,1,3,0,0,0,
  7,5,0x81,3,8,0,2};
// Configuration G29 6401 capturée au banc, issue du test USB du dépôt RC.
alignas(usb_config_desc_t) constexpr std::uint8_t config[]{
  9,2,66,0,2,1,4,0x80,0x64,
  9,4,0,0,2,3,0,0,0,
  9,0x21,0x11,1,0,1,0x22,123,0,
  7,5,0x81,3,16,0,2,7,5,1,3,64,0,2,
  9,4,1,0,1,3,0,0,0,
  9,0x21,0x11,1,0,1,0x22,54,0,
  7,5,0x82,3,20,0,2};
usb_transfer_t transfers[3]{};
std::uint8_t buffers[3][1032]{};
unsigned allocations{}, now{}, switched{}, initialized{}, polled{}, valid{};
unsigned starts{}, updates{}, slot_stops{}, off{}, last_play{}, token{};
constexpr unsigned lost_publisher=420, expiry=lost_publisher+proto::lease_ms;
constexpr int center=33007;
namespace fast_imu {
bool active{};
constexpr unsigned begin=120;
void observe(const UsbRuntimeSnapshot& u, bool valid) {
  if (now<begin) return;
  if (now==begin) token=u.proto_generation;
  assert(valid && token && token==u.proto_generation && !proto::trip_for(token));
  assert(!u.ffb_errors && u.last_error==Error::None);
  if(now%5!=0) return;
  unsigned elapsed=now-begin;
  // 5 ms model, 10 ms changes, 20 ms repeats, immediate decrease and STOP.
  int demand=elapsed>=70?0:elapsed>=65?60:std::min(300,60+int(elapsed)*6);
  proto::mailbox.publish({token,u.usb_epoch,now,now,u.last_report_ms,
                          center-1600,demand,15});
}
void check(const std::uint8_t* b) {
  constexpr unsigned stamp[]={1,11,21,31,41,61,66,71};
  constexpr unsigned clips[]={15,30,45,61,76,76,15,0};
  unsigned n=updates+starts+slot_stops;
  assert(n<8 && now==begin+stamp[n] && b[6]==clips[n]);
  if(!b[6]) { assert(b[0]==0x13); ++slot_stops; return; }
  assert(b[1]==0x0b && b[4]==0xff);
  if(n==0) { assert(b[0]==0x11); ++starts; }
  else { assert(b[0]==0x1c); ++updates; }
}
}
// Course entre le producteur station et le client USB, sur deux cœurs.
// Les deux renouvellements sont légitimes. Seul le dernier reste visible.
namespace mailbox_race {
bool active{}, crossed{};
constexpr unsigned first=180, boundary=first+40, end=first+70;
unsigned epoch{},hid{},applied{};
static_assert(proto::lease_ms==40);
int raw() { return now<first ? center : now<boundary-1 ? 35786 : 35727; }
void observe(const UsbRuntimeSnapshot& u, bool wheel_valid) {
  if (now<first) return;
  if (now==first) {
    token=u.proto_generation;
    epoch=u.usb_epoch;
    assert(u.last_report_ms==now);
    proto::mailbox.publish({token,epoch,now,now,now,center,300});
  }
  assert(token && token==u.proto_generation && !proto::trip_for(token));
  assert(wheel_valid && !u.ffb_errors && u.last_error==Error::None);
  assert(!proto::skipped_inputs.load() && now-u.last_report_ms<=1);
  if (now>first) assert(u.ffb_state==3);
  if (now==boundary-1) {
    hid=u.last_report_ms;
    assert(hid==now && proto::raw(u.last_report_bytes.data())==35727);
    proto::mailbox.publish({token,epoch,now,now,hid,center,200}); // +39 ms
  }
  if (now>=boundary+1) assert(crossed && applied);
}
void cross() {
  assert(!crossed && now==boundary && now-hid==1);
  proto::Lease hidden{};
  proto::mailbox.read(hidden);
  assert(hidden.token==token && hidden.sent_ms==first+39 && hidden.command==200);
  // step() a mémorisé +40 ms. Pendant handle_events, l'horloge simulée
  // esp_timer_get_time avance, puis la station remplace la publication.
  ++now;
  crossed=true;
  proto::mailbox.publish({token,epoch,now,now,hid,center,100}); // +41 ms
}
void check(const std::uint8_t* b) {
  if (const auto* cause=proto::trip_for(token))
    std::fprintf(stderr,"Arrêt imprévu %s à +%u ms dans handle_events\n",cause,now-first);
  assert(b[1]==0x0b); // Ni STOP ni F5 ne sont justifiés dans cette course.
  if (now==first+1) { assert(b[0]==0x11); ++starts; }
  else { assert(b[0]==0x1c); ++updates; }
  if (!crossed) assert(b[6]==76);
  else {
    // Le clip descend, la mise à jour est donc immédiate. La valeur de
    // +39 ms aurait produit 51, celle du bail expiré 76.
    assert(b[6]==25);
    if (!applied) assert(now==boundary+1);
    ++applied;
  }
}
}
// Séparer l'âge de la commande, celui de la position utilisée lors du calcul
// et celui du tout dernier rapport G29. Horloge de la vraie tâche USB simulée.
namespace hid_age {
enum Case { none, copied, pending_out, live_lost, publisher_lost, early_resume };
Case mode=none;
constexpr unsigned first=180, sent=first+19, stale=first+40, newer=stale-9;
constexpr unsigned expire=sent+40, end=expire+16;
static_assert(stale-sent==21 && stale-newer==9 && proto::lease_ms==40);
bool pending() { return mode==pending_out || mode==early_resume; }
bool recoverable() { return mode==copied || pending(); }
unsigned stop_time() { return stale+(pending()?3u:0u); }
// Dans early_resume, l'éditeur publie déjà à t=221. L'OUT initial
// n'est rendu qu'à t=223, et l'acquittement du STOP arrive à t=224.
unsigned publish_time() { return stale+(mode==early_resume?1u:6u); }
unsigned restart_time() { return std::max(stop_time(),publish_time())+1u; }
unsigned fault_time() { return mode==live_lost?stale:mode==publisher_lost?expire:end; }
int raw() { return now<first?center:now<newer?35786:35727; }
// Les vérifications portent sur les octets transmis, même si les variables
// internes de la station disent qu'un arrêt a été demandé.
void check(const std::uint8_t* b) {
  if (b[0]==0x13 || b[0]==0xf5) {
    for (unsigned i=1;i<7;++i) assert(!b[i]);
    if (b[0]==0x13) {
      assert(now==stop_time() || (mode==publisher_lost && now==expire));
      ++slot_stops;
    } else {
      assert(!recoverable() && now==fault_time()+1 && slot_stops);
      ++off;
    }
    return;
  }
  // Première consigne à 6 %. La deuxième à 12 % n'est possible qu'après
  // une nouvelle publication qui utilise le rapport G29 à jour.
  assert(b[1]==0x0b);
  if (now<stale) assert(now==sent+1 && b[0]==0x11 && b[6]==15);
  else {
    assert(recoverable() && now>=restart_time() && slot_stops==1 && !off && b[6]==30);
    if (now==restart_time()) assert(b[0]==0x11);
    else assert(b[0]==0x1c && now-last_play>=20);
  }
  if (b[0]==0x11) ++starts; else ++updates;
  last_play=now;
}
void observe(const UsbRuntimeSnapshot& u, bool wheel_valid) {
  // L'incident compte une seule fois, même si plusieurs cycles USB attendent
  // un OUT ou la nouvelle consigne. Une vraie perte G29 n'est pas une pause.
  const unsigned pauses=(now>=stale && mode!=live_lost)?1u:0u;
  assert(proto::skipped_inputs.load()==pauses);
  if (now<sent) return;
  if (now==sent) {
    token=u.proto_generation;
    assert(token && u.last_report_ms==first && proto::raw(u.last_report_bytes.data())==35786);
    proto::mailbox.publish({token,u.usb_epoch,now,now,u.last_report_ms,center,60});
  }
  if (now==stale) {
    assert(now-u.last_report_ms==(mode==live_lost?40u:9u));
    if (mode!=live_lost) assert(proto::raw(u.last_report_bytes.data())==35727);
  }
  if (now<fault_time()) {
    if (const auto* cause=proto::trip_for(token)) {
      std::fprintf(stderr,"Arrêt imprévu %s à %u ms, commande=%u ms, copie HID=%u ms, G29=%u ms\n",
                   cause,now,now-sent,now-first,now-u.last_report_ms);
    }
    assert(wheel_valid && u.proto_generation==token && !proto::trip_for(token));
    assert(!u.ffb_errors && u.last_error==Error::None);
    if (now>sent && now<stale) assert(u.ffb_state==3 && !slot_stops);
    if (now>stop_time() && (now<restart_time() || !recoverable()))
      assert(u.ffb_state==0 && slot_stops==1 && !off);
    if (recoverable() && now>=restart_time()) assert(u.ffb_state==3 && starts==2);
  } else {
    const auto* cause=proto::trip_for(token);
    assert(!wheel_valid && u.ffb_state==4 && u.proto_generation!=token);
    assert(cause && !std::strcmp(cause,mode==live_lost?"USB_LIVE":"USB_AUTH"));
  }
  // Même génération qu'au début. Après une vraie faute, même des publications
  // fraîches ne doivent jamais réactiver le ressort avec l'ancien jeton.
  if ((recoverable() && now>=publish_time() && (now-publish_time())%10==0) || now>fault_time()) {
    if (recoverable()) assert(now-u.last_report_ms<=9);
    proto::mailbox.publish({token,u.usb_epoch,now,now,u.last_report_ms,center,120});
  }
}
}
// Chaque scénario est un processus neuf. Aucun état de pile USB n'est réinitialisé
// artificiellement entre la prise d'appui, la relâche et l'éventuel défaut.
namespace wall {
enum Case { original, left, right, square, invalid_get, late_out, disconnect };
Case mode=original;
constexpr unsigned begin=120;
unsigned trigger=430, end=550, full_clips=0;
unsigned next_input=begin, last_input{}, inputs{}, cut{}, delayed{}, last_submit{}, polls_in_contact{};
int latest=center, request{};
const char* reason() {
  switch (mode) {
    case square: return "BTN_SQUARE";
    case invalid_get: return "USB_GET";
    case late_out: return "USB_OUT";
    case disconnect: return "USB_GONE";
    default: return nullptr;
  }
}
bool released() { return (mode==left || mode==right) && now>=trigger; }
int raw() {
  if (now<begin) return center;
  // Angle en dixièmes de degré. Sur le côté droit 130,3° puis 129,1°
  // reproduisent les deux positions HID entourant le défaut du journal.
  constexpr int points[]={1291,1303,1291,1273,1290,1250,1273,1350,1290};
  const unsigned t=(now-begin)%160, i=t/20;
  const int angle=released()?1230 : now>=430?1400 : now>=begin+300?1290 :
      points[i]+(points[i+1]-points[i])*int(t%20)/20;
  return mode==left ? center-(6524*angle+450)/900 : center+(6892*angle+450)/900;
}
void check(const std::uint8_t* b) {
  if (b[0]==0x13 || b[0]==0xf5) {
    assert(cut || released());
    for (unsigned i=1;i<7;++i) assert(!b[i]);
    if (b[0]==0x13) ++slot_stops;
    else { assert(slot_stops); ++off; }
    return;
  }
  assert(now>begin && !cut && !released());
  assert(b[0]==(starts?0x1c:0x11) && b[1]==0x0b);
  assert(b[4]==0xff && b[6]>0);
  // Décoder la zone morte indépendamment de l'encodeur testé.
  const int lo=((int(b[2])<<3)|((b[5]>>1)&7))<<5;
  const int hi=((int(b[3])<<3)|((b[5]>>5)&7))<<5;
  assert(lo<center && center<hi);
  assert(mode==left ? latest<lo : latest>hi);
  const int bound=rc::g29range::wall(latest,true);
  const auto allowed=mode==left?std::max(bound,request):std::min(bound,request);
  assert(b[6]==proto::wall_clip(allowed,latest));
  assert(b[6]<8 || b[6]==255 || b[6]%8==0);
  if((mode==left || mode==right) && now>=450 && now<trigger) {
    assert(b[6]==255 && b[4]==0xff);
    ++full_clips;
  }
  if (!starts) ++starts; else ++updates;
  last_submit=now;
  if (mode==late_out && now>=trigger && !delayed) delayed=now;
}
}
int position() {
  if (mailbox_race::active) return mailbox_race::raw();
  if (hid_age::mode) return hid_age::raw();
  if (wall::mode) return wall::raw();
  if (now<200 || (now>=260 && now<290)) return center;
  return now>=290 ? 26483 : 39899;
}
// Observer les octets effectivement transmis, sans réutiliser l'encodeur testé.
void check_native(const std::uint8_t* b) {
  if (initialized<7) {
    constexpr std::uint8_t init[][7]={{0x13},{0xf5},{0x23},{0x43},{0x83},{0xf8,0x81,0x84,0x03},{0x0d}};
    assert(!std::memcmp(b,init[initialized],7));
    ++initialized;
    return;
  }
  if (fast_imu::active) return fast_imu::check(b);
  if (mailbox_race::active) return mailbox_race::check(b);
  if (hid_age::mode) return hid_age::check(b);
  if (wall::mode) return wall::check(b);
  if (b[0]==0x13 || b[0]==0xf5) {
    for (unsigned i=1;i<7;++i) assert(!b[i]);
    if (b[0]==0x13) {
      assert(now==260 || now==330 || now==398 || now==expiry);
      ++slot_stops;
    } else {
      assert(now==331 || now==399 || now==expiry+1);
      ++off;
    }
    return;
  }
  assert((now>220 && now<260) || (now>290 && now<330) ||
         (now>360 && now<398) || (now>lost_publisher && now<expiry));
  assert(b[1]==0x0b); // Uniquement le ressort natif symétrique.
  constexpr auto d=center>>5;
  assert(b[2]==d/8 && b[3]==d/8 && b[5]==(d%8)*34);
  assert(b[4]==(now<260?0x88:0x99) && b[6]==(now<260?140:153));
  if (b[0]==0x11) {
    assert(starts==slot_stops);
    ++starts;
  } else {
    assert(b[0]==0x1c && starts==slot_stops+1 && now-last_play>=20);
    ++updates;
  }
  last_play=now;
}
usb_transfer_t *ctrl{}, *in{}, *out{};
// Compter les transferts livrés dans le faux pilote, indépendamment des
// publications et des soumissions. Les STOP et les échecs ne comptent pas.
unsigned sent_out_ms{}, expected_ack{}, expected_max_clip{};
void check_ack() {
  const auto value=proto::spring_ack.load();
  assert((value>>8)==expected_ack);
  assert((value&255u)==expected_max_clip);
}
struct Done {};
void event(bool attach) {
  usb_host_client_event_msg_t e{};
  e.event=attach?USB_HOST_CLIENT_EVENT_NEW_DEV:USB_HOST_CLIENT_EVENT_DEV_GONE;
  e.new_dev.address=1; e.dev_gone.dev_hdl=&descriptor;
  client.async.client_event_callback(&e,client.async.callback_arg);
}
void finish(usb_transfer_t*& pending,int n,usb_transfer_status_t state=USB_TRANSFER_STATUS_COMPLETED) {
  auto* t=pending;
  check_ack();
  if (t==out && state==USB_TRANSFER_STATUS_COMPLETED && n==7 && now-sent_out_ms<30) {
    const auto* b=t->data_buffer;
    if ((b[0]==0x11 || b[0]==0x1c) && b[1]==0x0b && b[6]) {
      ++expected_ack;
      expected_max_clip=std::max(expected_max_clip,unsigned(b[6]));
    }
  }
  pending=nullptr;
  t->status=state;
  t->actual_num_bytes=n;
  t->callback(t);
  check_ack();
}
void report(std::uint8_t* data,int raw) {
  const std::uint8_t bytes[]{8,0,0,0,std::uint8_t(raw),std::uint8_t(raw>>8),255,255,255,128,128,16};
  std::copy_n(bytes,12,data);
  if (fast_imu::active || mailbox_race::active || hid_age::mode) return;
  if (wall::mode) { wall::latest=raw; return; }
  if (now==150 || now>=200) data[6]=0;
  if (now>=300) data[7]=0;
  if (now>=400) data[8]=0;
}
}
std::int64_t esp_timer_get_time() { return now*1000; }
esp_err_t usb_host_client_handle_events(usb_host_client_handle_t,int) {
  if (now==0) event(true);
  if (now==60) { assert(switched==2); event(false); }
  if (now==65) { descriptor={0x046d,0xc24f,64,0x6401}; event(true); }
  if ((!wall::mode && now==500) || (wall::mode==wall::disconnect && now==wall::trigger)) {
    if (wall::mode) wall::cut=now;
    event(false);
    if (in) finish(in,0,USB_TRANSFER_STATUS_NO_DEVICE);
    if (ctrl) finish(ctrl,0,USB_TRANSFER_STATUS_NO_DEVICE);
    if (out) finish(out,0,USB_TRANSFER_STATUS_NO_DEVICE);
    return ESP_OK;
  }
  // Suspendre brièvement EP0, tout en laissant fonctionner les interruptions
  // IN et les transferts OUT. Dans live_lost, suspendre aussi IN jusqu'à 40 ms.
  const bool wait_get=hid_age::mode && now>hid_age::first && now<=hid_age::stale;
  if (ctrl && !wait_get) {
    const auto request=ctrl->data_buffer[1];
    if (request==9) {
      assert(switched<2 && ctrl->data_buffer[8]==0xf8);
      assert(ctrl->data_buffer[9]==(switched?0x09:0x0a));
      ++switched;
      finish(ctrl,15);
    } else if (request==6) finish(ctrl,131);
    else if (request==0x0a) finish(ctrl,0,USB_TRANSFER_STATUS_ERROR); // SET_IDLE peut échouer
    else {
      assert(request==1);
      ++polled;
      if (wall::mode && now>=wall::begin+20 && now<wall::trigger) ++wall::polls_in_contact;
      report(ctrl->data_buffer+8,position());
      if (wall::mode==wall::invalid_get && now>=wall::trigger && !wall::cut) {
        assert(now-wall::last_input==9 && now<wall::trigger+18); // 8 ms + 1 ms de transfert
        wall::cut=now;
        ctrl->data_buffer[8]=15; // D-pad impossible alors que l’ancien rapport HID reste frais.
      }
      finish(ctrl,20);
    }
  }
  if (fast_imu::active) {
    if (out) finish(out,7);
    if (in && now>=fast_imu::begin) { report(in->data_buffer,center); finish(in,12); }
    return ESP_OK;
  }
  if (mailbox_race::active) {
    if (out) finish(out,7);
    if (now>=mailbox_race::first) {
      assert(in);
      report(in->data_buffer,position());
      finish(in,12);
    }
    if (now==mailbox_race::boundary) mailbox_race::cross();
    return ESP_OK;
  }
  if (hid_age::mode) {
    using namespace hid_age;
    if (out && !(pending() && now>sent && now<stop_time())) finish(out,7);
    if (now==first || (mode!=live_lost && now==newer) || now>stale) {
      assert(in);
      report(in->data_buffer,position());
      finish(in,12);
    }
    return ESP_OK;
  }
  if (wall::mode) {
    if (out && (!wall::delayed || now-wall::delayed>=30)) {
      if (wall::delayed && !wall::cut) wall::cut=now;
      finish(out,7);
    }
    const bool stop=wall::mode==wall::square && now==wall::trigger;
    // Un trou HID bref force un contrôle EP0. Les autres cas conservent
    // les rapports naturels, sans besoin d'interroger le volant en continu.
    const bool quiet=wall::mode==wall::invalid_get && now>=wall::trigger && now<wall::trigger+18;
    if (in && !quiet && (now>=wall::next_input || stop || now==wall::trigger)) {
      report(in->data_buffer,position());
      if (stop) {
        wall::cut=now;
        in->data_buffer[0]=0x28;
      }
      finish(in,12);
      wall::last_input=now;
      wall::next_input=now+1+(wall::inputs++%4);
    }
    return ESP_OK;
  }
  if (out) {
    finish(out,7);
  }
  if (now==150) { assert(in); report(in->data_buffer,23221); finish(in,12); }
  if (now==260 || now==290 || now==330 || now==lost_publisher) {
    assert(in);
    report(in->data_buffer,position());
    if (now==330) in->data_buffer[0]=0x28; // Carré, arrêt FFB seul.
    finish(in,12);
  }
  return ESP_OK;
}
void vTaskDelay(unsigned dt) {
  assert(dt==1 && now<(wall::mode?wall::end:600u));
  check_ack(); // Le transfert en vol ne doit pas déjà apparaître dans le bilan.
  auto u=service.snapshot_and_drain();
  auto w=rc::steer::sample(u,now);
  if (fast_imu::active) {
    fast_imu::observe(u,w.valid);
    if(++now>=fast_imu::begin+80) throw Done{};
    return;
  }
  if (mailbox_race::active) {
    mailbox_race::observe(u,w.valid);
    if (++now>=mailbox_race::end) throw Done{};
    return;
  }
  if (hid_age::mode) {
    hid_age::observe(u,w.valid);
    if (++now>=hid_age::end) throw Done{};
    return;
  }
  if (wall::mode) {
    using namespace wall;
    if (now==begin) token=u.proto_generation;
    if (now>=begin && !cut) {
      assert(token && token==u.proto_generation && w.valid && !w.stop && !u.ffb_errors);
      assert(u.state==UsbHostState::NativeReady && u.last_error==Error::None);
      if (now>begin && !released()) assert(u.ffb_state==3 && !slot_stops && !off);
      if (released() && now>=trigger+10) assert(u.ffb_state==0);
      assert(!proto::trip_for(token));
    }
    if (cut) {
      assert(token!=u.proto_generation);
      const auto* cause=proto::trip_for(token);
      assert(cause && reason() && !std::strcmp(cause,reason()));
      if (mode==invalid_get || mode==late_out) assert(!w.valid && u.ffb_state==4);
      if (mode==disconnect) assert(!w.valid && !u.interface_claimed);
      if (mode==square && now>cut+10) assert(!u.ffb_state && !u.ffb_errors);
    }
    // Continuer à publier l'ancien jeton après la coupure ne doit pas
    // recréer de ressort. Le contrôleur simulé publie à 100 Hz.
    if (now>=begin && now%10==0 && u.last_report_valid) {
      const auto raw=proto::raw(u.last_report_bytes.data());
      request=rc::g29range::contact(raw,request);
      if (!released()) assert(mode==left?request<0:request>0);
      else assert(!request);
      proto::mailbox.publish({token,u.usb_epoch,now,now,u.last_report_ms,
                              rc::g29range::center,request,0,request!=0});
    }
    if (++now>=end) throw Done{};
    return;
  }
  if (now<65 || now>=500) assert(!w.valid);
  if (now>=100 && now<expiry) {
    assert(w.valid && !w.stop && u.stop_sequence>=1 && u.stop_epoch==u.usb_epoch);
    assert(u.state==UsbHostState::NativeReady && !u.ffb_errors);
    assert(u.ffb_state==0 || u.ffb_state==1 || u.ffb_state==3);
    assert(!service.request_ffb_bench(222));
    if (now<150) assert(!w.steering && !w.accelerator && !w.brake);
    if (now==150) assert(w.steering==1000 && w.accelerator==1000 && !w.brake);
    if (now>=215) assert(w.steering==rc::steer::normalize(position()) && w.accelerator==1000);
    if (now>=315) assert(w.brake==1000 && w.peak_brake==1000);
    if (now==245 || now==315 || now==380 || now==440) assert(u.ffb_state==3);
    if (now==275 || now==350 || now==410) assert(!u.ffb_state);
    if (now==330) assert(token!=u.proto_generation && u.ffb_state==1);
    if (now==397) proto::revoke(); // Modèle privé de mesures IMU.
    if (now==220 || now==360 || now==lost_publisher) token=u.proto_generation;
    // Réémettre avec l'ancien jeton après Carré ne doit pas relancer le ressort.
    if ((now>=220 && now<=390 && now%10==0) || now==lost_publisher) {
      const int demand=now<290 ? 550 : -600;
      proto::mailbox.publish({token,u.usb_epoch,now,now,u.last_report_ms,center,demand});
    }
    ++valid;
  }
  if (now>=expiry && now<500) {
    assert(!w.valid && u.ffb_state==4);
    const auto* cause=proto::trip_for(token);
    assert(cause && !std::strcmp(cause,"USB_AUTH"));
  }
  if (++now>=510) throw Done{};
}
esp_err_t usb_host_client_register(const usb_host_client_config_t* c,usb_host_client_handle_t* h) { client=*c; *h=&client; return ESP_OK; }
esp_err_t usb_host_device_open(usb_host_client_handle_t,std::uint8_t,usb_device_handle_t* d) { *d=&descriptor; return ESP_OK; }
esp_err_t usb_host_get_device_descriptor(usb_device_handle_t,const usb_device_desc_t** d) { *d=&descriptor; return ESP_OK; }
esp_err_t usb_host_get_active_config_descriptor(usb_device_handle_t,const usb_config_desc_t** d) { *d=reinterpret_cast<const usb_config_desc_t*>(descriptor.idProduct==0xc294 ? compat : config); return ESP_OK; }
esp_err_t usb_host_device_close(usb_host_client_handle_t,usb_device_handle_t) { assert(!ctrl && !in && !out); return ESP_OK; }
esp_err_t usb_host_interface_claim(usb_host_client_handle_t,usb_device_handle_t,std::uint8_t n,std::uint8_t a) { assert(n==0 && a==0); return ESP_OK; }
esp_err_t usb_host_interface_release(usb_host_client_handle_t,usb_device_handle_t,std::uint8_t) { assert(!ctrl && !in && !out); return ESP_OK; }
esp_err_t usb_host_transfer_alloc(std::size_t n,int,usb_transfer_t** t) {
  assert(allocations<3); const auto i=allocations++; *t=&transfers[i]; **t={};
  (*t)->data_buffer=buffers[i]; (*t)->data_buffer_size=n; return ESP_OK;
}
esp_err_t usb_host_transfer_submit_control(usb_host_client_handle_t,usb_transfer_t* t) {
  assert(!ctrl && t==&transfers[0] && t->bEndpointAddress==0); ctrl=t; return ESP_OK;
}
esp_err_t usb_host_transfer_submit(usb_transfer_t* t) {
  if (t->bEndpointAddress==0x81) { assert(!in && t==&transfers[1]); in=t; }
  else {
    assert(!out && t==&transfers[2] && t->bEndpointAddress==1 && t->num_bytes==7);
    check_native(t->data_buffer);
    sent_out_ms=now;
    out=t;
  }
  return ESP_OK;
}
esp_err_t usb_host_endpoint_halt(usb_device_handle_t,std::uint8_t) { return ESP_OK; }
esp_err_t usb_host_endpoint_flush(usb_device_handle_t,std::uint8_t) { return ESP_OK; }
esp_err_t usb_host_endpoint_clear(usb_device_handle_t,std::uint8_t) { return ESP_OK; }

int main(int argc,char** argv) {
  static_assert(!proto::qualified && proto::spring_enabled);
  if (argc>1) {
    assert(argc==2);
    constexpr const char* names[]={"","left","right","square","invalid_get","late_out","disconnect"};
    for (unsigned i=1;i<sizeof(names)/sizeof(*names);++i)
      if (!std::strcmp(names[i],argv[1])) wall::mode=static_cast<wall::Case>(i);
    constexpr const char* ages[]={"","copied","pending_out","live_lost","publisher_lost","early_resume"};
    for (unsigned i=1;i<sizeof(ages)/sizeof(*ages);++i)
      if (!std::strcmp(ages[i],argv[1])) hid_age::mode=static_cast<hid_age::Case>(i);
    mailbox_race::active=!std::strcmp(argv[1],"mailbox_race");
    fast_imu::active=!std::strcmp(argv[1],"fast_imu");
    assert(fast_imu::active || wall::mode || hid_age::mode || mailbox_race::active);
    if(wall::mode==wall::left || wall::mode==wall::right) {
      wall::trigger+=30000;
      wall::end+=30000;
    }
  }
  // Balayage de la consigne aux deux butées et dans la cellule centrale.
  for (int demand=-1001;demand<=1001;++demand) {
    const proto::Lease lease{1,1,0,0,0,center,demand};
    for (int raw:{26483,center-32,center,center+32,39899}) {
      auto packet=proto::packet(lease,raw,false);
      const auto mag=unsigned(demand<0?-demand:demand);
      const bool restoring=(demand>0 && raw>center+32) || (demand<0 && raw<center-32);
      if (!restoring || mag>1000 || !mag) {
        assert(packet==proto::Packet{0x13});
      } else {
        assert(packet[0]==0x11 && packet[1]==0x0b);
        assert(packet[4]==17*(15*packet[6]/255));
        assert(packet[6]==std::max(1u,mag*255/1000));
      }
    }
  }
  assert(service.start() && station_task);
  try { station_task(nullptr); } catch (const Done&) {}
  check_ack();
  assert(expected_ack && expected_max_clip);
  if(fast_imu::active) {
    assert(starts==1 && updates==6 && slot_stops==1 && !off && expected_ack==7 && expected_max_clip==76);
    std::puts("V9.5 P3 USB: changed 10 ms, steady 20 ms, immediate drop, STOP OK");
    return 0;
  }
  if (mailbox_race::active) {
    assert(switched==2 && initialized==7 && starts==1 && updates>=2);
    assert(expected_max_clip==76); // Les clips suivants de 25 ne remplacent pas le pic.
    assert(mailbox_race::crossed && mailbox_race::applied>=2 && !proto::skipped_inputs.load());
    std::puts("USB +39/+41 ms : publication récente appliquée, même jeton, aucune pause");
    return 0;
  }
  if (hid_age::mode) {
    assert(switched==2 && initialized==7);
    if (hid_age::recoverable()) assert(starts==2 && slot_stops==1 && !off);
    else assert(starts==1 && slot_stops && off==1);
    std::printf("USB %s : ressort=%u, STOP=%u, F5=%u, pauses=%u\n",
                argv[1],starts,slot_stops,off,proto::skipped_inputs.load());
    return 0;
  }
  assert(!proto::skipped_inputs.load());
  if (wall::mode) {
    using namespace wall;
    assert(switched==2 && initialized==7 && inputs>=120 && starts==1 && updates>=5);
    assert(!polls_in_contact);
    if(mode==left || mode==right) assert(full_clips>=1490 && expected_max_clip==255);
    if (mode==disconnect) assert(cut==trigger && !slot_stops && !off);
    else if (released()) assert(!cut && slot_stops==1 && !off);
    else assert(cut>=trigger && slot_stops==1 && off==1 && last_submit<cut);
    if (mode==late_out) {
      assert(delayed>=trigger && cut==delayed+30);
      assert(expected_ack+1==starts+updates); // OUT tardif rejeté, malgré le statut COMPLETED.
    }
    std::printf("USB %s : HID=%u, ressort=%u, mises à jour=%u, STOP=%u, F5=%u\n",
                argv[1],inputs,starts,updates,slot_stops,off);
    return 0;
  }
  assert(switched==2 && initialized==7 && polled>=40 && valid==expiry-100);
  assert(starts==4 && updates>=4 && slot_stops==4 && off==3);
  assert(expected_ack==starts+updates && expected_max_clip==153);
  std::printf("C294 -> C24F/6401, USB init=%u, GET_REPORT=%u, HID valid=%u, spring=%u, updates=%u, centre, Square, revoke, timeout, disconnect OK\n",
              initialized,polled,valid,starts,updates);
}

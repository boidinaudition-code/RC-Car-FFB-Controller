#include "station_core/station_core.hpp"
#include "contracts/validation.hpp"
#include "wire/codec.hpp"

#include <array>
#include <cassert>
#include <cstdint>

namespace {

using namespace rc::contracts;
using namespace rc::station;
using namespace rc::usb;

template <typename T>
bool is_wire_valid(const T& payload) {
  rc::wire::Codec codec;
  std::array<std::uint8_t, kMaxCobsBytes + 1> buf{};
  const UartType t = std::is_same_v<T, Snapshot> ? UartType::Snapshot : UartType::Diag;
  const auto res = codec.encode_uart(UartFrame{{t, 0x1111ULL, 0x2222ULL, 1}, payload},
                                     Direction::StationToCyd, {buf.data(), buf.size()});
  return res.value.has_value();
}

UsbRuntimeSnapshot make_native_g29_usb(std::uint32_t epoch, std::uint32_t report_seq,
                                         const std::array<std::uint8_t, 12>& report) {
  UsbRuntimeSnapshot s{};
  s.state = UsbHostState::NativeReady;
  s.interface_claimed = true;
  s.usb_epoch = epoch;
  s.device.vid = 0x046Du;
  s.device.pid = 0xC24Fu;
  s.device.bcd_device = 0x6400u;
  s.device.has_interface_0 = true;
  s.device.in_ep = 0x81u;
  s.device.out_ep = 0x01u;
  s.device.in_mps = 16;
  s.device.out_mps = 64;
  s.report_seq = report_seq;
  s.last_report_valid = (report_seq > 0);
  s.last_report_bytes.assign(report.begin(), report.end());
  return s;
}

void test_safety_invariants() {
  static_assert(!BenchSafetyPolicy::kAllowArm);
  static_assert(!BenchSafetyPolicy::kAllowArmPending);
  static_assert(!BenchSafetyPolicy::kAllowFfb);
  static_assert(!BenchSafetyPolicy::kAllowEspNow);
  static_assert(!BenchSafetyPolicy::kAllowEsc);
  static_assert(!BenchSafetyPolicy::kAllowServo);
  static_assert(!BenchSafetyPolicy::kAllowActuators);
  static_assert(!BenchSafetyPolicy::kAllowAutoRearm);
  static_assert(!BenchSafetyPolicy::kAllowQualificationBypass);
  static_assert(!BenchSafetyPolicy::kAllowNvsPersistence);

  StationApp app(0x53544131ULL, 0x43594435ULL);
  const std::array<std::uint8_t, 12> r = {0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x80, 0x80, 0x10};
  const auto usb = make_native_g29_usb(1, 1, r);
  app.step(100, usb);

  // Meme avec UI_STATUS sain, jamais d'ARM ni de FFB ni de radio
  UiStatus ui{};
  ui.rendered_snapshot_seq = 1;
  ui.render_counter = 1;
  ui.render_fault = 0;
  ui.firmware_version = 0x01050000u;
  assert(app.on_ui_status(ui, 0x53544131ULL, 0x43594435ULL, 110));
  assert(app.cyd_ok(110));

  const Snapshot snap = app.build_snapshot(120);
  assert(is_wire_valid(snap));
  assert(snap.local_state == State::Disarmed);
  assert(snap.car_state == State::Unknown);
  assert(snap.car_fault == 0);
  assert(snap.ffb_permille == 0);
  assert(snap.ffb_cap_permille == 0);
  assert((snap.flags & (1u << 1)) == 0);  // RADIO_OK = 0
  assert((snap.flags & (1u << 2)) == 0);  // IMU_OK = 0
  assert((snap.flags & (1u << 3)) == 0);  // FFB_ENABLED = 0
  assert((snap.flags & (1u << 4)) == 0);  // FFB_COMMAND_ACTIVE = 0
  assert((snap.flags & (1u << 9)) == 0);  // CAR_CALIBRATED = 0
  assert((snap.flags & (1u << 10)) != 0); // BENCH = 1
  assert((snap.flags & (1u << 11)) != 0); // FFB_LOCKED = 1
  assert((snap.flags & (1u << 12)) == 0); // ARM_ALLOWED = 0
  assert((snap.flags & (1u << 5)) != 0);  // CYD_OK = 1
}

void test_pedals_and_partial_validity() {
  StationApp app(0x1111ULL, 0x2222ULL);
  // Pedale ch0=0 (enfoncee 1000), ch1=128 (~498), ch2=255 (repos 0), direction non-nulle mais non qualifiee
  const std::array<std::uint8_t, 12> r = {0x08, 0x00, 0x00, 0x00, 0x34, 0x12, 0x00, 0x80, 0xFF, 0x80, 0x80, 0x10};
  app.step(200, make_native_g29_usb(1, 1, r));

  // V2: En NativeReady, le mapping pédales par défaut (0,1,2) est auto-configuré.
  // La direction reste explicitement non qualifiée (steering == 0).
  const Snapshot s_auto = app.build_snapshot(200);
  assert(is_wire_valid(s_auto));
  assert((s_auto.validity & (1u << 1)) != 0);
  assert(s_auto.accel == 1000);
  assert(s_auto.brake == (255u - 128u) * 1000u / 255u);
  assert(s_auto.steering == 0);
  assert(app.qualification().pedals_qualified);
  assert(!app.qualification().steering_qualified);

  // Si le mapping pédales est effacé manuellement, INPUT_AXES repasse a 0 pour cet epoch
  app.clear_pedal_map();
  app.step(205, make_native_g29_usb(1, 2, r));
  const Snapshot s_unconf = app.build_snapshot(205);
  assert(is_wire_valid(s_unconf));
  assert((s_unconf.validity & (1u << 1)) == 0);
  assert(s_unconf.accel == 0 && s_unconf.brake == 0 && s_unconf.steering == 0);
  assert(!app.qualification().pedals_qualified);
  assert(!app.qualification().steering_qualified);

  // Diag expose toujours les valeurs brutes pour la qualification
  const Diag d = app.build_diag(1);
  assert(is_wire_valid(d));
  assert((d.diag_validity & (1u << 1)) != 0);
  assert(d.raw_steering == 0x1234);
  assert(d.raw_accel == 0);
  assert(d.raw_brake == 128);

  // Apres confirmation mapping pedales (ch0=accel, ch1=brake) -> INPUT_AXES = 1, steering reste 0
  assert(app.confirm_pedal_map(0, 1, 2));
  app.step(210, make_native_g29_usb(1, 3, r));
  const Snapshot s_conf = app.build_snapshot(210);
  assert(is_wire_valid(s_conf));
  assert((s_conf.validity & (1u << 1)) != 0);
  assert(s_conf.accel == 1000);
  assert(s_conf.brake == (255u - 128u) * 1000u / 255u);
  assert(s_conf.steering == 0);
}

void test_dpad_navigation_and_edit_limits() {
  StationApp app(0x1111ULL, 0x2222ULL);
  assert(app.set_button_bit(LogicalAction::Validate, 0));
  assert(app.set_button_bit(LogicalAction::Cancel, 1));
  assert(app.set_button_bit(LogicalAction::Home, 2));

  const std::array<std::uint8_t, 12> neutral = {0x08, 0, 0, 0, 0, 0, 255, 255, 255, 0, 0, 0};
  app.step(100, make_native_g29_usb(1, 1, neutral));
  assert(app.page() == 1);

  // D-pad droite (nibble 2) -> Page 2
  const std::array<std::uint8_t, 12> dpad_r = {0x02, 0, 0, 0, 0, 0, 255, 255, 255, 0, 0, 0};
  app.step(120, make_native_g29_usb(1, 2, dpad_r));
  assert(app.page() == 2);
  app.step(140, make_native_g29_usb(1, 3, neutral));

  // D-pad bas (nibble 4) -> selection 1 (ProfileId)
  const std::array<std::uint8_t, 12> dpad_d = {0x04, 0, 0, 0, 0, 0, 255, 255, 255, 0, 0, 0};
  app.step(160, make_native_g29_usb(1, 4, dpad_d));
  assert(app.selection() == 1);
  app.step(180, make_native_g29_usb(1, 5, neutral));

  // Validate (bit 0 -> bit 4 du byte 0 = 0x10) -> mode EDITION
  const std::array<std::uint8_t, 12> btn_val = {0x18, 0, 0, 0, 0, 0, 255, 255, 255, 0, 0, 0};
  app.step(200, make_native_g29_usb(1, 6, btn_val));
  assert(app.ui_mode() == 1);
  app.step(220, make_native_g29_usb(1, 7, neutral));

  // D-pad haut -> augmente profil 0 -> 1, puis encore -> 2, puis clamp a 2
  const std::array<std::uint8_t, 12> dpad_u = {0x00, 0, 0, 0, 0, 0, 255, 255, 255, 0, 0, 0};
  app.step(240, make_native_g29_usb(1, 8, dpad_u));
  assert(app.params().candidate() == 1);
  app.step(260, make_native_g29_usb(1, 9, neutral));
  app.step(280, make_native_g29_usb(1, 10, dpad_u));
  assert(app.params().candidate() == 2);
  app.step(300, make_native_g29_usb(1, 11, neutral));
  app.step(320, make_native_g29_usb(1, 12, dpad_u));
  assert(app.params().candidate() == 2);

  // Cancel (bit 1 -> 0x20) -> annule sans modifier ProfileId
  const std::array<std::uint8_t, 12> btn_cancel = {0x28, 0, 0, 0, 0, 0, 255, 255, 255, 0, 0, 0};
  app.step(340, make_native_g29_usb(1, 13, btn_cancel));
  assert(app.ui_mode() == 0);
  assert(app.params().get(ParamId::ProfileId) == 0);
}

void test_usb_disconnect_and_epoch_invalidation() {
  StationApp app(0x1111ULL, 0x2222ULL);
  assert(app.set_button_bit(LogicalAction::Validate, 0));
  assert(app.confirm_pedal_map(0, 1, 2));

  // Bouton deja presse a la connexion -> bloque jusqu'au relachement
  const std::array<std::uint8_t, 12> btn0 = {0x18, 0, 0, 0, 0, 0, 100, 255, 255, 0, 0, 0};
  app.step(100, make_native_g29_usb(1, 1, btn0));
  assert(app.page() == 1); // Pas d'ouverture Rapides

  // Deconnexion USB -> invalidation immediate
  UsbRuntimeSnapshot disc{};
  disc.state = UsbHostState::Disconnected;
  app.step(150, disc);
  const Snapshot s_disc = app.build_snapshot(150);
  assert(is_wire_valid(s_disc));
  assert((s_disc.flags & (1u << 0)) == 0);
  assert((s_disc.validity & (1u << 1)) == 0);
  assert(s_disc.accel == 0);
}

void test_uart_loss_and_cyd_timeout() {
  StationApp app(0x1111ULL, 0x2222ULL);
  UiStatus ui{};
  ui.rendered_snapshot_seq = 1;
  ui.render_counter = 1;
  ui.render_fault = 0;
  ui.firmware_version = 0x01050000u;
  assert(app.on_ui_status(ui, 0x1111ULL, 0x2222ULL, 100));
  assert(app.cyd_ok(1099));
  assert(!app.cyd_ok(1100)); // Timeout >= 1000 ms

  // Mauvais boot/epoch -> rejete
  assert(!app.on_ui_status(ui, 0x9999ULL, 0x2222ULL, 1200));
  assert(!app.cyd_ok(1200));
}

// V2: Auto-configuration du mapping pédales et boutons dès que natif prêt
void test_auto_configure_mappings() {
  StationApp app(0x1111ULL, 0x2222ULL);
  const std::array<std::uint8_t, 12> r = {0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x80, 0x80, 0x10};

  // Dès le premier step avec native_ready, le mapping doit être auto-configuré
  app.step(100, make_native_g29_usb(1, 1, r));
  assert(app.qualification().pedals_qualified);
  assert(app.pedal_map().confirmed);
  assert(app.pedal_map().accel_channel == 0);
  assert(app.pedal_map().brake_channel == 1);
  assert(app.pedal_map().clutch_channel == 2);

  // Boutons auto-configurés (mapping G29 physique)
  assert(app.button_map().validate_bit == 0);  // Croix
  assert(app.button_map().cancel_bit == 2);    // Rond
  assert(app.button_map().home_bit == 3);      // Triangle
}

// V2: Validité granulaire des axes (pédales OK, direction NOK sans 24V)
void test_partial_axes_validity() {
  StationApp app(0x1111ULL, 0x2222ULL);

  // Rapport avec pédales valides, direction non-nulle
  const std::array<std::uint8_t, 12> r = {0x08, 0x00, 0x00, 0x00, 0x34, 0x12, 0x00, 0x80, 0xFF, 0x80, 0x80, 0x10};

  app.step(100, make_native_g29_usb(1, 1, r));

  const Snapshot s = app.build_snapshot(120);
  assert(is_wire_valid(s));

  // INPUT_AXES (bit 1) mis pour les pédales qualifiées, avec flag BENCH (bit 10) -> direction bloquée
  assert((s.validity & (1u << 1)) != 0);
  assert((s.flags & (1u << 10)) != 0); // BENCH
  assert((s.flags & (1u << 11)) != 0); // FFB_LOCKED
  assert((s.flags & (1u << 12)) == 0); // ARM_ALLOWED = 0

  // Valeurs : accel/brake envoyées, steering = 0
  assert(s.accel == 1000);  // ch0 = 0 -> enfoncé
  assert(s.brake == (255u - 128u) * 1000u / 255u);  // ch1 = 128 -> ~498
  assert(s.steering == 0);  // Direction non qualifiée -> 0

  // Fraîcheur requise pour qualification
  assert(app.qualification().pedals_qualified);
  assert(!app.qualification().steering_qualified);
  assert(app.qualification().buttons_qualified);
}

// V2: Fraîcheur du rapport - expiration invalide les qualifications
void test_report_freshness_expiry() {
  StationApp app(0x1111ULL, 0x2222ULL);
  assert(app.set_button_bit(LogicalAction::Validate, 0));
  assert(app.set_button_bit(LogicalAction::Cancel, 2));
  assert(app.set_button_bit(LogicalAction::Home, 3));

  const std::array<std::uint8_t, 12> r = {0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x80, 0x80, 0x10};

  app.step(100, make_native_g29_usb(1, 1, r));
  app.step(110, make_native_g29_usb(1, 2, r));
  assert(app.qualification().report_fresh);
  assert(app.qualification().pedals_qualified);

  // Avancer le temps au-delà de kReportStaleMs (500ms) sans nouveau rapport
  app.step(700, make_native_g29_usb(1, 2, r)); // Même seq, temps avancé
  assert(!app.qualification().report_fresh);
  assert(!app.qualification().pedals_qualified);
  assert(!app.qualification().buttons_qualified);

  // Nouveau rapport -> fraîcheur restaurée
  app.step(710, make_native_g29_usb(1, 3, r));
  assert(app.qualification().report_fresh);
  assert(app.qualification().pedals_qualified);
}

// V2: Changement d'epoch USB -> reset mappings
void test_usb_epoch_change_resets_mappings() {
  StationApp app(0x1111ULL, 0x2222ULL);
  assert(app.set_button_bit(LogicalAction::Validate, 0));
  assert(app.set_button_bit(LogicalAction::Cancel, 2));
  assert(app.set_button_bit(LogicalAction::Home, 3));

  const std::array<std::uint8_t, 12> r = {0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x80, 0x80, 0x10};

  app.step(100, make_native_g29_usb(1, 1, r));
  app.step(110, make_native_g29_usb(1, 2, r));
  assert(app.pedal_map().confirmed);

  // Changement d'epoch (nouvelle connexion physique) -> reset puis re-auto-config
  app.confirm_pedal_map(1, 0, 2); // mapping custom
  assert(app.pedal_map().accel_channel == 1);
  app.step(200, make_native_g29_usb(2, 1, r));
  assert(app.pedal_map().confirmed);
  assert(app.pedal_map().accel_channel == 0); // revenus aux défauts G29
}

// V2: Mapping paramètres pages 2 et 3 selon UI approuvée
void test_page2_page3_parameter_mapping() {
  StationApp app(0x1111ULL, 0x2222ULL);
  assert(app.set_button_bit(LogicalAction::Validate, 0));
  assert(app.set_button_bit(LogicalAction::Cancel, 2));
  assert(app.set_button_bit(LogicalAction::Home, 3));

  const std::array<std::uint8_t, 12> r = {0x08, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0x80, 0x80, 0x10};
  app.step(100, make_native_g29_usb(1, 1, r));
  app.step(110, make_native_g29_usb(1, 2, r));

  // Page 2 (Réglages rapides) - 6 lignes (0-5)
  assert(app.max_selection_for_page(2) == 5);

  // Page 3 (FFB avancé) - 6 lignes (0-5)
  assert(app.max_selection_for_page(3) == 5);

  // ParamForSelection page 2
  assert(app.param_for_selection(2, 0) == ParamId::GainPct);           // Gain FFB global
  assert(app.param_for_selection(2, 1) == ParamId::ProfileId);         // Profil actif
  assert(app.param_for_selection(2, 2) == ParamId::BrightnessPct);     // Luminosité
  assert(app.param_for_selection(2, 3) == ParamId::SteeringExpoPct);   // Expo direction
  assert(app.param_for_selection(2, 4) == ParamId::AccelProgressPct);  // Progressivité accel.
  assert(app.param_for_selection(2, 5) == ParamId::WheelRangeDeg);     // Plage volant

  // ParamForSelection page 3
  assert(app.param_for_selection(3, 0) == ParamId::CenterPct);         // Recentrage
  assert(app.param_for_selection(3, 1) == ParamId::DampingPct);        // Amortissement
  assert(app.param_for_selection(3, 2) == ParamId::LateralPct);        // Effort latéral
  assert(app.param_for_selection(3, 3) == ParamId::YawPct);            // Lacet
  assert(app.param_for_selection(3, 4) == ParamId::RoadPct);           // Bosses
  assert(app.param_for_selection(3, 5) == ParamId::GainPct);           // Gain global
}

void test_steering_display() {
  StationApp app(1,2);
  std::array<std::uint8_t,12> r{8,0,0,0,0,0,255,255,255,0,0,0};
  auto sample=[&](unsigned seq,unsigned raw,unsigned ms) {
    r[4]=raw&255; r[5]=raw>>8;
    auto u=make_native_g29_usb(1,seq,r);
    u.device.bcd_device=0x6401;
    app.step(ms,u);
  };
  sample(1,31122,100);
  assert(!app.qualification().steering_qualified);
  assert((app.build_snapshot(100).flags&(1u<<10))==0);
  sample(2,33168,105);
  assert(app.build_snapshot(105).steering<0);
  assert(!app.qualification().steering_qualified);
  assert(app.enable_steering_display());
  sample(3,0,110);
  assert(app.build_snapshot(110).steering==1000);
  sample(4,31122,120);
  assert(app.build_snapshot(120).steering==0);
  sample(5,65535,130);
  auto out=app.build_snapshot(130);
  assert(out.steering==-1000 && is_wire_valid(out));
  assert((out.flags&(1u<<10))==0 && (out.flags&(1u<<11))!=0);
  assert(out.local_state==State::Disarmed && out.ffb_permille==0);
  sample(5,65535,630);
  assert(!app.qualification().steering_qualified && app.build_snapshot(630).steering==0);
  app.step(640,UsbRuntimeSnapshot{});
  assert(!app.enable_steering_display());
}

void test_fifo_navigation_and_loss() {
  StationApp app(1,2);
  const std::array<std::uint8_t,12> neutral{8,0,0,0,0,0,255,255,255,0,0,0};
  auto snap=make_native_g29_usb(1,1,neutral);
  snap.hid_batch_valid=true;
  snap.last_report_ms=100;
  auto event=[&](std::uint8_t first, std::uint8_t fourth, std::uint32_t ms) {
    rc::usb::Transport::HidEvent e{};
    e.epoch=1; e.timestamp_ms=ms; e.size=12;
    for (unsigned i=0;i<12;++i) e.data[i]=neutral[i];
    e.data[0]=first; e.data[3]=fourth;
    return e;
  };
  snap.hid_batch={event(8,0,100)};
  app.step(100,snap);
  // Press and release both arrive before the next station tick.
  snap.hid_batch={event(0x18,0,110),event(8,0,111)};
  app.step(112,snap);
  assert(app.page()==2);
  // PS bit 24 must not enter edit; rotary center bit 23 must.
  snap.hid_batch={event(8,0x10,120),event(8,0,121)};
  app.step(122,snap);
  assert(app.ui_mode()==0);
  snap.hid_batch={event(8,0x08,130),event(8,0,131)};
  app.step(132,snap);
  assert(app.ui_mode()==1);
  // Loss inhibits all inputs and cancels editing before any queued action.
  snap.hid_dropped=1;
  snap.hid_batch={event(0x18,0,140)};
  app.step(141,snap);
  assert(app.ui_mode()==0 && !app.qualification().report_fresh);
  assert(!app.qualification().usb_native_ready);
  const auto out=app.build_snapshot(141);
  assert(out.accel==0 && out.brake==0 && out.steering==0);
  assert(out.local_state==State::Disarmed && out.ffb_permille==0);
}

} // namespace

namespace rc::usb {
UsbRuntimeSnapshot UsbRuntimeService::snapshot() const { return {}; }
bool UsbRuntimeService::request_set_idle(unsigned) { return false; }
bool UsbRuntimeService::request_get_report() { return false; }
bool UsbRuntimeService::hid_pop_event(Transport::HidEvent&) { return false; }
bool UsbRuntimeService::hid_queue_empty() const { return true; }
std::size_t UsbRuntimeService::hid_queue_size() const { return 0; }
} // namespace rc::usb

static void test_station_persistence() {
  StationApp app(1,2);
  unsigned seq=0, wheel=32000, stops=1, state=0;
  auto send=[&](unsigned key,unsigned a=255,unsigned b=255,unsigned c=255,bool linked=true) {
    ++seq;
    auto usb=make_native_g29_usb(1,seq,{std::uint8_t(key),0,0,0,std::uint8_t(wheel),std::uint8_t(wheel>>8),
        std::uint8_t(a),std::uint8_t(b),std::uint8_t(c),128,128,16});
    usb.device.bcd_device=0x6401;
    usb.stop_sequence=stops; usb.ffb_state=state;
    const unsigned now=seq*25;
    if (linked) app.on_ui_status({seq,seq,0,1},1,2,now);
    app.step(now,usb);
    assert(is_wire_valid(app.build_snapshot(now)));
  };
  auto tap=[&](unsigned key) { send(key); send(8); };
  send(8); tap(2); tap(2);
  for (int i=0;i<5;++i) tap(4);
  assert(app.page()==3 && app.selection()==5);
  tap(0x18); tap(0); tap(0x18);
  assert(app.spring().gain==35);
  tap(2); tap(2); tap(0x18);
  assert(app.take_calibration_stop() && app.ui_mode()==0);
  send(8); assert(app.waiting_stop() && app.ui_mode()==0);
  ++stops; send(8); assert(app.ui_mode()==2);
  auto capture=[&](unsigned pos,unsigned a=255,unsigned b=255) {
    wheel=pos;
    for (int i=0;i<22;++i) send(8,a,b);
    send(0x18,a,b); send(8);
  };
  tap(0x18);
  assert(app.build_snapshot(seq*25).calibration_step==1);
  capture(32000); capture(100); capture(65400); capture(32000);
  assert(app.ui_mode()==3); tap(0x18);
  assert(app.spring().center==32000 && app.ui_mode()==3);
  app.saved(app.params().param_revision());
  assert(app.ui_mode()==0);
  tap(4); tap(0x18); assert(app.take_calibration_stop()); ++stops; send(8); capture(32000);
  capture(32000,255,10);
  assert(app.build_snapshot(seq*25).calibration_step==2);
  capture(32000,10); capture(32000,255,20); capture(32000); tap(0x18);
  assert(app.params().calibration().full[0]==10);
  const auto rev=app.params().param_revision();
  app.saved(rev-1); assert(app.params().is_dirty());
  app.saved(rev); assert(!app.params().is_dirty());
  tap(0x18); assert(app.take_calibration_stop()); ++stops; send(8); tap(0x18);
  seq+=100; send(8,255,255,255,false);
  assert(app.ui_mode()==0 && !app.params().is_dirty());
  send(8); tap(0x18); assert(app.take_calibration_stop());
  state=1; send(8); assert(app.waiting_stop() && app.ui_mode()==0);
  state=4; send(8);
  assert(!app.waiting_stop() && app.ui_mode()==0);
  assert(app.build_snapshot(seq*25).reason==Reason::Usb);
  tap(0x18); assert(!app.take_calibration_stop());
  state=3; send(8); assert(app.build_snapshot(seq*25).flags & (1u<<3));
  auto blob=app.params().record();
  StationApp reboot(3,4);
  assert(reboot.restore(blob) && reboot.spring().gain==35 && reboot.spring().center==32000);
  assert(reboot.params().calibration().full[1]==20 && !reboot.qualification().steering_qualified);
  for (unsigned i=0;i<blob.size();++i) {
    blob[i]^=1; assert(!reboot.restore(blob)); blob[i]^=1;
  }
  ParamStore store;
  assert(store.restore(blob));
  auto edit=[&](ParamId id,int steps) {
    assert(store.begin_edit(id) && store.adjust_candidate(steps) && store.commit_edit());
  };
  edit(ParamId::ProfileId,1);
  assert(store.get(ParamId::GainPct)==50);
  edit(ParamId::CenterPct,1); edit(ParamId::WheelRangeDeg,1);
  ParamStore copy; assert(copy.restore(store.record()));
  assert(copy.get(ParamId::CenterPct)==45 && copy.get(ParamId::WheelRangeDeg)==300);
  edit(ParamId::ProfileId,-1);
  assert(store.get(ParamId::GainPct)==35 && store.get(ParamId::CenterPct)==25);
}

int main() {
  test_station_persistence();
  test_steering_display();
  test_fifo_navigation_and_loss();
  test_safety_invariants();
  test_pedals_and_partial_validity();
  test_dpad_navigation_and_edit_limits();
  test_usb_disconnect_and_epoch_invalidation();
  test_uart_loss_and_cyd_timeout();
  test_auto_configure_mappings();
  test_partial_axes_validity();
  test_report_freshness_expiry();
  test_usb_epoch_change_resets_mappings();
  test_page2_page3_parameter_mapping();
  return 0;
}

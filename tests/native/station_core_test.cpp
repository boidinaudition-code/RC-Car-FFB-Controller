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

  // Sans confirmation du mapping pedales -> INPUT_AXES reste 0
  const Snapshot s_unconf = app.build_snapshot(200);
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
  app.step(210, make_native_g29_usb(1, 2, r));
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

} // namespace

int main() {
  test_safety_invariants();
  test_pedals_and_partial_validity();
  test_dpad_navigation_and_edit_limits();
  test_usb_disconnect_and_epoch_invalidation();
  test_uart_loss_and_cyd_timeout();
  return 0;
}

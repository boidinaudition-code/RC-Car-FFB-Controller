// Host-only replay of app_main(), including the real prototype scheduler.
#include "test_sdk.hpp"
#include "radio/prototype.hpp"
#include "prototype_ffb.hpp"
#include "usb_runtime.hpp"
#include "wire/notice_route.hpp"
#include <string_view>

namespace sim {
using namespace rc::contracts;
std::string_view scenario;
rc::wire::Codec codec;
struct Reply final : rc::radio::Backend {
  std::vector<std::uint8_t> bytes;
  std::uint64_t nonce{10};
  bool encrypted_peer_ready() const override { return true; }
  bool fresh_nonce(std::uint64_t& n) override { n=++nonce; return true; }
  bool try_send(Bytes b) override {
    assert(bytes.empty()); bytes.assign(b.data,b.data+b.size); return true;
  }
} reply;
rc::radio::Session car{rc::radio::Role::Car,reply};
unsigned tx{}, neutral{};
bool injected{}, stalled_ack{};
std::vector<unsigned> stops,disarms;
std::vector<Snapshot> snapshots;
std::optional<UartFrame> pending_ui;
unsigned ui_seq{},last_tx{};
bool flow() { return scenario=="flow"; }
}

extern "C" void app_main();
extern "C" void station_rtc_start() { sim::rtc_started=true; }
extern "C" void station_rtc_feed() { assert(sim::rtc_started); ++sim::rtc; }
std::int64_t esp_timer_get_time() { return std::int64_t(sim::ms)*1000; }
void esp_fill_random(void* p,size_t n) { std::memset(p,1,n); }
int xTaskDelayUntil(TickType_t* t,unsigned step) {
  assert(step==10); *t+=step; sim::ms=*t;
  if (sim::ms>(sim::flow()?7200u:1200u)) throw sim::Done{};
  return pdTRUE;
}
int uart_read_bytes(int,std::uint8_t* b,size_t n,int) {
  using namespace rc::contracts;
  if (sim::flow() && sim::ms==2110) sim::pending_ui=UartFrame{{UartType::Hello,0,9,0},{}};
  if (!sim::pending_ui) return 0;
  auto packet=sim::codec.encode_uart(*sim::pending_ui,Direction::CydToStation,{b,n});
  sim::pending_ui.reset(); assert(packet.value); return int(*packet.value);
}
int uart_write_bytes(int,const std::uint8_t* b,size_t n) {
  using namespace rc::contracts;
  assert(n && !b[n-1]);
  auto frame=sim::codec.decode_uart({b,n-1},Direction::StationToCyd);
  assert(frame.value);
  if (auto* s=std::get_if<Snapshot>(&frame.value->payload)) {
    sim::snapshots.push_back(*s);
    const auto& h=frame.value->header;
    sim::pending_ui=UartFrame{{UartType::UiStatus,h.station_boot,9,++sim::ui_seq},
                              UiStatus{h.seq,sim::ui_seq,0,1}};
  }
  return int(n);
}

namespace rc::usb {
bool UsbRuntimeService::start() { sim::usb=true; return true; }
UsbRuntimeSnapshot UsbRuntimeService::snapshot_and_drain() {
  const auto t=sim::ms;
  if (sim::flow() || t<1000) ++proto::usb_cycles;
  if (!sim::flow() || t<2110) return {};
  UsbRuntimeSnapshot u{};
  u.state=UsbHostState::NativeReady;
  u.usb_epoch=u.stop_epoch=u.stop_sequence=1;
  u.device={0x046d,0xc24f,0x6401,true,0x81,1,16,64};
  u.interface_claimed=u.last_report_valid=u.hid_batch_valid=true;
  u.last_report_ms=u.report_seq=t;
  auto report=[&](unsigned buttons,unsigned dpad=8) {
    Transport::HidEvent event{};
    event.size=12; event.epoch=u.usb_epoch; event.timestamp_ms=t;
    const auto word=(buttons<<4)|dpad;
    for (unsigned i=0;i<4;i++) event.data[i]=std::uint8_t(word>>(8*i));
    event.data[5]=240; event.data[6]=0; event.data[7]=100; event.data[8]=255;
    u.hid_batch.push_back(event);
    u.last_report_bytes.assign(event.data.begin(),event.data.begin()+12);
  };
  // System page; try wheel, pedal and IMU calibration. Try Options + R3.
  if (t==2150) report(0,6);
  else if (t==2220 || t==2260) report(0,4);
  else if (t==2200 || t==2240 || t==2280) report(1);
  else if (t>=2400 && t<=3600) report((1u<<9)|(1u<<10));
  else if (t==4150) { report((1u<<24)|(1u<<8)); report(0); } // PS + Share in one batch
  else if (t>=4250 && t<=5150) report(1u<<8); // held across reconnection
  else report(0);
  return u;
}
UsbRuntimeSnapshot UsbRuntimeService::snapshot() const { assert(false); return {}; }
bool UsbRuntimeService::hid_queue_empty() const { assert(false); return true; }
size_t UsbRuntimeService::hid_queue_size() const { assert(false); return 0; }
bool UsbRuntimeService::request_set_idle(unsigned) { assert(false); return false; }
bool UsbRuntimeService::request_get_report() { assert(false); return false; }
bool UsbRuntimeService::request_ffb_bench(int,BenchSpring) { assert(false); return false; }
}

// Only the SDK-facing backend is replaced. This seam also lets us challenge
// the real station Session directly, bypassing normal UI and Control guards.
namespace rc::radio {
EspNowBackend* start_prototype(Role role) {
  assert(role==Role::Station);
  if (sim::scenario.empty()) return nullptr;
  Telemetry t{}; t.state=State::Failsafe; t.fault_mask=unsigned(Fault::ConfigInvalid);
  sim::car.set_local_telemetry(t); sim::car.set_outputs_safe(true);
  return EspNowBackend::start_local({});
}
EspNowBackend* EspNowBackend::start_local(const LocalPairing&) {
  static EspNowBackend link(Mac{}); link.ready_=true; return &link;
}
bool EspNowBackend::encrypted_peer_ready() const { return ready_.load(); }
bool EspNowBackend::fresh_nonce(std::uint64_t& n) { n=sim::ms; return true; }
bool EspNowBackend::try_send(Bytes bytes) {
  ++sim::tx;
  auto frame=sim::codec.decode_radio(bytes,Direction::StationToCar);
  assert(frame.value);
  if (sim::flow()) {
    const auto type=frame.value->header.type;
    if (type==RadioType::Command) {
      const auto c=std::get<Command>(frame.value->payload);
      assert(!c.steering && !c.accelerator && !c.brake);
      if (c.flags==kCommandStop) sim::stops.push_back(sim::ms);
      else if (c.flags==kCommandDisarm) sim::disarms.push_back(sim::ms);
      else {
        assert(!c.flags);
        if (sim::last_tx && sim::ms<4150) assert(sim::ms-sim::last_tx==20);
        sim::last_tx=sim::ms;
      }
    } else assert(type==RadioType::Hello || type==RadioType::Confirm);
  }
  sim::car.receive(bytes,sim::ms);
  if (auto c=sim::car.take_command()) {
    if (!c->flags && !c->steering && !c->accelerator && !c->brake) ++sim::neutral;
    assert(sim::car.send_telemetry(sim::ms));
  }
  return true;
}
unsigned EspNowBackend::poll(Session& station,unsigned now) {
  station.tick(now);
  if (!sim::reply.bytes.empty()) {
    std::vector<std::uint8_t> b; b.swap(sim::reply.bytes);
    if (now<6200) station.receive({b.data(),b.size()},now);
    else {
      // Keep advancing telemetry sequence numbers but freeze the ACK, then
      // drop any further OFFER. New RX alone must not keep RCCHK1 bit 1 set.
      auto reply=sim::codec.decode_radio({b.data(),b.size()},Direction::CarToStation);
      assert(reply.value);
      if (reply.value->header.type==RadioType::Telemetry) {
        static const auto ack=reply.value->header.ack_seq;
        reply.value->header.ack_seq=ack;
        auto n=sim::codec.encode_radio(*reply.value,Direction::CarToStation,{b.data(),b.size()});
        assert(n.value);
        station.receive({b.data(),*n.value},now);
        const auto obs=station.observation(now);
        sim::stalled_ack|=obs.link_health.last_valid_ms==now && obs.ack_health.last_progress_ms<now;
      }
    }
  }
  if (!sim::flow() && now==230) {
    const auto kind=sim::scenario;
    assert(station.observation(now).session.valid && sim::neutral>1);
    const auto before=sim::tx;
    if (kind=="service") {
      assert(!station.send_service(ImuCalRequest{1,1,ImuAction::Begin,1},now));
    } else if (kind=="axes") {
      assert(!station.send_command({0,0,1,0},now));
    } else {
      Command c{}; c.flags=kind=="arm"?kCommandArm:kCommandRun;
      assert(!station.send_command(c,now));
      // Session must reject these before even calling the backend.
      assert(station.observation(now).session.valid);
    }
    assert(before==sim::tx); sim::injected=true; throw sim::Done{};
  }
  return now;
}
}

int main(int argc,char** argv) {
  if (argc>1) sim::scenario=argv[1];
  try { app_main(); assert(false); } catch (const sim::Done&) {}
  assert(sim::usb && sim::wdt_started && sim::rtc_started);
#ifdef RC_D1_RADIO_BENCH
  assert(!sim::nvs_calls && !sim::stores);
  assert(sim::banner);
#else
  assert(sim::nvs_calls==3 && sim::stores==1 && !sim::banner);
#endif
  if (sim::scenario.empty()) {
    assert(sim::watchdog==90 && sim::rtc==90);
    assert(sim::reports==1 && sim::masks==std::vector<unsigned>{0});
    assert(!sim::tx);
  } else if (sim::flow()) {
    using namespace rc::contracts;
    assert(sim::stops==std::vector<unsigned>{4150});
    assert(sim::disarms==std::vector<unsigned>{4250});
    assert(sim::neutral>200 && sim::reports==1 && sim::masks.size()==7);
    assert(sim::masks[1]==1); // real ACK, no USB or CYD
    assert(sim::masks[3]==7 && sim::masks[5]==7); // active after a held Share
    assert(sim::stalled_ack && sim::masks[6]==6); // ACK expired, UI and USB still good
    assert(sim::snapshots.size()>90 && sim::snapshots.back().car_state==State::Unknown);
    bool system=false,linked=false;
    for (const auto& s:sim::snapshots) {
      system|=s.page==5;
      assert(s.local_state==State::Failsafe && (s.local_fault&unsigned(Fault::ConfigInvalid)));
      assert((s.flags&1024) && (s.flags&2048) && !(s.flags&(4|8|16|64|256|512|4096)));
      assert(!s.ui_mode && !s.subpage && !s.ffb_cap_permille && !s.ffb_permille && !s.ffb_preference);
      assert((s.flags&1) && !s.steering && s.accel==1000 && s.brake && (s.validity&2));
      assert(!(s.validity&~(1u|2u|64u|128u)) && !s.car_accel_cap_pct);
      assert(s.rssi==-128 && s.battery_mv==0xffff && s.imu_age_ms==0xffff);
      assert(s.steering_pwm_us==0xffff && s.esc_pwm_us==0xffff);
      assert(rc::wire::radio_link_ok(s)==bool(s.flags&2));
      if (s.flags&2) {
        assert(s.car_state==State::Failsafe && s.car_fault==unsigned(Fault::ConfigInvalid));
        assert((s.validity&65)==65 && s.telemetry_age_ms<150); linked=true;
      } else assert(s.car_state==State::Unknown && !s.car_fault && !(s.validity&65));
    }
    assert(system && linked);
  } else assert(sim::injected);
}

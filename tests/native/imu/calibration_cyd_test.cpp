#include "imu/calibration.hpp"
#include <cstdlib>
#include <iostream>
#include <limits>

namespace {
using namespace rc::imu;
namespace c = rc::contracts;
using Phase = c::ImuPhase;
using Reason = c::ImuReason;
#define CHECK(x) do { if (!(x)) { std::cerr << __LINE__ << ": " << #x << '\n'; std::exit(1); } } while (false)

// Synthetic independent fixture: vehicle X=-raw Y, Y=raw Z, Z=-raw X.
constexpr Transform mounting{0,-1,0,0,0,1,-1,0,0};
constexpr Transform reflection{0,-1,0,0,0,1,1,0,0};
constexpr c::Fingerprint fingerprint{0x9a,0x42,0x11};
constexpr double g = 9.80665;
constexpr Vec still{0.001,-0.002,0.003};
constexpr std::array<Vec,6> faces{{
    {-g+0.1,-0.08,0.04},{g+0.1,-0.08,0.04},
    {0.1,-g-0.08,0.04},{0.1,g-0.08,0.04},
    {0.1,-0.08,g+0.04},{0.1,-0.08,-g+0.04},
}};
static Calibration cal;
std::uint64_t time_us;
std::uint32_t seq;

RawSample sample(Vec a = faces[0], Vec w = still) {
  return {a,w,time_us,seq,true,true,true};
}
MeasurementStatus block(Vec a, Vec w = still, unsigned n = 625) {
  for (unsigned i=0; i<n; ++i) {
    cal.feed(sample(a,w),time_us);
    time_us += 4808;
    ++seq;
  }
  return cal.status();
}
void start() {
  time_us=100000; seq=0;
  CHECK(cal.start(mounting,fingerprint,true));
}
void expect(Phase phase, unsigned step, Reason reason, unsigned pct, unsigned mask) {
  const auto s=cal.status();
  CHECK(s.phase==phase); CHECK(s.step==step); CHECK(s.reason==reason);
  CHECK(s.progress_pct==pct); CHECK(s.accepted_faces==mask);
}
void capture_faces(unsigned count) {
  for (unsigned i=0; i<count; ++i) {
    CHECK(cal.capture(i+2,time_us));
    CHECK(!cal.capture(i+2,time_us));
    block(faces[i]);
    expect(Phase::Wait,i+3,Reason::None,0,(1u<<(i+1))-1);
  }
}
void record_only_after_final_stillness() {
  start(); capture_faces(6);
  CHECK(cal.capture(8,time_us)); block(faces[0]);
  expect(Phase::Capturing,8,Reason::None,50,63); CHECK(!cal.candidate());
  block(faces[0]); expect(Phase::Wait,9,Reason::None,0,63);
  CHECK(cal.capture(9,time_us)); block(faces[0],still,624);
  expect(Phase::Capturing,9,Reason::None,49,63);
  block(faces[0],still,1); expect(Phase::Capturing,9,Reason::None,50,63);
  block(faces[0],still,25); expect(Phase::Capturing,9,Reason::None,50,63);
  // +45 deg/s manual left yaw, in raw frame. Deliberately non-static accel.
  block({0.1,2.0,0.04},{0.001-45*kPi/180,-0.002,0.003},208);
  expect(Phase::Capturing,9,Reason::None,50,63);
  block(faces[0],still,624); CHECK(!cal.candidate());
  expect(Phase::Capturing,9,Reason::None,99,63);
  block(faces[0],still,1); expect(Phase::Review,10,Reason::None,100,63);
  const auto record=cal.candidate();
  constexpr std::array<std::int32_t,3> ba{100000,-80000,40000}, bw{1000,-2000,3000};
  CHECK(record && record->hardware.bytes==fingerprint.bytes && record->transform==mounting);
  CHECK(record->accel_bias_um_s2==ba && record->gyro_bias_urad_s==bw);
  cal.tick(time_us,false); CHECK(!cal.candidate());
}
void reject_invalid_or_incomplete_capture() {
  start(); capture_faces(1);
  CHECK(!cal.capture(4,time_us)); CHECK(!cal.candidate());
  const auto verify = [](RawSample s, std::uint64_t now) {
    CHECK(cal.capture(3,time_us)); cal.feed(s,now);
    expect(Phase::Retry,3,Reason::Sensor,0,1); CHECK(!cal.candidate());
  };
  auto s=sample(faces[1]); --s.acquired_us; verify(s,time_us); // fresh, but before Enter
  s=sample(faces[1]); ++s.acquired_us; verify(s,time_us); // future
  s=sample(faces[1]); s.acquired_us-=15000; verify(s,time_us); // stale at equality
  s=sample(faces[1]); s.gyro[1]=std::numeric_limits<double>::quiet_NaN(); verify(s,time_us);
  s=sample(faces[1]); s.accel[0]=16*g; verify(s,time_us);
  s=sample(faces[1]); s.consecutive=false; verify(s,time_us);
  CHECK(cal.capture(3,time_us)); block(faces[1],still,624); CHECK(!cal.candidate());
  cal.tick(time_us-4808+15000,true); expect(Phase::Retry,3,Reason::Sensor,0,1);
  time_us+=15000;
  block(faces[1]); expect(Phase::Retry,3,Reason::Sensor,0,1); // no implicit retry
  CHECK(cal.capture(3,time_us)); block(faces[1]); expect(Phase::Wait,4,Reason::None,0,3);
}
void reject_bad_mounting_or_face_review() {
  CHECK(!cal.start(reflection,fingerprint,true));
  CHECK(!cal.start({0,-1,0,0,0,0,-1,0,0},fingerprint,true));
  CHECK(!cal.candidate());
  start(); capture_faces(5);
  CHECK(cal.capture(7,time_us)); block(faces[4]);
  expect(Phase::Retry,7,Reason::WrongFace,0,31);
  CHECK(cal.capture(7,time_us));
  auto skewed=faces[5]; skewed[0]+=0.6; // Still in the cone, excessive corrected transverse residual.
  block(skewed); expect(Phase::Error,7,Reason::Orientation,0,31);
  CHECK(!cal.candidate()); CHECK(!cal.capture(7,time_us));
}
}

int main() {
  reject_invalid_or_incomplete_capture();
  reject_bad_mounting_or_face_review();
  record_only_after_final_stillness();
  std::cout << "CYD calibration: synthetic record, freshness, orientation rejection and manual yaw guidance PASS\n";
}

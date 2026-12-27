#include "drive_lease.hpp"

#include <cassert>
#include <climits>
#include <cstdio>

namespace {
using rc::usb::DriveLease;
using rc::usb::DriveMode;
using Result = DriveLease::Result;
constexpr std::string_view token = "0123456789abcdef0123456789abcdef";
constexpr std::string_view prepare = "drive prepare check";
constexpr std::string_view released = "drive checked 0123456789abcdef0123456789abcdef";
constexpr std::string_view confirm = "drive confirm 0123456789abcdef0123456789abcdef";
constexpr std::string_view hold1 = "drive hold 0123456789abcdef0123456789abcdef 1";

void cleared(const DriveLease& lease) {
  assert(lease.idle() && !lease.active() && !lease.expired(UINT_MAX));
  assert(lease.mode == DriveMode::None && lease.first == 0 && lease.last == 0);
}

void start(DriveLease& lease, unsigned now, std::string_view command = prepare) {
  assert(lease.line(command, now, token) == Result::Prepared);
  assert(!lease.idle() && !lease.active());
  assert(lease.line(confirm, now, {}) == Result::Confirmed);
  assert(!lease.idle() && !lease.active());
  assert(lease.line(hold1, now, {}) == Result::First);
  assert(lease.active() && lease.first == now && lease.last == now);
}

Result hold(DriveLease& lease, unsigned now, unsigned seq) {
  char text[64]{};
  const int count = std::snprintf(text, sizeof(text), "drive hold %.*s %u",
                                  int(token.size()), token.data(), seq);
  assert(count > 0 && unsigned(count) < sizeof(text));
  return lease.line(text, now, {});
}
} // namespace

int main() {
  DriveLease lease;
  cleared(lease);
  assert(lease.line("STOP", 0, {}) == Result::Stopped);
  for (auto invalid : {"", "0", "0123456789abcdef0123456789abcde",
                       "0123456789abcdef0123456789abcdef0", "0123456789abcdef0123456789abcdeF",
                       "0123456789abcdef0123456789abcdeg", "00000000000000000000000000000000"}) {
    assert(lease.line(prepare, 0, invalid) == Result::Refused);
    cleared(lease);
  }
  for (auto invalid : {"drive prepare", "drive prepare check ", "drive prepare unknown",
                       "drive prepare spring 0", "drive prepare check 3", "drive prepare positive 7", "drive confirm", "stop", "STOP "}) {
    assert(lease.line(invalid, 0, token) == Result::Refused);
    cleared(lease);
  }
  start(lease, 0, "drive prepare offset 4");
  assert(lease.cap==4 && lease.mode==DriveMode::SpringOffset);
  lease.cancel();
  // La tâche console réutilise le tampon du jeton dès la ligne suivante.
  char temporary[] = "0123456789abcdef0123456789abcdef";
  assert(lease.line(prepare, 0, temporary) == Result::Prepared);
  temporary[0] = 'a';
  assert(lease.line(confirm, 1, {}) == Result::Confirmed);
  assert(lease.line("STOP", 2, {}) == Result::Stopped);
  cleared(lease);
  for (auto invalid : {prepare, hold1, std::string_view("drive confirm 0123456789abcdef0123456789abcdee")}) {
    assert(lease.line(prepare, 0, token) == Result::Prepared);
    assert(lease.line(invalid, 1, token) == Result::Refused);
    cleared(lease);
  }
  for (auto invalid : {"drive hold 0123456789abcdef0123456789abcdef",
                       "drive hold 0123456789abcdef0123456789abcdef ",
                       "drive hold 0123456789abcdef0123456789abcdef 0",
                       "drive hold 0123456789abcdef0123456789abcdef 01",
                       "drive hold 0123456789abcdef0123456789abcdef +1",
                       "drive hold 0123456789abcdef0123456789abcdef 1 ",
                       "drive hold 0123456789abcdef0123456789abcdef 2",
                       "drive hold 0123456789abcdef0123456789abcdef 4294967297",
                       "drive hold 0123456789abcdef0123456789abcdef 9999999999999999999999",
                       "drive hold 0123456789abcdef0123456789abcdee 1"}) {
    assert(lease.line(prepare, 0, token) == Result::Prepared);
    assert(lease.line(confirm, 0, {}) == Result::Confirmed);
    assert(lease.line(invalid, 0, {}) == Result::Refused);
    cleared(lease);
  }
  for (auto invalid : {prepare, confirm, hold1, std::string_view("sv_status"),
                       std::string_view("drive hold 0123456789abcdef0123456789abcdef 3"),
                       std::string_view("drive hold 0123456789abcdef0123456789abcdef 2\0x", 47)}) {
    start(lease, 0);
    assert(lease.line(invalid, 1, token) == Result::Refused);
    cleared(lease);
  }

  const struct { const char* text; DriveMode mode; } modes[] = {
    {"drive prepare check", DriveMode::Check}, {"drive prepare spring", DriveMode::Spring},
    {"drive prepare positive", DriveMode::Positive}, {"drive prepare negative", DriveMode::Negative}};
  for (const auto& test : modes) {
    const unsigned begin = UINT_MAX - 450u;
    start(lease, begin, test.text);
    assert(lease.mode == test.mode);
    for (unsigned i = 1; i <= 10; ++i) {
      assert(hold(lease, begin + 100u*i, i + 1) == Result::Held);
      assert(lease.last == begin + 100u*i && lease.first == begin);
    }
    const auto expected = test.mode == DriveMode::Check ? Result::Checked : Result::Stopped;
    assert(lease.sequence()==11);
    assert(lease.line(test.mode==DriveMode::Check?released:"STOP", begin+1000u,{})==expected);
    cleared(lease);
  }
  start(lease, 0);
  for (unsigned i = 1; i <= 5; ++i) assert(hold(lease, 199u*i, i+1) == Result::Held);
  assert(lease.line("STOP", 1000, {}) == Result::Stopped);
  start(lease, 0);
  lease.cancel();
  cleared(lease);

  for (auto line : {"STOP","drive checked 1123456789abcdef0123456789abcdef"}) {
    start(lease, 0);
    for (unsigned i=1;i<=12;++i) assert(hold(lease,100u*i,i+1)==Result::Held);
    assert(lease.line(line,1201,{})!=Result::Checked);
    cleared(lease);
  }
  start(lease, 0);
  assert(lease.line(released,100,{})==Result::Refused);
  for (unsigned base : {0u, UINT_MAX-123u}) {
    assert(lease.line(prepare, base, token) == Result::Prepared);
    assert(!lease.expired(base+9999) && lease.expired(base+10000));
    assert(lease.line(prepare, base+10000, token) == Result::Expired);
    cleared(lease);
    assert(lease.line(prepare, base, token) == Result::Prepared);
    assert(lease.line(confirm, base+9998, {}) == Result::Confirmed);
    assert(lease.line(hold1, base+9999, {}) == Result::First);
    assert(hold(lease, base+10000, 2) == Result::Expired);
    cleared(lease);
    assert(lease.line(prepare, base, token) == Result::Prepared);
    assert(lease.line(confirm, base, {}) == Result::Confirmed);
    assert(!lease.expired(base+249) && lease.expired(base+250));
    assert(lease.line(hold1, base+250, {}) == Result::Expired);
    cleared(lease);
    assert(lease.line(prepare, base, token) == Result::Prepared);
    assert(lease.line(confirm, base, {}) == Result::Confirmed);
    assert(lease.line(hold1, base+249, {}) == Result::First);
    assert(hold(lease, base+498, 2) == Result::Held);
    assert(hold(lease, base+748, 3) == Result::Expired);
    cleared(lease);
    start(lease, base);
    for (unsigned i=1; i<=20; ++i) assert(hold(lease, base+249*i, i+1) == Result::Held);
    assert(!lease.expired(base+4999) && lease.expired(base+5000));
    assert(lease.line("STOP", base+5000, {}) == Result::Expired);
    cleared(lease);
  }
}

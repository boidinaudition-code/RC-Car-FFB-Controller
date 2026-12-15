#pragma once
#include "wire/observation.hpp"

namespace rc::wire {
using contracts::ImuNotice;
// One instance per established C/S/V tuple. Destroy on session loss/reboot.
struct NoticeSession { std::uint64_t station,vehicle,cyd; };
class NoticeRelay {
 public:
  explicit NoticeRelay(NoticeSession s):s_(s) {}
  std::optional<RadioObservation> request(const UartObservation& f) {
    const auto* p=std::get_if<contracts::ObservationProbe>(&f.payload);
    if(!p || f.header.station_boot!=s_.station || f.header.cyd_epoch!=s_.cyd || p->token<=last_) return {};
    pending_=true; last_=p->token;
    return RadioObservation{{kRadioProbe,s_.station,0,last_},contracts::RadioProbe{*p,s_.cyd}};
  }
  std::optional<UartObservation> relay(const RadioObservation& f,std::uint32_t snapshot_seq,std::uint32_t uart_seq) {
    const auto* p=std::get_if<contracts::CarNotice>(&f.payload);
    if(!pending_ || !p || p->token!=last_ || p->cyd_epoch!=s_.cyd || p->generation<=generation_ ||
       f.header.station_nonce!=s_.station || f.header.car_epoch!=s_.vehicle) return {};
    pending_=false; generation_=p->generation;
    return UartObservation{{kScreenNotice,s_.station,s_.cyd,uart_seq},contracts::ScreenNotice{2,last_,s_.vehicle,generation_,snapshot_seq,p->notice}};
  }
 private:
  NoticeSession s_; std::uint32_t last_{},generation_{}; bool pending_{};
};
struct DatedNotice { ImuNotice notice; std::uint64_t deadline_us; };
inline bool known_link_loss(const contracts::Snapshot& s) {
  using F=contracts::Fault;
  constexpr auto veto=unsigned(F::CommandTimeout)|unsigned(F::TelemetryTimeout)|unsigned(F::AckTimeout)|
    unsigned(F::SessionLost)|unsigned(F::ProtocolMismatch);
  return s.reason==contracts::Reason::Link || s.reason==contracts::Reason::Session || ((s.local_fault|s.car_fault)&veto);
}
inline bool radio_link_ok(const contracts::Snapshot& s) {
  return (s.flags & 2u) && !known_link_loss(s);
}
class NoticeWindow {
 public:
  explicit NoticeWindow(NoticeSession s):s_(s) {}
  std::optional<UartObservation> begin(std::uint64_t now,std::uint32_t seq) {
    cancel();
    if(!s_.station || !s_.vehicle || !s_.cyd || token_==UINT32_MAX || now>UINT64_MAX-150000) return {};
    pending_=true; start_=now;
    return UartObservation{{kScreenProbe,s_.station,s_.cyd,seq},contracts::ObservationProbe{1,++token_}};
  }
  void cancel() { pending_=false; result_.reset(); }
  bool accept(const UartObservation& f,std::uint64_t now) {
    const auto* p=std::get_if<contracts::ScreenNotice>(&f.payload);
    if(!pending_ || !fresh(now) || !p || p->vehicle_boot!=s_.vehicle || p->token!=token_ ||
       p->generation<=generation_ || f.header.station_boot!=s_.station || f.header.cyd_epoch!=s_.cyd) return false;
    pending_=false; generation_=p->generation; result_=*p; return true;
  }
  std::optional<DatedNotice> view(const contracts::UartFrame& frame,std::uint64_t now) {
    const auto* s=std::get_if<contracts::Snapshot>(&frame.payload);

    if(!fresh(now) || !s || frame.header.type!=contracts::UartType::Snapshot || frame.header.station_boot!=s_.station ||
       frame.header.cyd_epoch!=s_.cyd || !radio_link_ok(*s) || !(s->validity&1) ||
       (s->page==5 && s->subpage==5) || s->operating_mode!=contracts::OperatingMode::Normal ||
       (result_ && frame.header.seq!=result_->snapshot_seq)) cancel();
    if(!result_) return {};
    return DatedNotice{result_->notice,start_+150000};
  }
 private:
  bool fresh(std::uint64_t now) const { return now>=start_ && now-start_<150000; }
  NoticeSession s_; std::uint32_t token_{},generation_{}; std::uint64_t start_{};
  bool pending_{}; std::optional<contracts::ScreenNotice> result_;
};
}

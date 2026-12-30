#include "radio/session.hpp"
namespace rc::radio {
RadioFrame Session::frame(RadioType type, std::uint32_t seq) const {
  RadioFrame f; f.header={type,nonce_,epoch_,seq,0,false}; return f;
}
bool Session::send(RadioFrame f, std::uint32_t now) {
  const bool sequenced=f.header.type!=RadioType::Hello && f.header.type!=RadioType::Offer;
  if(sequenced && tx_distance_>=0x100000000ull) { reject(Reject::Sequence); invalidate(); return false; }
  std::array<std::uint8_t,kMaxDecodedBytes> bytes{};
  const auto dir=role_==Role::Station ? Direction::StationToCar : Direction::CarToStation;
  auto encoded=codec_.encode_radio(f,dir,{bytes.data(),bytes.size()});
  if(!encoded.value) { reject(encoded.error); return false; }
  if(!backend_.encrypted_peer_ready() || !backend_.try_send({bytes.data(),*encoded.value})) {
    reject(Reject::Uncertain); invalidate(); return false;
  }
  tx_seq_=f.header.seq;
  if(sequenced) ++tx_distance_;
  if(f.header.type==RadioType::Confirm || f.header.type==RadioType::Command || f.header.type==RadioType::Telemetry) {
    Tx t{true,tx_seq_,now,f.header.type,{},obs_.arm_request};
    if(auto c=std::get_if<Command>(&f.payload)) t.command=*c;
    history_[history_next_]=t; history_next_=(history_next_+1)%history_.size();
  }
  return true;
}
void Session::invalidate() {
  if(phase_==Phase::Active || phase_==Phase::Confirm) stop_=true;
  phase_=Phase::Idle; obs_={}; nonce_=epoch_=0; tx_seq_=rx_seq_=0; hello_sent_=false;
  history_={}; history_next_=0; ack_seen_=false; ack_seq_=0; rtt_.reset(); command_.reset();
  service_.reset(); driving_rx_seq_=0; arm_used_=arm_confirmed_=false;
  service_latched_=false; rx_distance_=tx_distance_=0;
}
bool Session::begin(std::uint32_t now) {
  invalidate();
  if(role_!=Role::Station || !backend_.encrypted_peer_ready()) return false;
  std::uint64_t n{};
  if(!backend_.fresh_nonce(n) || !n || n==previous_nonce_) return false;
  previous_nonce_=nonce_=n; phase_=Phase::Hello; phase_ms_=now; return true;
}
void Session::tick(std::uint32_t now) {
  if(phase_==Phase::Idle) return;
  if(!backend_.encrypted_peer_ready()) { invalidate(); return; }
  if(phase_!=Phase::Active && elapsed_ms(now,phase_ms_)>=kHandshakeTimeoutMs) {
    invalidate(); return;
  }
  if(phase_==Phase::Active) {
    if(obs_.arm_request.valid && !arm_confirmed_ && elapsed_ms(now,obs_.arm_request.sent_ms)>=kTelemetryTimeoutMs) {
      reject(Reject::Age); invalidate(); return;
    }
    const auto& health=role_==Role::Car ? obs_.command_health : obs_.link_health;
    const auto limit=role_==Role::Car ? kCommandTimeoutMs : kTelemetryTimeoutMs;
    if(elapsed_ms(now,health.valid ? health.last_valid_ms : phase_ms_)>=limit ||
       (role_==Role::Station && elapsed_ms(now,obs_.ack_health.valid ? obs_.ack_health.last_progress_ms : phase_ms_)>=kTelemetryTimeoutMs)) {
      reject(Reject::Age); invalidate(); return;
    }
  }
  if(phase_==Phase::Hello && (!hello_sent_ || elapsed_ms(now,hello_ms_)>=kHelloPeriodMs)) {
    if(send(frame(RadioType::Hello,0),now)) { hello_sent_=true; hello_ms_=now; }
  }
}
const Session::Tx* Session::find_ack(const RadioHeader& h, std::uint32_t now) const {
  if(!h.ack_valid || (ack_seen_ && h.ack_seq!=ack_seq_ && !sequence_newer(h.ack_seq,ack_seq_))) return nullptr;
  for(const auto& t:history_) {
    if(t.valid && t.seq==h.ack_seq && elapsed_ms(now,t.sent_ms)<(role_==Role::Car ? kCommandTimeoutMs : kTelemetryTimeoutMs)) return &t;
  }
  return nullptr;
}
void Session::accept_ack(const RadioHeader& h, const Tx& t, std::uint32_t now) {
  const bool progress=!ack_seen_ || sequence_newer(h.ack_seq,ack_seq_);
  obs_.ack_health.valid=true; obs_.ack_health.last_valid_ms=now;
  if(progress) {
    obs_.ack_health.progressing=true; obs_.ack_health.last_progress_ms=now;
    ack_seen_=true; ack_seq_=h.ack_seq; rtt_=elapsed_ms(now,t.sent_ms);
  }
}
void Session::receive(Bytes bytes, std::uint32_t now) { receive_at(bytes,now,now); }
void Session::receive_at(Bytes bytes, std::uint32_t received, std::uint32_t now, std::int8_t rssi) {
  receive_impl(bytes,received,now,rssi);
  if(capture_active(now)) {
    if(capture_write_-capture_read_<capture_.size()) capture_[capture_write_++%capture_.size()]=status(now);
    else ++capture_dropped_;
  }
}
void Session::receive_impl(Bytes bytes, std::uint32_t received, std::uint32_t now, std::int8_t rssi) {
  tick(now); // Expiration inclusive AVANT les données au même instant.
  if(elapsed_ms(now,received)>=(role_==Role::Car ? kCommandTimeoutMs : kTelemetryTimeoutMs)) {
    reject(Reject::Age); return;
  }
  if(!backend_.encrypted_peer_ready()) { reject(Reject::Identity); return; }
  auto decoded=codec_.decode_radio(bytes,role_==Role::Station ? Direction::CarToStation : Direction::StationToCar);
  if(!decoded.value) { reject(decoded.error); return; }
  const auto& f=*decoded.value; const auto& h=f.header;
  if(role_==Role::Car && h.type==RadioType::Hello) {
    if(phase_==Phase::Offer && nonce_==h.station_nonce) { send(frame(RadioType::Offer,0),now); return; }
    if(phase_!=Phase::Idle || !outputs_safe_ || (local_.state!=State::Disarmed && local_.state!=State::Failsafe)) { reject(Reject::Busy); return; }
    std::uint64_t n{};
    if(!backend_.fresh_nonce(n) || !n || n==previous_nonce_) { reject(Reject::Identity); return; }
    nonce_=h.station_nonce; previous_nonce_=epoch_=n; phase_=Phase::Offer; phase_ms_=now;
    accepted_=rejected_=0; last_reject_=Reject::None;
    send(frame(RadioType::Offer,0),now); return;
  }
  if(role_==Role::Station && phase_==Phase::Hello && h.type==RadioType::Offer && h.station_nonce==nonce_) {
    epoch_=h.car_epoch; phase_=Phase::Confirm;
    accepted_=rejected_=0; last_reject_=Reject::None;
    send(frame(RadioType::Confirm,1),now); return;
  }
  if(!nonce_ || !epoch_ || h.station_nonce!=nonce_ || h.car_epoch!=epoch_) { reject(Reject::Tuple); return; }
  if(role_==Role::Car && phase_==Phase::Offer && h.type==RadioType::Confirm) {
    if(!outputs_safe_ || (local_.state!=State::Disarmed && local_.state!=State::Failsafe)) { invalidate(); return; }
    phase_=Phase::Active; phase_ms_=now; driving_rx_seq_=rx_seq_=1; ++session_id_;
    obs_.session={true,nonce_,epoch_};
    auto t=frame(RadioType::Telemetry,1); t.header.ack_valid=true; t.header.ack_seq=1; t.payload=local_;
    send(t,now); return;
  }
  const bool establishing=role_==Role::Station && phase_==Phase::Confirm && h.type==RadioType::Telemetry;
  if((!establishing && phase_!=Phase::Active) || h.type==RadioType::Hello || h.type==RadioType::Offer || h.type==RadioType::Confirm) { reject(Reject::Tuple); return; }
  if((establishing && h.seq!=1) || (!establishing && !sequence_newer(h.seq,rx_seq_))) { reject(Reject::Sequence); return; }
  const auto distance=establishing ? 0u : static_cast<std::uint32_t>(h.seq-rx_seq_);
  if(rx_distance_+distance>=0x100000000ull) { reject(Reject::Sequence); invalidate(); return; }
  const auto* c=std::get_if<Command>(&f.payload);
  if(c && (c->flags & (kCommandStop|kCommandDisarm))) {
    const bool stop=(c->flags & kCommandStop)!=0;
    const bool prior_stop=stop_;
    received_stop_|=stop;
    invalidate(); stop_=prior_stop || stop; if(!stop) disarm_=true;
    ++accepted_; return;
  }
  if(h.type==RadioType::ImuCalReq || h.type==RadioType::ImuCalStatus) {
    if(establishing) { reject(Reject::Tuple); return; }
    rx_distance_+=distance; rx_seq_=h.seq; service_=ServiceEnvelope{f,received}; ++accepted_; return;
  }
  const auto* ack=find_ack(h,now);
  if(!ack || elapsed_ms(received,ack->sent_ms)>=(role_==Role::Car ? kCommandTimeoutMs : kTelemetryTimeoutMs)) { reject(Reject::Ack); return; }
  if(c && (c->flags & (kCommandArm|kCommandRun)) && (inhibited_ || service_latched_)) {
    reject(Reject::Busy); invalidate(); return;
  }
  if(c && (c->flags & kCommandArm)) {
    if(arm_used_) { reject(Reject::Busy); invalidate(); return; }
    arm_used_=true;
  }
  if(establishing) { phase_=Phase::Active; phase_ms_=now; ++session_id_; obs_.session={true,nonce_,epoch_}; }
  rx_distance_+=distance;
  driving_rx_seq_=rx_seq_=h.seq; ++accepted_; accept_ack(h,*ack,received);
  if(c) { command_=*c; obs_.command_rssi=rssi<=0?rssi:-128; obs_.command_health={true,true,received,received}; }
  if(auto t=std::get_if<Telemetry>(&f.payload)) {
    obs_.link_health={true,true,received,received}; obs_.remote_state_valid=true;
    obs_.remote_state=t->state; obs_.remote_fault=t->fault_mask;
    obs_.telemetry=*t;
    if(ack->type==RadioType::Command) obs_.command_ack_sent_ms=ack->sent_ms;
    obs_.arm_confirmation={};
    const auto& a=obs_.arm_request;
    if(a.valid && elapsed_ms(now,a.sent_ms)<kTelemetryTimeoutMs && t->state==State::Armed) {
      ArmAckKind kind=ArmAckKind::None;
      if(ack->type==RadioType::Command && ack->seq==a.arm_seq && (ack->command.flags & kCommandArm)) kind=ArmAckKind::Arm;
      else if(ack->type==RadioType::Command && sequence_newer(ack->seq,a.arm_seq) &&
              ack->arm.valid && ack->arm.arm_seq==a.arm_seq && ack->arm.sent_ms==a.sent_ms &&
              ack->arm.input_epoch==a.input_epoch && ack->command.flags==0 &&
              ack->command.steering==0 && ack->command.accelerator==0 && ack->command.brake==0) kind=ArmAckKind::PostArmNeutral;
      obs_.arm_confirmation={true,a.session,a.input_epoch,a.arm_seq,a.sent_ms,h.seq,h.ack_seq,ack->sent_ms,received,kind};
      if(kind!=ArmAckKind::None) arm_confirmed_=true;
    }
  }
}
bool Session::send_command(const Command& c, std::uint32_t now, std::uint32_t input_epoch) {
  tick(now);
  if(role_!=Role::Station || phase_!=Phase::Active) return false;
  const bool stopping=(c.flags & (kCommandStop|kCommandDisarm))!=0;
  if(!stopping && (c.flags & (kCommandArm|kCommandRun)) && (inhibited_ || service_latched_)) return false;
  if(!stopping && (c.flags & kCommandArm) && arm_used_) return false;
  if(!stopping && obs_.arm_request.valid && input_epoch!=obs_.arm_request.input_epoch) { invalidate(); return false; }
  auto f=frame(RadioType::Command,tx_seq_+1); f.payload=c;
  f.header.ack_valid=obs_.link_health.valid; f.header.ack_seq=f.header.ack_valid ? driving_rx_seq_ : 0;
  const bool ok=send(f,now);
  if(ok && !stopping && (c.flags & kCommandArm)) {
    arm_used_=true; obs_.arm_confirmation={};
    obs_.arm_request={true,obs_.session,input_epoch,now,f.header.seq};
  }
  if(c.flags & (kCommandStop|kCommandDisarm)) invalidate();
  return ok;
}
bool Session::send_telemetry(std::uint32_t now) {
  tick(now);
  if(role_!=Role::Car || phase_!=Phase::Active) return false;
  auto f=frame(RadioType::Telemetry,tx_seq_+1); f.payload=local_;
  f.header.ack_valid=true; f.header.ack_seq=driving_rx_seq_; return send(f,now);
}
bool Session::send_service(const ImuCalRequest& r, std::uint32_t now) {
  tick(now);
  if(role_!=Role::Station || phase_!=Phase::Active) return false;
  auto f=frame(RadioType::ImuCalReq,tx_seq_+1); f.payload=r; return send(f,now);
}
bool Session::send_service(const ImuCalStatus& s, std::uint32_t now) {
  tick(now);
  if(role_!=Role::Car || phase_!=Phase::Active) return false;
  auto f=frame(RadioType::ImuCalStatus,tx_seq_+1); f.payload=s; return send(f,now);
}
Observation Session::observation(std::uint32_t now) const {
  auto o=obs_;
  if(o.command_health.valid && elapsed_ms(now,o.command_health.last_valid_ms)>=kCommandTimeoutMs) { o.command_health.valid=false; o.command_rssi=-128; }
  if(o.link_health.valid && elapsed_ms(now,o.link_health.last_valid_ms)>=kTelemetryTimeoutMs) {
    o.link_health.valid=false; o.remote_state_valid=false; o.remote_state=State::Unknown; o.remote_fault=0; o.telemetry.reset();
  }
  if(o.ack_health.valid && elapsed_ms(now,o.ack_health.last_progress_ms)>=kTelemetryTimeoutMs) o.ack_health.valid=o.ack_health.progressing=false;
  if(!o.remote_state_valid || !o.link_health.valid || !o.ack_health.valid ||
     (o.arm_request.valid && elapsed_ms(now,o.arm_request.sent_ms)>=kTelemetryTimeoutMs) ||
     (o.arm_confirmation.valid && elapsed_ms(now,o.arm_confirmation.received_ms)>=kTelemetryTimeoutMs)) o.arm_confirmation={};
  return o;
}
RadioLog Session::status(std::uint32_t now) const {
  RadioLog log; log.session_id=session_id_; log.tx_seq=tx_seq_; log.rx_seq=rx_seq_;
  if(ack_seen_) log.ack_seq=ack_seq_;
  const auto& h=role_==Role::Car ? obs_.command_health : obs_.link_health;
  if(h.valid) log.rx_age_ms=elapsed_ms(now,h.last_valid_ms);
  if(obs_.ack_health.valid) log.ack_age_ms=elapsed_ms(now,obs_.ack_health.last_progress_ms);
  log.rtt_ms=rtt_; log.accepted=accepted_; log.rejected=rejected_; log.reject_reason=last_reject_; return log;
}
} // namespace rc::radio

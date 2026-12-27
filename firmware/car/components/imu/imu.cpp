#include "imu/imu.hpp"
#include <algorithm>
#include <cmath>
#include <limits>
#ifdef DEV10_NATIVE_PROOF
#include <atomic>
#endif

namespace rc::imu {
namespace {
Vec subtract(Vec a, Vec b) { for(unsigned i=0;i<3;++i) a[i]-=b[i]; return a; }
Vec unit(Vec v) { const auto n=norm(v); for(auto& x:v) x/=n; return v; }
bool static_flat(Vec f, Vec w) {
  return finite(f)&&finite(w)&&std::abs(norm(f)-kGravity)<=0.5&&norm(w)<=5*kPi/180&&
    norm(f)>1e-9&&f[2]/norm(f)>=std::cos(10*kPi/180);
}
}
double norm(Vec v) { return std::hypot(v[0],v[1],v[2]); }
void WindowStats::add(Vec sample, bool first) {
  if(first) { sum=low=high=sample; return; }
  for(unsigned i=0;i<3;++i) {
    sum[i]+=sample[i];
    low[i]=std::min(low[i],sample[i]);
    high[i]=std::max(high[i],sample[i]);
  }
}
Vec WindowStats::mean(std::size_t count) const {
  if(!count) return {};
  return {sum[0]/count,sum[1]/count,sum[2]/count};
}
bool WindowStats::stable(const Vec* samples, std::size_t count, double limit) const {
  const auto center=mean(count);
  Vec extent{};
  for(unsigned i=0;i<3;++i) extent[i]=std::max(high[i]-center[i],center[i]-low[i]);
  // Keep the original per-sample check at and near the decision boundary.
  if(norm(extent)<0.99*limit) return true;
  for(std::size_t i=0;i<count;++i) if(norm(subtract(samples[i],center))>limit) return false;
  return true;
}
bool finite(Vec v) { return std::all_of(v.begin(),v.end(),[](double x){return std::isfinite(x);}); }
bool proper_rotation(const Transform& r) {
  for(unsigned i=0;i<3;++i) for(unsigned j=0;j<3;++j) {
    int dot=0; for(unsigned k=0;k<3;++k) { if(r[3*i+k]<-1||r[3*i+k]>1) return false; dot+=r[3*i+k]*r[3*j+k]; }
    if(dot!=(i==j?1:0)) return false;
  }
  return r[0]*(r[4]*r[8]-r[5]*r[7])-r[1]*(r[3]*r[8]-r[5]*r[6])+r[2]*(r[3]*r[7]-r[4]*r[6])==1;
}
Vec transform_vector(const Transform& r, Vec v) {
  Vec out{}; for(unsigned i=0;i<3;++i) for(unsigned j=0;j<3;++j) out[i]+=r[3*i+j]*v[j]; return out;
}
Error sample_error(const RawSample& s) {
  if(!s.healthy) return Error::Io;
  if(!s.consecutive) return Error::Gap;
  if(!s.cadence_qualified) return Error::Configuration;
  if(!finite(s.accel)||!finite(s.gyro)) return Error::Nonfinite;
  for(unsigned i=0;i<3;++i) if(std::abs(s.accel[i])>=0.98*16*kGravity||std::abs(s.gyro[i])>=0.98*2000*kPi/180) return Error::Saturation;
  return Error::None;
}
Error Lsm6dsox::configure() {
  configured_=false; counter_seen_=false;identity_.reset();
  std::uint8_t v=0;
  auto e=bus_.read(0x0f,&v,1,1); if(e!=Error::None) return e;
  identity_=v;
  if(v!=0x6c) return Error::Identity;
  e=bus_.write(0x12,1,1); if(e!=Error::None) return e;
  bool reset=false;
  for(unsigned i=0;i<32;++i) { e=bus_.read(0x12,&v,1,1); if(e!=Error::None) return e; if(!(v&1)) {reset=true;break;} }
  if(!reset) return Error::Timeout;
  // DS12814: bypass/reset FIFO, BDU+increment, 208 Hz /16g /2000dps,
  // uncompressed accel+gyro batching 208 Hz, continuous FIFO (no decimation).
  constexpr std::array<std::array<std::uint8_t,2>,6> settings{{{0x0a,0},{0x12,0x44},{0x10,0x54},{0x11,0x5c},{0x09,0x55},{0x0a,0x06}}};
  for(auto setting:settings) {
    e=bus_.write(setting[0],setting[1],1); if(e!=Error::None) return e;
    e=bus_.read(setting[0],&v,1,1); if(e!=Error::None) return e;
    if(v!=setting[1]) return Error::Configuration;
  }
  configured_=true; return Error::None;
}
Error Lsm6dsox::read_pair(const RawSample& timing, RawSample& out) {
  out={}; if(!configured_) return Error::Configuration;
  auto fail=[this](Error e){configured_=false;counter_seen_=false;return e;};
  std::uint8_t status[2]{};
  auto e=bus_.read(0x3a,status,2,1); if(e!=Error::None) return fail(e);
  if(status[1]&0x68) {++overruns_; return fail(Error::Fifo);}
  const unsigned count=status[0]+256u*(status[1]&3u);
  if(count<2) return Error::Stale; // no sample; caller's monotone timeout still runs
  Pair words{};
  for(auto& word:words) {e=bus_.read(0x78,word.data(),word.size(),1);if(e!=Error::None) return fail(e);}
  return decode_pair(words,timing,out);
}
Error Lsm6dsox::decode_pair(const Pair& words, const RawSample& timing, RawSample& out) {
  out={}; if(!configured_) return Error::Configuration;
  auto fail=[this](Error e){configured_=false;counter_seen_=false;return e;};
  const auto tag0=words[0][0]>>3, tag1=words[1][0]>>3;
  const auto ctr0=(words[0][0]>>1)&3, ctr1=(words[1][0]>>1)&3;
  if(!((tag0==1&&tag1==2)||(tag0==2&&tag1==1))||ctr0!=ctr1||
     (counter_seen_&&ctr0!=((counter_+1)&3))) return fail(Error::Fifo);
  // Counter wrap alone cannot detect four missing cycles: the backend must
  // attest continuity using acquisition timing/FIFO service, not this field.
  RawSample sample=timing;
  for(const auto& word:words) for(unsigned i=0;i<3;++i) {
    const unsigned u=word[1+2*i]+256u*word[2+2*i];
    const int raw=u<32768?static_cast<int>(u):static_cast<int>(u)-65536;
    if(std::abs(raw)>=0.98*32768) return fail(Error::Saturation);
    if((word[0]>>3)==1) sample.gyro[i]=raw*0.070*kPi/180;
    else sample.accel[i]=raw*0.000488*kGravity;
  }
  const auto e=sample_error(sample); if(e!=Error::None) return fail(e);
  if(counter_seen_&&(sample.sequence!=static_cast<std::uint32_t>(last_sequence_+1u)||
     sample.acquired_us<=last_acquired_us_||sample.acquired_us-last_acquired_us_<3000||
     sample.acquired_us-last_acquired_us_>=15000)) return fail(Error::Gap);
  last_acquired_us_=sample.acquired_us;last_sequence_=sample.sequence;
  counter_seen_=true; counter_=static_cast<std::uint8_t>(ctr0); out=sample; return Error::None;
}
std::optional<GravityResult> gravity_step(Vec up, Vec f, Vec w, double dt) {
  if(!finite(up)||!finite(f)||!finite(w)||!std::isfinite(dt)||dt<0.003||dt>=0.015||!std::isfinite(norm(up))||norm(up)<1e-9) return {};
  Vec cross{w[1]*up[2]-w[2]*up[1],w[2]*up[0]-w[0]*up[2],w[0]*up[1]-w[1]*up[0]};
  for(unsigned i=0;i<3;++i) up[i]-=dt*cross[i];
  if(!finite(up)||!std::isfinite(norm(up))||norm(up)<1e-9) return {};
  up=unit(up); Vec residual=f; for(unsigned i=0;i<3;++i) residual[i]-=kGravity*up[i];
  const bool corrected=std::abs(norm(f)-kGravity)<=0.35&&norm(w)<=0.35&&norm(residual)<=0.6;
  if(corrected) {
    const auto a=1-std::exp(-dt/2); const Vec direction=unit(f);
    for(unsigned i=0;i<3;++i) up[i]=(1-a)*up[i]+a*direction[i];
    up=unit(up);
  }
  residual=f; for(unsigned i=0;i<3;++i) residual[i]-=kGravity*up[i];
  if(!finite(up)||!finite(residual)) return {};
  return GravityResult{up,residual,corrected};
}
Vec AntiAlias::filter(Vec input, unsigned offset) {
  constexpr double qs[]{0.541196100146197,1.306562964876377};
  const double w=2*kPi*12/208, c=std::cos(w);
  for(unsigned axis=0;axis<3;++axis) for(unsigned stage=0;stage<2;++stage) {
    const auto alpha=std::sin(w)/(2*qs[stage]), a0=1+alpha;
    const auto b0=(1-c)/(2*a0), b1=(1-c)/a0, a1=-2*c/a0, a2=(1-alpha)/a0;
    auto& z=state_[offset+axis][stage]; const double x=input[axis], y=b0*x+z[0];
    z[0]=b1*x-a1*y+z[1]; z[1]=b0*x-a2*y; input[axis]=y;
  }
  return input;
}
Vec AntiAlias::accel(Vec v) {return filter(v,0);}
Vec AntiAlias::gyro(Vec v) {return filter(v,3);}
#ifdef DEV10_NATIVE_PROOF
namespace {
// Unique across owners, including reconstruction in the same storage. One
// bounded attempt; contention or saturation cannot veto numeric calibration.
std::uint64_t install_serial() {
#ifdef DEV10_TEST_LAST_SERIAL
  static std::atomic<std::uint64_t> last{UINT64_MAX-1};
#else
  static std::atomic<std::uint64_t> last{0};
#endif
  static_assert(decltype(last)::is_always_lock_free);
  auto n=last.load(std::memory_order_relaxed);
  if(n==UINT64_MAX || !last.compare_exchange_strong(n,n+1,std::memory_order_relaxed)) return 0;
  return n+1;
}
}
bool Pipeline::install(const contracts::CalibrationRecord& rec,const contracts::CalibrationContext& ctx) {
  begin_attempt();
  const auto* payload=std::get_if<contracts::ImuCalibrationV1>(&rec.payload);
  if(rec.kind!=contracts::CalibrationKind::Imu || !payload || !apply(*payload,ctx)) return false;
  if(const auto serial=install_serial()) proof_=InstalledV1{rec.revision,*payload,ctx,Ticket(serial)};
  return true;
}
#endif
void Pipeline::invalidate(Error e) {
  attitude_=false; seen_=false; flat_seen_=false; flat_count_=0;accepted_intervals_=0;
  filter_.reset(); latest_={}; error_=e;
}
bool Pipeline::calibration(const contracts::ImuCalibrationV1& record, const contracts::CalibrationContext& context) {
  begin_attempt();
  return apply(record,context);
}
void Pipeline::begin_attempt() {
#ifdef DEV10_NATIVE_PROOF
  proof_.reset();
#endif
  calibrated_=false; invalidate(Error::Calibration);
}
bool Pipeline::apply(const contracts::ImuCalibrationV1& record, const contracts::CalibrationContext& context) {
  if(!context.identity_attested||context.invalidation_marker||record.hardware.bytes!=context.current_identity.bytes||
     !context.attested_transform||*context.attested_transform!=record.transform||!proper_rotation(record.transform)) return false;
  r_=record.transform;
  for(unsigned i=0;i<3;++i) {ba_[i]=record.accel_bias_um_s2[i]/1e6;bw_[i]=record.gyro_bias_urad_s[i]/1e6;}
  // Biases remain in the raw sensor frame, before the signed transform.
  if(!finite(ba_)||!finite(bw_)) return false;
  calibrated_=true; return true;
}
bool Pipeline::initialize_flat(const RawSample& s) {
  if(!calibrated_||sample_error(s)!=Error::None) {invalidate(Error::Calibration);return false;}
  const Vec f=transform_vector(r_,subtract(s.accel,ba_)), w=transform_vector(r_,subtract(s.gyro,bw_));
  if(!static_flat(f,s.gyro)||!static_flat(transform_vector(r_,s.accel),s.gyro)||norm(w)>=kPi/180) {invalidate(Error::Calibration);return false;}
  if(flat_seen_&&(s.acquired_us<=flat_last_||s.acquired_us-flat_last_<3000||s.acquired_us-flat_last_>=15000||s.sequence!=flat_seq_+1)) {
    invalidate(Error::Gap);return false;
  }
  if(!flat_seen_) {flat_seen_=true;flat_first_=s.acquired_us;}
  if(flat_count_==flat_accel_.size()) {invalidate(Error::Calibration);return false;}
  flat_accel_[flat_count_]=f;flat_gyro_[flat_count_]=s.gyro;
  flat_a_.add(f,flat_count_==0);
  flat_w_.add(s.gyro,flat_count_==0);
  ++flat_count_;flat_last_=s.acquired_us;flat_seq_=s.sequence;
  if(s.acquired_us-flat_first_<3000000) return false;
  if(!flat_a_.stable(flat_accel_.data(),flat_count_,0.25) ||
     !flat_w_.stable(flat_gyro_.data(),flat_count_,kPi/180)) {invalidate(Error::Calibration);return false;}
  up_=unit(flat_a_.sum);attitude_=true; seen_=true;last_us_=warm_us_=s.acquired_us;last_seq_=s.sequence;error_=Error::Warmup;
  filter_.reset(); return true;
}
bool Pipeline::process(const RawSample& s) {
  const auto error=sample_error(s); if(error!=Error::None) {invalidate(error);return false;}
  if(!calibrated_||!attitude_||!seen_) {invalidate(Error::Calibration);return false;}
  if(s.acquired_us<=last_us_||s.acquired_us-last_us_<3000||s.acquired_us-last_us_>=15000||s.sequence!=last_seq_+1) {invalidate(Error::Gap);return false;}
  const Vec w=transform_vector(r_,subtract(s.gyro,bw_)), f=transform_vector(r_,subtract(s.accel,ba_));
  const auto result=gravity_step(up_,f,w,(s.acquired_us-last_us_)/1e6);
  if(!result) {invalidate(Error::Nonfinite);return false;}
  up_=result->up;const auto a=filter_.accel(result->acceleration), g=filter_.gyro(w);
  if(!finite(a)||!finite(g)) {invalidate(Error::Nonfinite);return false;}
  last_us_=s.acquired_us;last_seq_=s.sequence;++accepted_intervals_;
  const bool valid=s.acquired_us-warm_us_>=200000;
  latest_={valid,static_cast<std::uint32_t>(s.acquired_us/1000),s.sequence,
    static_cast<float>(a[0]),static_cast<float>(a[1]),static_cast<float>(a[2]),static_cast<float>(g[0]),static_cast<float>(g[1]),static_cast<float>(g[2])};
  error_=valid?Error::None:Error::Warmup;return valid;
}
Reading Pipeline::reading(std::uint64_t now) {
  if(!seen_) return {{},{},error_};
  if(now<last_us_||now-last_us_>=15000) {invalidate(Error::Stale);return {{},{},Error::Stale};}
  const auto age=static_cast<std::uint16_t>((now-last_us_)/1000);
  if(!latest_.valid) return {{},age,error_};
  return {latest_,age,Error::None};
}
std::optional<double> Pipeline::observed_odr_hz() const {
  if(!seen_||last_us_-warm_us_<1000000) return {};
  return accepted_intervals_*1e6/static_cast<double>(last_us_-warm_us_);
}
Diagnostic diagnostic(Pipeline& p, std::uint64_t now, std::uint32_t overruns) {
  Diagnostic d{p.reading(now),overruns,{}};
  if(!d.reading.sample.valid) return d;
  const auto& s=d.reading.sample;
  const double values[]{s.ax_m_s2*100,s.ay_m_s2*100,s.az_m_s2*100,s.gx_rad_s*1800/kPi,s.gy_rad_s*1800/kPi,s.gz_rad_s*1800/kPi};
  std::array<std::int16_t,6> out{};
  for(unsigned i=0;i<6;++i) {
    const auto rounded=std::round(values[i]);
    if(!std::isfinite(rounded)||rounded<-32768||rounded>32767) {p.invalidate(Error::Saturation);return {p.reading(now),overruns,{}};}
    out[i]=static_cast<std::int16_t>(rounded);
  }
  d.wire_values=out;return d;
}
bool Capture::begin(std::uint64_t now, unsigned seconds, bool isolated) {
  cancel();if(!isolated||seconds<1||seconds>10||now>std::numeric_limits<std::uint64_t>::max()-seconds*1000000ull) return false;
  active_=true;start_=next_=now;end_=now+seconds*1000000ull;return true;
}
std::optional<Diagnostic> Capture::take(Pipeline& p, std::uint64_t now, std::uint32_t overruns, bool isolated) {
  if(!active_) return {};
  if(!isolated||now<start_||now>=end_) {cancel();return {};}
  if(now<next_) return {};
  next_=now+std::min<std::uint64_t>(200000,end_-now);return diagnostic(p,now,overruns); // bounded 5 Hz, caller uses nonblocking sink
}
} // namespace rc::imu

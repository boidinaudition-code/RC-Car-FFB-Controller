#include "imu/calibration.hpp"
#include <algorithm>
#include <cmath>
#include <limits>

namespace rc::imu {
namespace {
using Reason=contracts::ImuReason;
constexpr std::array<Vec,6> kDirections{{{0,0,1},{0,0,-1},{1,0,0},{-1,0,0},{0,1,0},{0,-1,0}}};
Vec sub(Vec a, Vec b) {for(unsigned i=0;i<3;++i) a[i]-=b[i];return a;}
double dot(Vec a, Vec b) {return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
bool cone(Vec v, Vec d) {return finite(v)&&norm(v)>1e-9&&dot(v,d)/norm(v)>=std::cos(10*kPi/180);}
bool static_point(const RawSample& s, Transform r, Vec d, Vec ba, std::optional<Vec> bw) {
  const auto f=transform_vector(r,sub(s.accel,ba));
  return norm(s.gyro)<=5*kPi/180&&std::abs(norm(s.accel)-kGravity)<=0.5&&
    std::abs(norm(f)-kGravity)<=0.5&&cone(transform_vector(r,s.accel),d)&&cone(f,d)&&
    (!bw||norm(sub(s.gyro,*bw))<kPi/180);
}
bool separated(const std::array<Vec,6>& faces, Vec bias) {
  for(unsigned i=0;i<6;++i) for(unsigned j=i+1;j<6;++j) {
    const auto a=sub(faces[i],bias), b=sub(faces[j],bias);
    if(norm(a)<1e-9||norm(b)<1e-9) return false;
    const bool opposite=i/2==j/2;
    if(dot(a,b)/(norm(a)*norm(b))>std::cos((opposite?160:70)*kPi/180)) return false;
  }
  return true;
}
}
void StaticWindow::reset() {count_=0;complete_=false;first_=last_=0;seq_=0;}
Vec StaticWindow::mean_accel() const {
  Vec mean{};if(!count_) return mean;
  for(std::size_t n=0;n<count_;++n) for(unsigned i=0;i<3;++i) mean[i]+=accel_[n][i]/count_;
  return mean;
}
Vec StaticWindow::mean_gyro() const {
  Vec mean{};if(!count_) return mean;
  for(std::size_t n=0;n<count_;++n) for(unsigned i=0;i<3;++i) mean[i]+=gyro_[n][i]/count_;
  return mean;
}
unsigned StaticWindow::progress() const {return count_?static_cast<unsigned>(std::min<std::uint64_t>(100,(last_-first_)/30000)):0;}
Reason StaticWindow::append(const RawSample& s, const Transform& r, Vec d, Vec ba, std::optional<Vec> bw) {
  if(complete_) return Reason::InvalidRequest;
  if(sample_error(s)!=Error::None) return Reason::Sensor;
  if(count_&&(s.acquired_us<=last_||s.acquired_us-last_<3000||s.acquired_us-last_>=15000||s.sequence!=seq_+1)) return Reason::Sensor;
  if(!static_point(s,r,d,ba,bw)) return cone(transform_vector(r,s.accel),d)?Reason::Moving:Reason::WrongFace;
  if(count_==accel_.size()) return Reason::Sensor;
  if(!count_) first_=s.acquired_us;
  accel_[count_]=s.accel;gyro_[count_]=s.gyro;++count_;last_=s.acquired_us;seq_=s.sequence;
  if(last_-first_<3000000) return Reason::None;
  const auto a=mean_accel(), w=mean_gyro();
  for(std::size_t i=0;i<count_;++i) if(norm(sub(accel_[i],a))>0.25||norm(sub(gyro_[i],w))>kPi/180) return Reason::Moving;
  if(!cone(transform_vector(r,sub(a,ba)),d)) return Reason::WrongFace;
  complete_=true;return Reason::None;
}
bool Calibration::start(Transform r, contracts::Fingerprint hardware, bool attested) {
  cancel();if(!attested||!proper_rotation(r)) return false;
  r_=r;hardware_=hardware;identity_=true;faces_={};ba_={};bw_={};status_={};return true;
}
void Calibration::cancel() {active_=false;identity_=false;status_={contracts::ImuPhase::Cancelled,Reason::None,1,0,0};window_.reset();}
bool Calibration::capture(unsigned step, std::uint64_t now_us) {
  if(!identity_||active_||step!=status_.step||step<2||step>9||
    (status_.phase!=contracts::ImuPhase::Wait&&status_.phase!=contracts::ImuPhase::Retry)) return false;
  active_=true;seen_=false;final_candidate_=false;window_.reset();status_.phase=contracts::ImuPhase::Capturing;status_.reason=Reason::None;status_.progress_pct=0;
  phase_=step<=7?Phase::Static:(step==8?Phase::GyroEstimate:Phase::YawInitial);
  capture_first_=now_us;yaw_=perp_=reverse_=0;return true;
}
MeasurementStatus Calibration::reject(Reason reason) {
  active_=false;window_.reset();status_.phase=contracts::ImuPhase::Retry;status_.reason=reason;status_.progress_pct=0;return status_;
}
void Calibration::accept() {
  active_=false;window_.reset();status_.reason=Reason::None;status_.progress_pct=0;++status_.step;
  status_.phase=status_.step==10?contracts::ImuPhase::Review:contracts::ImuPhase::Wait;
  if(status_.step==10) status_.progress_pct=100;
}
bool Calibration::solve_faces() {
  // Enumerate all proper signed permutations; require one matching solution,
  // equal to attested mounting, never silently learn a different mounting.
  unsigned solutions=0;Transform solution{};std::array<int,3> perm{0,1,2};
  do {for(unsigned signs=0;signs<8;++signs) {
    Transform r{};for(unsigned i=0;i<3;++i) r[3*i+perm[i]]=(signs&(1u<<i))?-1:1;
    if(!proper_rotation(r)) continue;
    bool ok=true;for(unsigned f=0;f<6;++f) ok=ok&&cone(transform_vector(r,faces_[f]),kDirections[f]);
    if(ok) {++solutions;solution=r;}
  }} while(std::next_permutation(perm.begin(),perm.end()));
  if(solutions!=1||solution!=r_||!separated(faces_,{})) return false;
  // Faces ordered Z, X, Y; identify each raw axis through the attested matrix.
  constexpr unsigned vehicle_axis[]{2,0,1};
  for(unsigned pair=0;pair<3;++pair) {
    const auto plus=faces_[pair*2],minus=faces_[pair*2+1];
    for(unsigned j=0;j<3;++j) if(r_[3*vehicle_axis[pair]+j]) {
      ba_[j]=(plus[j]+minus[j])/2;
      const double half=(plus[j]-minus[j])*r_[3*vehicle_axis[pair]+j]/2;
      if(std::abs(half-kGravity)>0.5) return false;
    }
  }
  if(!separated(faces_,ba_)) return false;
  for(unsigned f=0;f<6;++f) {
    const auto corrected=transform_vector(r_,sub(faces_[f],ba_));
    if(!cone(corrected,kDirections[f])) return false;
    Vec transverse=corrected;const unsigned axis=vehicle_axis[f/2];transverse[axis]=0;
    if(norm(transverse)>0.5) return false;
  }
  return true;
}
MeasurementStatus Calibration::tick(std::uint64_t now, bool healthy) {
  if(!identity_) return status_;
  if(!healthy) {cancel();status_.reason=Reason::Interlock;return status_;}
  if(!active_) return status_;
  if(now<capture_first_||now-capture_first_>=contracts::kServiceTotalMs*1000ull) {cancel();status_.reason=Reason::Timeout;return status_;}
  const auto last=seen_?previous_.acquired_us:capture_first_;
  if(now<last||now-last>=15000) return reject(Reason::Sensor);
  return status_;
}
MeasurementStatus Calibration::feed(const RawSample& s, std::uint64_t now) {
  if(!active_) return status_;
  tick(now,true);if(!active_) return status_;
  if(s.acquired_us<capture_first_||s.acquired_us>now||now-s.acquired_us>=15000) return reject(Reason::Sensor);
  if(sample_error(s)!=Error::None) return reject(Reason::Sensor);
  if(seen_&&(s.acquired_us<=previous_.acquired_us||s.acquired_us-previous_.acquired_us<3000||s.acquired_us-previous_.acquired_us>=15000||s.sequence!=previous_.sequence+1)) return reject(Reason::Sensor);
  const auto prev=previous_; const bool had_prev=seen_;previous_=s;seen_=true;
  if(phase_==Phase::Static||phase_==Phase::GyroEstimate||phase_==Phase::GyroCheck||phase_==Phase::YawInitial) {
    const auto direction=phase_==Phase::Static?kDirections[status_.step-2]:Vec{0,0,1};
    const bool corrected=phase_!=Phase::Static;
    const auto reason=window_.append(s,r_,direction,corrected?ba_:Vec{},
      (phase_==Phase::GyroCheck||phase_==Phase::YawInitial)?std::optional<Vec>(bw_):std::nullopt);
    if(reason!=Reason::None) return reject(reason==Reason::WrongFace&&status_.step>7?Reason::Orientation:reason);
    status_.progress_pct=static_cast<std::uint8_t>(window_.progress()/(status_.step>=8?2:1)+(phase_==Phase::GyroCheck?50:0));
    if(!window_.complete()) return status_;
    if(phase_==Phase::Static) {
      faces_[status_.step-2]=window_.mean_accel();
      if(status_.step==7&&!solve_faces()) {
        const auto accepted=status_.accepted_faces;
        cancel();status_={contracts::ImuPhase::Error,Reason::Orientation,7,0,accepted};return status_;
      }
      status_.accepted_faces|=1u<<(status_.step-2);
      accept();
    } else if(phase_==Phase::GyroEstimate) {bw_=window_.mean_gyro();window_.reset();phase_=Phase::GyroCheck;}
    else if(phase_==Phase::GyroCheck) accept();
    // Keep the accepted departure half during the manual gesture; no timed UI guess.
    else {window_.reset();phase_=Phase::YawWait;}
    return status_;
  }
  const auto w=transform_vector(r_,sub(s.gyro,bw_));
  if(phase_==Phase::YawWait) {
    if(w[2]<kPi/180) {
      if(!static_point(s,r_,{0,0,1},ba_,bw_)) return reject(Reason::Moving);
      return status_;
    }
    if(!had_prev) return reject(Reason::Sensor);
    yaw_t0_=prev.acquired_us;phase_=Phase::YawRamp;
  }
  const double dt=(s.acquired_us-prev.acquired_us)/1e6;
  const auto pw=transform_vector(r_,sub(prev.gyro,bw_));
  yaw_+=dt*(pw[2]+w[2])/2;
  perp_+=dt*(std::hypot(pw[0],pw[1])+std::hypot(w[0],w[1]))/2;
  reverse_+=dt*(std::max(0.0,-pw[2])+std::max(0.0,-w[2]))/2;
  if(!final_candidate_&&(w[2]<=-kPi/180||reverse_>=kPi/180)) return reject(Reason::Orientation);
  if(phase_==Phase::YawRamp) {
    if(s.acquired_us-yaw_t0_>500000||w[2]<kPi/180) return reject(Reason::Moving);
    if(w[2]>5*kPi/180) phase_=Phase::YawMove;
    else return status_;
  }
  if(static_point(s,r_,{0,0,1},ba_,bw_)) {
    if(!final_candidate_) {
      if(s.acquired_us-yaw_t0_>4000000) return reject(Reason::Moving);
      final_candidate_=true;final_t1_=s.acquired_us;final_yaw_=yaw_;final_perp_=perp_;final_reverse_=reverse_;window_.reset();
    }
    const auto reason=window_.append(s,r_,{0,0,1},ba_,bw_);
    if(reason!=Reason::None) {final_candidate_=false;window_.reset();}
    else if(window_.complete()) {
      const auto duration=final_t1_-yaw_t0_;
      if(duration<500000||duration>4000000||final_yaw_<30*kPi/180||final_yaw_>90*kPi/180||
         final_perp_>10*kPi/180||final_perp_>0.25*final_yaw_||final_reverse_>=kPi/180) return reject(Reason::Orientation);
      accept();return status_;
    }
  } else {final_candidate_=false;window_.reset();}
  status_.progress_pct=static_cast<std::uint8_t>(50+window_.progress()/2);
  if(!final_candidate_&&(w[2]<=-kPi/180||reverse_>=kPi/180)) return reject(Reason::Orientation);
  if(!final_candidate_&&s.acquired_us-yaw_t0_>4000000) return reject(Reason::Moving);
  return status_;
}
std::optional<contracts::ImuCalibrationV1> Calibration::candidate() const {
  if(!identity_||active_||status_.phase!=contracts::ImuPhase::Review||status_.step!=10||status_.accepted_faces!=63) return {};
  contracts::ImuCalibrationV1 record{};record.hardware=hardware_;record.transform=r_;
  for(unsigned i=0;i<3;++i) {
    const double a=std::round(ba_[i]*1e6),w=std::round(bw_[i]*1e6);
    if(!std::isfinite(a)||!std::isfinite(w)||std::abs(a)>std::numeric_limits<std::int32_t>::max()||std::abs(w)>std::numeric_limits<std::int32_t>::max()) return {};
    record.accel_bias_um_s2[i]=static_cast<std::int32_t>(a);record.gyro_bias_urad_s[i]=static_cast<std::int32_t>(w);
  }
  return record;
}
} // namespace rc::imu

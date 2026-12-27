#pragma once

#ifdef G29_FFB_DRIVE_V5_3
#include "center53.hpp"
#endif
#include <array>
#include <limits>
#include <string_view>

namespace rc::usb {

enum class DriveMode : unsigned { None, Check, Spring, SpringOffset, Positive, Negative };

// Propriétaire unique : tâche console. Les délais emploient l'horloge locale en ms.
#ifdef G29_FFB_DRIVE_V5_3
inline constexpr unsigned defaultDriveCap=100;
inline constexpr bool validDriveCap(unsigned n) { return n>=10 && n<=1000 && n%10==0; }
#elif defined(G29_FFB_DRIVE_V5_1)
// Explicit on-wire units avoid interpreting a legacy raw level as a percentage.
inline constexpr unsigned defaultDriveCap=50;
inline constexpr bool validDriveCap(unsigned n) { return n>=25 && n<=300 && n%25==0; }
#else
inline constexpr unsigned defaultDriveCap=6;
inline constexpr bool validDriveCap(unsigned n) { return n>=1 && n<=6; }
#endif

#ifdef G29_FFB_DRIVE_V5_2
struct Tuning {
  unsigned k=5, damping=3, friction=0;
  bool valid() const { return k<=9 && damping<=9 && friction<=9; }
};
#endif
struct DriveLease {
#ifdef G29_FFB_DRIVE_V5_2
  Tuning tune{};
#endif
  enum class Result { Released, Prepared, Confirmed, First, Held, Checked, Stopped, Refused, Expired };

  DriveMode mode = DriveMode::None;
  unsigned cap = defaultDriveCap;
  unsigned first = 0;
  unsigned last = 0;

  unsigned sequence() const { return seq_; }
  bool idle() const { return phase_ == Phase::Idle; }
  bool active() const { return phase_ == Phase::Holding; }
  void cancel() { *this = DriveLease{}; }

  bool expired(unsigned now) const {
    if (idle()) return false;
#ifdef G29_FFB_DRIVE_V5_3
    if (!active()) return now-prepared_>=250u;
    return now-last>=250u || now-first>=center53::sessionMs;
#else
    if (now - prepared_ >= 10000u) return true;
    if (phase_ == Phase::Confirmed) return now - confirmed_ >= 250u;
    return active() && (now - last >= 250u || now - first >= 5000u);
#endif
  }

  Result line(std::string_view input, unsigned now, std::string_view random_hex) {
    // Une ligne tardive ne peut ni prolonger le bail ni en ouvrir un nouveau.
    if (expired(now)) return finish(Result::Expired);
    if (input == "STOP") return finish(Result::Stopped);
#ifdef G29_FFB_DRIVE_V5_1
    constexpr std::string_view up="drive release ";
    if (input.substr(0,up.size())==up) {
      const bool valid=active() && mode!=DriveMode::Check &&
          input.substr(up.size())==std::string_view(token_.data(),token_.size());
      return finish(valid?Result::Released:Result::Refused);
    }
#endif
    constexpr std::string_view released="drive checked ";
    if (input.substr(0,released.size())==released) {
      const bool checked=active() && mode==DriveMode::Check && last-first>=1000u &&
          input.substr(released.size())==std::string_view(token_.data(),token_.size());
      return finish(checked ? Result::Checked : Result::Refused);
    }

    if (idle()) {
#ifdef G29_FFB_DRIVE_V5_3
      constexpr std::string_view prefix="drive prepare center ";
      if (input.substr(0,prefix.size())!=prefix || !center53::gain(input.substr(prefix.size()),cap))
        return finish(Result::Refused);
      mode=DriveMode::Spring;
#else
#ifdef G29_FFB_DRIVE_V5_1
      const bool custom=input!="drive prepare check";
      if (custom) {
        constexpr std::string_view labels[]={"2.5%","5%","7.5%","10%","12.5%","15%","17.5%","20%","22.5%","25%","27.5%","30%"};
        const auto sep=input.rfind(' ');
        if (sep==std::string_view::npos) return finish(Result::Refused);
        cap=0;
        for (unsigned i=0;i<12;i++) if (input.substr(sep+1)==labels[i]) cap=(i+1)*25;
        if (!validDriveCap(cap)) return finish(Result::Refused);
        input=input.substr(0,sep);
      }
#else
      const bool custom=input.size()>=2 && input[input.size()-2]==' ' && input.back()>='1' && input.back()<='6';
      if (custom) {
        cap=unsigned(input.back()-'0');
        input.remove_suffix(2);
      }
#endif
#ifdef G29_FFB_DRIVE_V5_2
      // Only V5.2 accepts these names. Every gain is one decimal digit.
      if (custom && input.size()>4 && input[input.size()-4]==' ') {
        const auto suffix=input.substr(input.size()-3);
        if (suffix.find_first_not_of("0123456789")!=std::string_view::npos) return finish(Result::Refused);
        tune={unsigned(suffix[0]-'0'),unsigned(suffix[1]-'0'),unsigned(suffix[2]-'0')};
        input.remove_suffix(4);
        if (input=="drive prepare dynamic") mode=DriveMode::Spring;
        else if (input=="drive prepare return") mode=DriveMode::SpringOffset;
        else return finish(Result::Refused);
      } else if (input=="drive prepare spring" || input=="drive prepare offset") return finish(Result::Refused);
      else
#endif
      if (!custom && input == "drive prepare check") mode = DriveMode::Check;
      else if (input == "drive prepare spring") mode = DriveMode::Spring;
      else if (input == "drive prepare offset") mode = DriveMode::SpringOffset;
      else if (input == "drive prepare positive") mode = DriveMode::Positive;
      else if (input == "drive prepare negative") mode = DriveMode::Negative;
      else return finish(Result::Refused);

#endif
      if (random_hex.size() != token_.size()) return finish(Result::Refused);
      bool nonzero = false;
      for (char c : random_hex) {
        if (!(('0' <= c && c <= '9') || ('a' <= c && c <= 'f')))
          return finish(Result::Refused);
        nonzero |= (c != '0');
      }
      if (!nonzero) return finish(Result::Refused);
      random_hex.copy(token_.data(), token_.size());
      prepared_ = now;
      phase_ = Phase::Prepared;
      return Result::Prepared;
    }

    const std::string_view token(token_.data(), token_.size());
    if (phase_ == Phase::Prepared) {
      constexpr std::string_view prefix = "drive confirm ";
      if (input.substr(0, prefix.size()) != prefix || input.substr(prefix.size()) != token)
        return finish(Result::Refused);
      confirmed_ = now;
      phase_ = Phase::Confirmed;
      return Result::Confirmed;
    }

    constexpr std::string_view prefix = "drive hold ";
    constexpr auto separator = prefix.size() + 32;
    if (input.size() <= separator + 1 || input.substr(0, prefix.size()) != prefix ||
        input.substr(prefix.size(), token.size()) != token || input[separator] != ' ')
      return finish(Result::Refused);

    auto digits = input.substr(separator + 1);
#ifdef G29_FFB_DRIVE_V5_3
    const auto split=digits.find(' ');
    unsigned target=0;
    if (split==std::string_view::npos || !split || !center53::gain(digits.substr(split+1),target) ||
        (!active() && target!=cap)) return finish(Result::Refused);
    cap=target;
    digits=digits.substr(0,split);
#endif
    if (digits.front() == '0') return finish(Result::Refused);
    unsigned seq = 0;
    for (char c : digits) {
      if (c < '0' || c > '9') return finish(Result::Refused);
      const unsigned digit = unsigned(c - '0');
      if (seq > (std::numeric_limits<unsigned>::max() - digit) / 10u)
        return finish(Result::Refused);
      seq = seq * 10u + digit;
    }
    if (seq != seq_ + 1u) return finish(Result::Refused);
    seq_ = seq;
    last = now;
    if (active()) return Result::Held;
    first = now;
    phase_ = Phase::Holding;
    return Result::First;
  }

 private:
  enum class Phase { Idle, Prepared, Confirmed, Holding };
  Phase phase_ = Phase::Idle;
  std::array<char, 32> token_{};
  unsigned prepared_ = 0;
  unsigned confirmed_ = 0;
  unsigned seq_ = 0;

  Result finish(Result result) {
    cancel();
    return result;
  }
};

} // namespace rc::usb

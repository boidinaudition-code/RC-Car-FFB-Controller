#pragma once

#include <array>
#include <limits>
#include <string_view>

namespace rc::usb {

enum class DriveMode : unsigned { None, Check, Spring, SpringOffset, Positive, Negative };

// Propriétaire unique : tâche console. Les délais emploient l'horloge locale en ms.
struct DriveLease {
  enum class Result { Prepared, Confirmed, First, Held, Checked, Stopped, Refused, Expired };

  DriveMode mode = DriveMode::None;
  unsigned cap = 6;
  unsigned first = 0;
  unsigned last = 0;

  unsigned sequence() const { return seq_; }
  bool idle() const { return phase_ == Phase::Idle; }
  bool active() const { return phase_ == Phase::Holding; }
  void cancel() { *this = DriveLease{}; }

  bool expired(unsigned now) const {
    if (idle()) return false;
    if (now - prepared_ >= 10000u) return true;
    if (phase_ == Phase::Confirmed) return now - confirmed_ >= 250u;
    return active() && (now - last >= 250u || now - first >= 5000u);
  }

  Result line(std::string_view input, unsigned now, std::string_view random_hex) {
    // Une ligne tardive ne peut ni prolonger le bail ni en ouvrir un nouveau.
    if (expired(now)) return finish(Result::Expired);
    if (input == "STOP") return finish(Result::Stopped);
    constexpr std::string_view released="drive checked ";
    if (input.substr(0,released.size())==released) {
      const bool checked=active() && mode==DriveMode::Check && last-first>=1000u &&
          input.substr(released.size())==std::string_view(token_.data(),token_.size());
      return finish(checked ? Result::Checked : Result::Refused);
    }

    if (idle()) {
      const bool custom=input.size()>=2 && input[input.size()-2]==' ' && input.back()>='1' && input.back()<='6';
      if (custom) {
        cap=unsigned(input.back()-'0');
        input.remove_suffix(2);
      }
      if (!custom && input == "drive prepare check") mode = DriveMode::Check;
      else if (input == "drive prepare spring") mode = DriveMode::Spring;
      else if (input == "drive prepare offset") mode = DriveMode::SpringOffset;
      else if (input == "drive prepare positive") mode = DriveMode::Positive;
      else if (input == "drive prepare negative") mode = DriveMode::Negative;
      else return finish(Result::Refused);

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

    const auto digits = input.substr(separator + 1);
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

#pragma once

#include "imu/imu.hpp"

namespace rc::car {
// LSM6DSOX, ST AN5272 §9.5 (table 83), §9.11. Each FIFO slot contains
// one gyro word, one accel word and their shared device timestamp. No data
// ready interrupt or CPU polling time is used as the acquisition instant.
class TimedFifo {
  using Error = imu::Error;
  using Word = std::array<std::uint8_t,7>;
  imu::I2c& bus_;
  imu::Lsm6dsox driver_;
  bool running_{};
  std::uint8_t counter_{};
  std::uint32_t slot_ticks_{}, sequence_{};
  unsigned intervals_{};
  std::uint64_t initial_us_{}, previous_us_{};

  static std::uint32_t le32(const std::uint8_t* b) {
    return std::uint32_t(b[0]) | std::uint32_t(b[1])<<8 |
           std::uint32_t(b[2])<<16 | std::uint32_t(b[3])<<24;
  }

  Error checked(std::uint8_t reg, std::uint8_t value) {
    auto error = bus_.write(reg,value,1);
    if(error!=Error::None) return error;
    std::uint8_t actual{};
    error=bus_.read(reg,&actual,1,1);
    if(error!=Error::None) return error;
    return actual==value ? Error::None : Error::Configuration;
  }

  Error fail(Error e) { running_=false; return e; }

 public:
  explicit TimedFifo(imu::I2c& bus):bus_(bus),driver_(bus) {}

  Error configure() {
    running_=false;
    auto error=driver_.configure();
    if(error!=Error::None) return error;
    error=checked(0x0a,0); // Keep FIFO in bypass during sensor startup.
    return error==Error::None ? checked(0x19,0x20) : error; // TIMESTAMP_EN
  }
  Error start() {
    if(!driver_.configured()) return Error::Configuration;
    previous_us_=0;
    intervals_=0;
    const auto error=checked(0x0a,0x46); // DEC_TS_BATCH=01, continuous
    running_=error==Error::None;
    return error;
  }

  // Empty FIFO = Stale (no new data). Any other error except Warmup
  // requires a reset/reconfiguration before accepting more measurements.
  Error next(std::uint64_t (*clock_us)(), imu::RawSample& out) {
    out={};
    if(!running_) return Error::Configuration;
    std::uint8_t status[2]{};
    auto error=bus_.read(0x3a,status,2,1);
    if(error!=Error::None) return fail(error);
    const unsigned count=status[0]+256u*(status[1]&3u);
    if((status[1]&0x68) || count>=12) return fail(Error::Fifo);
    if(count<3) return Error::Stale;
    imu::Lsm6dsox::Pair pair{};
    std::uint8_t seen=0, ctr=0;
    std::uint32_t ticks=0;
    for(unsigned i=0;i<3;++i) {
      Word word{};
      error=bus_.read(0x78,word.data(),word.size(),1);
      if(error!=Error::None) return fail(error);
      const auto tag=word[0]>>3;
      const auto counter=(word[0]>>1)&3;
      if((i && counter!=ctr) || (tag!=1 && tag!=2 && tag!=4) || (seen&tag))
        return fail(Error::Fifo);
      seen|=tag;
      ctr=counter;
      if(tag==4) {
        if(word[6]!=0x55) return fail(Error::Configuration);
        ticks=le32(word.data()+1);
      } else {
        pair[tag-1]=word;
      }
    }

    // Sample TIMESTAMP0..3 AFTER draining the slot. Anchor the estimated
    // acquisition to the beginning of this read (conservative), allow 27 us
    // per 25 us tick for quantization/clock margin, and charge the read time.
    // Device tick subtraction is modulo 2^32, including across wrap.
    std::uint8_t timestamp[4]{};
    const auto before=clock_us();
    error=bus_.read(0x40,timestamp,sizeof timestamp,1);
    if(error!=Error::None) return fail(error);
    const auto after=clock_us();
    const auto age=(std::uint64_t(le32(timestamp)-ticks)+1)*27;
    if(after<before || after-before>1000 || age>=before || after-before+age>=15000)
      return fail(Error::Gap);
    const auto acquired=before-age;
    if(previous_us_) {
      const auto delta=ticks-slot_ticks_;
      if(ctr!=((counter_+1)&3) || delta<160 || delta>225 ||
         acquired<=previous_us_ || acquired-previous_us_<3000 || acquired-previous_us_>=15000)
        return fail(Error::Gap);
      if(++intervals_==32) {
        // Check the observed period against the local clock every 32 slots.
        const auto span=acquired-initial_us_;
        if(span<144000 || span>164000) return fail(Error::Gap);
        initial_us_=acquired;
        intervals_=0;
        cadence_ok_=true;
      }
    } else {
      initial_us_=acquired;
      cadence_ok_=false;
    }
    previous_us_=acquired;
    slot_ticks_=ticks;
    counter_=ctr;
    if(!cadence_ok_) return Error::Warmup;
    imu::RawSample timing{};
    timing.acquired_us=acquired;
    timing.sequence=++sequence_;
    timing.healthy=timing.consecutive=timing.cadence_qualified=true;
    error=driver_.decode_pair(pair,timing,out);
    return error==Error::None ? error : fail(error);
  }
 private:
  bool cadence_ok_{};
};
} // namespace rc::car

#pragma once
#include "supervision.hpp"
#include <cstdlib>
#include <string_view>

namespace rc::usb {
// Owned only by the local console. No command from the dashboard or radio
// can create, confirm, or renew this session.
struct DriveConsole {
  DriveLease lease;
  unsigned epoch{}, issued{};
  template<typename AppContext>
  static bool station(AppContext& c,unsigned now) {
    return c.storage_ok && !c.writing && !c.app.waiting_stop() && c.app.ui_mode()==0 &&
      c.app.cyd_ok(now) && !c.app.params().is_dirty() && !c.app.params().is_editing() &&
      c.app.spring().valid() && c.app.params().calibration().valid() &&
      c.app.qualification().steering_qualified;
  }
  template<typename AppContext,typename Clock,typename Fill>
  std::string command(AppContext& c,std::string_view input,unsigned started,Clock now_ms,Fill fill) {
    using R=DriveLease::Result;
    const auto reject=[&]() -> std::string {
      lease.cancel();
      drive5::cancel();
      c.usb.request_ffb_bench(0);
      return R"({"drive":"refused"})";
    };
    if (input=="STOP" || input=="ffb_stop") {
      const bool manual=lease.active() && lease.mode!=DriveMode::Check && input=="STOP";
      const bool expired=lease.expired(now_ms());
      lease.cancel();
      if (manual && !expired) drive5::release();
      else c.usb.request_ffb_bench(0);
      return R"({"drive":"stopped"})";
    }
    const auto u=c.usb.snapshot();
    const unsigned now=now_ms();
    if (now-started>=250) return reject();
#ifdef G29_FFB_DRIVE_V5_3
    const auto& cal=c.app.params().calibration();
    const center53::Axis axis{cal.left,cal.right};
    const int center=c.app.spring().center;
    if (!axis.valid(center)) return reject();
#endif
    if (input=="pulse_prepare" && lease.idle()) {
#ifdef G29_FFB_DRIVE_V5_3
      // Only a passive 500 ms stability check. Native spring gain cannot
      // rise until actual steering movement is seen in this session.
      drive5::checked_epoch=u.usb_epoch;
#endif
      if (!station(c,now) || !u.usb_epoch || drive5::checked_epoch.load()!=u.usb_epoch ||
          !u.last_report_valid || u.last_report_bytes.size()!=12 ||
          std::abs(int(u.last_report_bytes[4]+256*u.last_report_bytes[5])-c.app.spring().center)>200 ||
          !rc::supervised::permit4(u,now,0) || !c.usb.queue4(0,u.usb_epoch,c.app.spring().center,{}))
        return R"({"queued":false,"reason":"check_center_keyboard_or_station"})";
      return R"({"queued":true})";
    }
    char token[33]{};
    if (lease.idle() && input.substr(0,14)=="drive prepare ") {
      std::uint8_t random[16];
      fill(random,sizeof random);
      constexpr char hex[]="0123456789abcdef";
      for (unsigned i=0;i<16;++i) {
        token[i*2]=hex[random[i]>>4]; token[i*2+1]=hex[random[i]&15];
      }
    }
    const auto mode=lease.mode;
    const bool running=lease.active() && mode!=DriveMode::Check;
    const R result=lease.line(input,now,token);
#ifdef G29_FFB_DRIVE_V5_1
    if (result==R::Released) {
      const bool healthy=running && epoch && epoch==u.usb_epoch && station(c,now) &&
          !u.ffb_errors && !u.hid_dropped && u.last_report_valid && now-u.last_report_ms<30 &&
          !rc::supervised::stalled && !rc::supervised::stop_needed;
      if (!healthy) return reject();
      drive5::release(true);
      return R"({"drive":"stopped"})";
    }
    if (lease.mode!=DriveMode::Check && result!=R::Checked &&
        !u.pulse.limits.allows(lease.mode,lease.cap)) return reject();
#endif
    if (result==R::Refused || result==R::Expired || !station(c,now)) return reject();
    if (result==R::Prepared) {
      epoch=u.usb_epoch; issued=now;
      if (lease.mode==DriveMode::Check) drive5::checked_epoch=0;
    }
    if (u.state!=UsbHostState::NativeReady || !u.interface_claimed || u.native_live || u.native_wait ||
        u.device.vid!=0x046d || u.device.pid!=0xc24f || u.device.bcd_device!=0x6401 ||
        !epoch || epoch!=u.usb_epoch || u.stop_epoch!=epoch || !u.stop_sequence ||
        u.ffb_errors || u.hid_dropped || rc::supervised::stalled || rc::supervised::stop_needed ||
        !u.last_report_valid || now-u.last_report_ms>=200) return reject();
#ifdef G29_FFB_DRIVE_V5_3
    const auto response=[&](const char* event) {
      const auto& b=u.last_report_bytes;
      const int angle=axis.angle10(center,int(b[4])+256*b[5]);
      const auto& spring=u.pulse.drive.native;
      const bool current=u.pulse.settings.first==lease.first && u.pulse.phase==Pulse4::Playing;
      return std::string("{\"drive\":\"")+event+"\",\"seq\":"+std::to_string(lease.sequence())+
        ",\"angle10\":"+std::to_string(angle)+",\"live\":"+std::to_string(current && spring.live)+
        ",\"clip\":"+std::to_string(current?spring.acknowledged:0u)+"}";
    };
    if (u.last_report_bytes.size()!=12) return reject();
#endif
    if (result==R::Held && running) {
      if (!drive5::held(epoch,lease.first,now)) return reject();
#ifdef G29_FFB_DRIVE_V5_3
      if (u.pulse.center!=center || u.pulse.epoch!=epoch || (u.pulse.phase!=Pulse4::Ready &&
          (u.pulse.settings.first!=lease.first || u.pulse.settings.axis.left!=axis.left ||
           u.pulse.settings.axis.right!=axis.right))) return reject();
      center53::requested=lease.cap;
      drive5::last=now;
      return response("held");
#else
      drive5::last=now;
      return held_reply();
#endif
    }
    if (rc::supervised::latched() || u.ffb_state) return reject();
    if (result==R::Checked) {
      drive5::checked_epoch=epoch;
      return R"({"drive":"checked"})";
    }
    if (lease.mode==DriveMode::Check) {
      if (!u.pulse.can_prepare()) return reject();
    } else if (drive5::checked_epoch.load()!=epoch || !u.pulse.remaining(now) ||
               u.pulse.phase!=Pulse4::Ready || u.pulse.epoch!=epoch) return reject();
    if (result==R::Prepared)
      return std::string(R"({"drive":"prepared","token":")")+token+R"("})";
    if (result==R::First) {
      if (lease.mode!=DriveMode::Check) {
        const int sign=drive5::direction(lease.mode);
        Pulse4::Settings cfg{};
        #ifdef G29_FFB_DRIVE_V5_2
        cfg.tune=lease.tune;
#endif
#ifdef G29_FFB_DRIVE_V5_3
        cfg.axis=axis;
        center53::requested=lease.cap;
#endif
        cfg.first=lease.first; cfg.mode=lease.mode; cfg.cap=lease.cap;
        if (!sign || !rc::supervised::permit4(u,now,sign)) return reject();
        drive5::begin(cfg.first,issued);
        if (!c.usb.queue4(sign,epoch,c.app.spring().center,cfg)) return reject();
      }
#ifdef G29_FFB_DRIVE_V5_3
      return response("active");
#else
      return R"({"drive":"active","seq":1})";
#endif
    }
    return result==R::Held ? held_reply() : std::string{};
  }

 private:
  std::string held_reply() const {
    return std::string(R"({"drive":"held","seq":)")+std::to_string(lease.sequence())+"}";
  }
};
}

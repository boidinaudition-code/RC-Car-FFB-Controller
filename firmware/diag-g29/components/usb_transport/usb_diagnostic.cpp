#include "usb_diagnostic.hpp"
#include <cstdio>
#include <cstring>
#include <string_view>
#include <limits>

namespace rc::usb {
using namespace contracts;
void PassiveParser::feed(Bytes b, std::uint32_t now) {
  if (length_ && std::uint32_t(now-started_)>=250) { discard_=true; length_=0; }
  for (std::size_t k=0;k<b.size;++k) {
    auto ch=b.data[k];
    if (ch=='\n') {
      if (!discard_) complete(); else ++rejected_;
      discard_=false; length_=0; continue;
    }
    if (discard_) continue;
    if (!length_) started_=now;
    if (length_==128 || (ch!='\r' && (ch<32 || ch>126))) { discard_=true; length_=0; continue; }
    line_[length_++]=static_cast<char>(ch);
  }
}
void PassiveParser::complete() {
  if (length_ && line_[length_-1]=='\r') --length_;
  std::string_view s(line_.data(),length_);
  if (s=="STOP") { stop_=true; return; }
  auto space=s.find(' ');
  if (space==s.npos || !space || s[0]=='0') { ++rejected_; return; }
  std::uint32_t id=0;
  for (std::size_t p=0;p<space;++p) {
    if (s[p]<'0' || s[p]>'9' || id>(std::numeric_limits<std::uint32_t>::max()-(s[p]-'0'))/10) {
      ++rejected_; return;
    }
    id=id*10+(s[p]-'0');
  }
  ConsoleCommand cmd{}; cmd.request_id=id;
  s.remove_prefix(space+1);
  if (s=="status") cmd.verb=ConsoleVerb::Status;
  else if (s=="health") cmd.verb=ConsoleVerb::Health;
  else if (s=="version") cmd.verb=ConsoleVerb::Version;
  else if (s=="help") cmd.verb=ConsoleVerb::Help;
  else if (s=="service enter isolated") cmd.verb=ConsoleVerb::ServiceEnterIsolated;
  else if (s=="service exit") cmd.verb=ConsoleVerb::ServiceExit;
  else if (s=="usb describe") cmd.verb=ConsoleVerb::UsbDescribe;
  else if (s=="usb axes") cmd.verb=ConsoleVerb::UsbAxes;
  else if (s=="ffb status") cmd.verb=ConsoleVerb::FfbStatus;
  else if (s.substr(0,12)=="capture usb " &&
           ((s.size()==13 && s[12]>='1' && s[12]<='9') || s=="capture usb 10")) {
    cmd.verb=ConsoleVerb::Capture;
    cmd.args=CaptureArgs{CaptureChannel::Usb,static_cast<std::uint8_t>(s.size()==14?10:s[12]-'0')};
  } else { ++rejected_; return; }
  if (pending_) { ++rejected_; return; }
  pending_=cmd;
}
void hex(const std::uint8_t* bytes, std::size_t n, char* out) {
  constexpr char digits[]="0123456789abcdef";
  for (std::size_t k=0;k<n;++k) { out[k*2]=digits[bytes[k]>>4]; out[k*2+1]=digits[bytes[k]&15]; }
  out[n*2]=0;
}
void Diagnostic::handle(const ConsoleCommand& c, Transport& t, std::uint32_t now, char* out, std::size_t n) {
  const char* code="OK";
  char data[2350]="{}";
  switch(c.verb) {
    case ConsoleVerb::ServiceEnterIsolated: service_=true; break;
    case ConsoleVerb::ServiceExit: service_=false; t.stop_capture(); break;
    case ConsoleVerb::Help:
      std::snprintf(data,sizeof(data),"{\"commands\":[\"help\",\"version\",\"status\",\"health\",\"service enter isolated\",\"service exit\",\"usb describe\",\"usb axes\",\"ffb status\",\"capture usb 1..10\",\"STOP\"]}"); break;
    case ConsoleVerb::Version:
      std::snprintf(data,sizeof(data),"{\"profile\":\"usb_passive\",\"target\":\"esp32s3\",\"radio\":false,\"ffb_allowed\":false}"); break;
    case ConsoleVerb::Status:
    case ConsoleVerb::Health:
    case ConsoleVerb::FfbStatus:
      std::snprintf(data,sizeof(data),"{\"connected\":%s,\"epoch\":%lu,\"error\":%u,\"service\":%s,\"capturing\":%s,\"queue_depth\":%u,\"capture_dropped\":%lu,\"ffb_allowed\":false,\"radio\":false}",
        t.connected()?"true":"false",static_cast<unsigned long>(t.epoch()),static_cast<unsigned>(t.error()),
        service_?"true":"false",t.capturing()?"true":"false",static_cast<unsigned>(t.depth()),static_cast<unsigned long>(t.dropped())); break;
    case ConsoleVerb::UsbDescribe:
    case ConsoleVerb::UsbAxes:
    case ConsoleVerb::Capture:
      if (!service_) { code="WRONG_STATE"; break; }
      if (!t.connected() || !t.descriptor_size()) { code="NOT_HEALTHY"; break; }
      if (c.verb==ConsoleVerb::Capture) {
        auto args=std::get_if<CaptureArgs>(&c.args);
        if (!args || args->channel!=CaptureChannel::Usb || args->seconds<1 || args->seconds>10) { code="BAD_ARG"; break; }
        if (t.capture(args->seconds,now)!=Error::None) code="BUSY";
      } else if (c.verb==ConsoleVerb::UsbDescribe) {
        char raw[kDescriptorBytes*2+1]; hex(t.descriptor().data(),t.descriptor_size(),raw);
        const auto& i=t.interface();
        std::snprintf(data,sizeof(data),"{\"vid\":%u,\"pid\":%u,\"interface\":%u,\"endpoint_in\":%u,\"packet_bytes\":%u,\"epoch\":%lu,\"report_descriptor_hex\":\"%s\"}",
          i.vid,i.pid,i.number,i.endpoint,i.packet_bytes,static_cast<unsigned long>(t.epoch()),raw);
      } else {
        const auto& r=t.latest(); char raw[kReportBytes*2+1]; hex(r.bytes.data(),r.size,raw);
        std::snprintf(data,sizeof(data),"{\"raw_valid\":%s,\"axes_valid\":false,\"buttons_valid\":false,\"normalized\":null,\"epoch\":%lu,\"local_ms\":%lu,\"raw_hex\":\"%s\"}",
          r.valid?"true":"false",static_cast<unsigned long>(t.epoch()),static_cast<unsigned long>(r.local_ms),raw);
      }
      break;
    default: code="NOT_QUALIFIED"; break;
  }
  std::snprintf(out,n,"{\"kind\":\"response\",\"req_id\":%lu,\"status\":\"%s\",\"code\":\"%s\",\"data\":%s}\n",
    static_cast<unsigned long>(c.request_id),std::strcmp(code,"OK")==0?"OK":"ERR",code,std::strcmp(code,"OK")==0?data:"null");
}
} // namespace rc::usb

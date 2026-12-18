#include "usb_transport.hpp"
#include <algorithm>

namespace rc::usb {
static std::uint16_t le16(const std::uint8_t* p) { return p[0] | (std::uint16_t(p[1])<<8); }
Error select_interface(std::uint16_t vid, std::uint16_t pid, const std::uint8_t* c,
                       std::size_t n, Interface& output) {
  output={};
  if (vid!=0x046d || pid!=0xc29b) return Error::Identity;
  if (!c || n<9 || n>kDescriptorBytes || c[0]!=9 || c[1]!=2 || le16(c+2)!=n)
    return Error::Descriptor;
  Interface selected{}, current{};
  unsigned matches=0, endpoints=0, expected=0, inputs=0;
  bool candidate=false, hid=false;
  auto finish=[&]() {
    if (!candidate) return true;
    if (!hid || inputs!=1 || endpoints!=expected || !current.descriptor_bytes) return false;
    selected=current; ++matches; return true;
  };
  for (std::size_t p=9;p<n;) {
    if (n-p<2 || c[p]<2 || c[p]>n-p) return Error::Descriptor;
    auto d=c+p;
    if (d[1]==4) {
      if (!finish() || d[0]!=9) return Error::Interface;
      current={}; current.number=d[2]; endpoints=inputs=0; expected=d[4]; hid=false;
      candidate=d[3]==0 && d[5]==3 && d[6]==0 && d[7]==0;
    } else if (candidate && d[1]==0x21) {
      if (hid || d[0]<9 || d[5]!=1 || d[6]!=0x22 || d[0]!=9) return Error::Descriptor;
      current.descriptor_bytes=le16(d+7); hid=true;
      if (!current.descriptor_bytes || current.descriptor_bytes>kDescriptorBytes) return Error::Length;
    } else if (candidate && d[1]==5) {
      if (d[0]!=7 || (d[2]&0x70) || !(d[2]&0x0f) || d[3]!=3 ||
          !le16(d+4) || le16(d+4)>kReportBytes || !d[6]) return Error::Interface;
      ++endpoints;
      if (d[2]&0x80) {
        ++inputs; current.endpoint=d[2]; current.packet_bytes=le16(d+4); current.interval=d[6];
      }
    }
    p+=d[0];
  }
  if (!finish() || matches!=1) return Error::Interface;
  output=selected; output.vid=vid; output.pid=pid; return Error::None;
}
Error Transport::attach(const Interface& i) {
  if (connected_) return Error::Busy;
  disconnect();
  if (!i.packet_bytes || i.packet_bytes>kReportBytes || !i.descriptor_bytes ||
      i.descriptor_bytes>kDescriptorBytes || !(i.endpoint&0x80) ||
      (i.endpoint&0x70) || !(i.endpoint&15) || !i.interval) return error_=Error::Interface;
  interface_=i; connected_=true; error_=Error::None; return Error::None;
}
void Transport::disconnect() {
  stop_capture();
  connected_=false; latest_={}; descriptor_={}; descriptor_size_=0; interface_={};
  ++epoch_; if (!epoch_) ++epoch_;
  error_=Error::Gone;
}
void Transport::fail(Error e) { disconnect(); error_=e; }
Error Transport::set_descriptor(std::uint32_t epoch, const std::uint8_t* bytes, std::size_t n) {
  if (!connected_ || epoch!=epoch_) return Error::Stale;
  if (!bytes || n!=interface_.descriptor_bytes) { fail(Error::Descriptor); return Error::Descriptor; }
  std::copy_n(bytes,n,descriptor_.begin()); descriptor_size_=n; return Error::None;
}
Error Transport::input(std::uint32_t epoch, const std::uint8_t* bytes, std::size_t n, std::uint32_t now) {
  if (!connected_ || epoch!=epoch_) return Error::Stale;
  if (!descriptor_size_ || !bytes || !n || n>interface_.packet_bytes) {
    fail(Error::Length); return Error::Length;
  }
  latest_={}; latest_.epoch=epoch_; latest_.local_ms=now; latest_.size=n; latest_.valid=true;
  std::copy_n(bytes,n,latest_.bytes.begin());
  tick(now);
  if (capturing_) {
    if (count_==kQueueSize) {
      ++dropped_;
      // Une perte de rapport interdit toute continuité implicite pour le futur
      // décodeur : invalider, purger et renouveler l'epoch, puis réénumérer.
      fail(Error::Busy); return Error::Busy;
    }
    queue_[(head_+count_)%kQueueSize]=latest_; ++count_;
    if (++captured_>=512) capturing_=false;
  }
  return Error::None;
}
Error Transport::capture(std::uint8_t seconds, std::uint32_t now) {
  if (seconds<1 || seconds>10) return Error::Length;
  if (!connected_ || !descriptor_size_) return Error::Gone;
  if (capturing_) return Error::Busy;
  stop_capture(); capture_start_=now; capture_duration_=seconds*1000u;
  captured_=0; dropped_=0; capturing_=true; return Error::None;
}
void Transport::tick(std::uint32_t now) {
  if (capturing_ && std::uint32_t(now-capture_start_)>=capture_duration_) capturing_=false;
}
void Transport::stop_capture() { capturing_=false; queue_={}; head_=count_=0; }
bool Transport::take_capture(Report& out) {
  out={}; if (!count_) return false;
  out=queue_[head_]; queue_[head_]={}; head_=(head_+1)%kQueueSize; --count_; return true;
}
} // namespace rc::usb

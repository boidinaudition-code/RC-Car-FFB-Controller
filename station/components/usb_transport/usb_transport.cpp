#include "usb_transport.hpp"
#include <algorithm>

namespace rc::usb {
static std::uint16_t le16(const std::uint8_t* p) { return p[0] | (std::uint16_t(p[1])<<8); }

// select_interface — accepte C294 (compat) ET C24F (natif).
//
// Mode C24F (natif) : validation HID complète (descripteur, endpoint IN, rapport HID).
// Mode C294 (compat) : validation allégée — interface HID de classe 3 suffisante.
//   L'endpoint OUT est détecté mais pas obligatoire ; descriptor_bytes peut être 0.
//   Utilisé pour l'identification bcdDevice et la bascule de mode.
Error select_interface(std::uint16_t vid, std::uint16_t pid, std::uint16_t bcd_device,
                       const std::uint8_t* c, std::size_t n, Interface& output) {
  output={};
  if (vid!=kVendorLogitech) return Error::Identity;
  if (pid!=kPidCompatLogitech && pid!=kPidG29Native) return Error::Identity;

  const bool compat = (pid==kPidCompatLogitech);
  // Profil natif observé sur le G29 du banc (bcdDevice 0x6400 et 0x6401).
  const bool observed_g29 = !compat && (bcd_device==0x6400 || bcd_device==0x6401);

  if (!c || n<9 || n>kDescriptorBytes || c[0]!=9 || c[1]!=2 || le16(c+2)!=n)
    return Error::Descriptor;

  Interface selected{}, current{};
  unsigned matches=0, endpoints=0, expected=0, inputs=0;
  bool candidate=false, hid=false;

  auto finish=[&]() -> bool {
    if (!candidate) return true;
    if (compat) {
      // Mode compat : accepte interface HID avec au moins 1 endpoint IN.
      // Le HID descriptor (0x21) est optionnel en compat — le G29 en C294
      // peut présenter une interface sans rapport HID explicite.
      if (inputs<1) return false;
      selected=current; ++matches; return true;
    }
    // Mode natif : validation complète (1 IN, counts corrects, rapport HID requis).
    if (!hid || inputs!=1 || endpoints!=expected || !current.descriptor_bytes) return false;
    if (observed_g29 && (current.number!=0 || current.endpoint!=0x81 ||
        current.packet_bytes!=16 || !current.has_out || current.out_endpoint!=0x01 ||
        current.out_packet_bytes!=64 || current.descriptor_bytes!=123 || current.interval!=2)) return false;
    selected=current; ++matches; return true;
  };

  for (std::size_t p=9;p<n;) {
    if (n-p<2 || c[p]<2 || c[p]>n-p) return Error::Descriptor;
    auto d=c+p;
    if (d[1]==4) { // Interface descriptor
      if (!finish() || d[0]!=9) return Error::Interface;
      current={}; current.number=d[2]; endpoints=inputs=0; expected=d[4]; hid=false;
      // Classe HID = 3, sous-classe 0, protocole 0, alt-setting 0.
      candidate=(d[3]==0 && d[5]==3 && d[6]==0 && d[7]==0 &&
                 (!observed_g29 || d[2]==0));
    } else if (candidate && d[1]==0x21) { // HID descriptor
      if (hid || d[0]<9 || d[5]!=1 || d[6]!=0x22 || d[0]!=9) return Error::Descriptor;
      current.descriptor_bytes=le16(d+7); hid=true;
      if (!compat && (!current.descriptor_bytes || current.descriptor_bytes>kDescriptorBytes))
        return Error::Length;
    } else if (candidate && d[1]==5) { // Endpoint descriptor
      if (d[0]!=7 || (d[2]&0x70) || !(d[2]&0x0f) || d[3]!=3 ||
          !le16(d+4) || le16(d+4)>kReportBytes || !d[6]) {
        if (!compat) return Error::Interface;
        // Mode compat : endpoint malformé ignoré plutôt que fatal.
        ++endpoints; p+=d[0]; continue;
      }
      ++endpoints;
      if (d[2]&0x80) { // IN endpoint
        ++inputs; current.endpoint=d[2]; current.packet_bytes=le16(d+4); current.interval=d[6];
      } else { // OUT endpoint
        current.has_out=true; current.out_endpoint=d[2]; current.out_packet_bytes=le16(d+4);
      }
    }
    p+=d[0];
  }
  if (!finish() || matches!=1) return Error::Interface;
  output=selected;
  output.vid=vid; output.pid=pid; output.bcd_device=bcd_device; output.compat_mode=compat;
  return Error::None;
}

Error Transport::attach(const Interface& i) {
  if (connected_) return Error::Busy;
  disconnect();
  // En mode compat (C294), packet_bytes peut être 0 (pas encore de descripteur complet).
  if (!i.compat_mode) {
    if (!i.packet_bytes || i.packet_bytes>kReportBytes || !i.descriptor_bytes ||
        i.descriptor_bytes>kDescriptorBytes || !(i.endpoint&0x80) ||
        (i.endpoint&0x70) || !(i.endpoint&15) || !i.interval) return error_=Error::Interface;
  } else {
    // Mode compat : seule contrainte minimale — au moins le vid/pid.
    if (i.vid!=kVendorLogitech || i.pid!=kPidCompatLogitech) return error_=Error::Identity;
  }
  interface_=i; connected_=true; error_=Error::None;
  hid_clear();
  return Error::None;
}
void Transport::disconnect() {
  stop_capture();
  hid_clear();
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
  
  // Pousser l'événement HID dans la file (mode natif uniquement)
  if (!interface_.compat_mode) {
    push_hid_event(bytes, n, now, epoch);
  }

  if (capturing_) {
    if (count_==kQueueSize) {
      ++dropped_;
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

void Transport::hid_clear() {
  std::lock_guard<std::mutex> lk(hid_mutex_);
  hid_head_ = 0;
  hid_count_ = 0;
  prev_hid_buttons_ = 0;
  hid_events_.fill(HidEvent{});
}

void Transport::push_hid_event(const std::uint8_t* bytes, std::size_t n, std::uint32_t now, std::uint32_t ep) {
  if (n > 16) n = 16;  // borne pour G29 natif
  std::lock_guard<std::mutex> lk(hid_mutex_);
  ++hid_received_;

  // Détecter fronts montants crans molette (bits 21=horaire, 22=antihoraire dans word0 >> 4)
  if (n >= 4) {
    const std::uint32_t word0 =
        static_cast<std::uint32_t>(bytes[0]) |
        (static_cast<std::uint32_t>(bytes[1]) << 8) |
        (static_cast<std::uint32_t>(bytes[2]) << 16) |
        (static_cast<std::uint32_t>(bytes[3]) << 24);
    const std::uint32_t buttons_mask = (word0 >> 4) & 0x01FFFFFFu;
    constexpr std::uint32_t kCwBit = (1u << 21);
    constexpr std::uint32_t kCcwBit = (1u << 22);
    if ((buttons_mask & kCwBit) != 0 && (prev_hid_buttons_ & kCwBit) == 0) {
      ++hid_cw_ticks_;
    }
    if ((buttons_mask & kCcwBit) != 0 && (prev_hid_buttons_ & kCcwBit) == 0) {
      ++hid_ccw_ticks_;
    }
    prev_hid_buttons_ = buttons_mask;
  }

  if (hid_count_ == kHidEventQueueSize) {
    ++hid_dropped_;
    return;  // débordement (compteur incrémenté)
  }
  auto& ev = hid_events_[(hid_head_ + hid_count_) % kHidEventQueueSize];
  std::copy_n(bytes, n, ev.data.begin());
  ev.size = n;
  ev.timestamp_ms = now;
  ev.epoch = ep;
  ++hid_count_;
  if (hid_count_ > hid_max_occupancy_) hid_max_occupancy_ = hid_count_;
}

bool Transport::pop_hid_event(HidEvent& out) {
  std::lock_guard<std::mutex> lk(hid_mutex_);
  if (hid_count_ == 0) return false;
  out = hid_events_[hid_head_];
  hid_events_[hid_head_] = {};
  hid_head_ = (hid_head_ + 1) % kHidEventQueueSize;
  --hid_count_;
  ++hid_consumed_;
  return true;
}

} // namespace rc::usb

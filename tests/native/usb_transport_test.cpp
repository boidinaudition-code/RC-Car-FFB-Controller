#include "usb_transport.hpp"
#include "usb_diagnostic.hpp"
#include <cstring>
#include <cassert>
#include <vector>
#include <string>
using namespace rc::usb;
// Synthétique : aucune identité d'interface attestée par matériel.
static std::vector<std::uint8_t> config() {
  return {9,2,34,0,1,1,0,0x80,50,
          9,4,3,0,1,3,0,0,0, 9,0x21,0x11,1,0,1,0x22,4,0,
          7,5,0x81,3,8,0,10};
}
int main() {
  // Configuration physique G29 046D:C24F, bcdDevice 6401, capture du 19/12/2026.
  {
    const std::vector<std::uint8_t> real{
      0x09, 0x02, 0x42, 0x00, 0x02, 0x01, 0x04, 0x80, 0x64, 0x09, 0x04, 0x00, 0x00, 0x02, 0x03, 0x00, 0x00, 0x00, 0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22, 0x7b, 0x00, 0x07, 0x05, 0x81, 0x03, 0x10, 0x00, 0x02, 0x07, 0x05, 0x01, 0x03, 0x40, 0x00, 0x02, 0x09, 0x04, 0x01, 0x00, 0x01, 0x03, 0x00, 0x00, 0x00, 0x09, 0x21, 0x11, 0x01, 0x00, 0x01, 0x22, 0x36, 0x00, 0x07, 0x05, 0x82, 0x03, 0x14, 0x00, 0x02
    };
    Interface g{};
    for (auto rev : {0x6400, 0x6401}) {
      assert(select_interface(0x046d,0xc24f,rev,real.data(),real.size(),g)==Error::None);
      assert(g.number==0 && g.endpoint==0x81 && g.packet_bytes==16);
      assert(g.has_out && g.out_endpoint==0x01 && g.out_packet_bytes==64);
      assert(g.descriptor_bytes==123 && g.interval==2 && !g.compat_mode);
    }
    assert(select_interface(0x046d,0xc24f,0x6402,real.data(),real.size(),g)==Error::Interface);
    auto malformed=real;
    malformed[29]=0x83; // mauvais endpoint IN de l'interface 0
    assert(select_interface(0x046d,0xc24f,0x6401,malformed.data(),malformed.size(),g)==Error::Interface);
    malformed=real; malformed[25]=0x7a; // longueur du rapport HID incorrecte
    assert(select_interface(0x046d,0xc24f,0x6401,malformed.data(),malformed.size(),g)==Error::Interface);
    assert(select_interface(0x046d,0xc24f,0x6401,real.data(),real.size()-1,g)==Error::Descriptor);
  }
  auto c=config(); Interface i{};
  assert(select_interface(0x046d,0xc24f,c.data(),c.size(),i)==Error::None);
  assert(i.number==3 && i.endpoint==0x81 && i.packet_bytes==8 && i.descriptor_bytes==4);
  assert(select_interface(0x046d,0xc29b,c.data(),c.size(),i)==Error::Identity);  // G27 rejected
  // C294 est maintenant accepté comme mode compat (G29 démarre en C294)
  assert(select_interface(0x046d,0xc294,c.data(),c.size(),i)==Error::None);
  assert(i.compat_mode && i.pid==0xc294);
  assert(select_interface(0x1234,0xc24f,c.data(),c.size(),i)==Error::Identity);
  c[14]=1;
  assert(select_interface(0x046d,0xc24f,c.data(),c.size(),i)==Error::Interface);
  c=config();
  assert(select_interface(0x046d,0xc24f,c.data(),c.size(),i)==Error::None);
  Transport t;
  assert(t.attach(i)==Error::None);
  const auto epoch=t.epoch();
  const std::uint8_t descriptor[]{0x05,1,0x09,4}, report[]{1,2,3,4};
  assert(t.set_descriptor(epoch,descriptor,4)==Error::None);
  assert(t.connected() && !t.try_output(report,4));
  assert(t.input(epoch,report,4,42)==Error::None);
  assert(t.latest().valid && t.latest().local_ms==42 && t.latest().bytes[0]==1);
  t.disconnect();
  assert(!t.latest().valid && !t.connected() && t.descriptor_size()==0);
  assert(t.input(epoch,report,4,43)==Error::Stale);
  assert(t.attach(i)==Error::None && t.epoch()!=epoch);
  assert(!t.latest().valid);
  assert(t.set_descriptor(epoch,descriptor,4)==Error::Stale);
  assert(t.set_descriptor(t.epoch(),descriptor,4)==Error::None);
  assert(t.input(t.epoch(),report,4,45)==Error::None);
  // Un transfert de longueur invalide retire aussi toute entrée précédente.
  for (const std::size_t n : {0u, 9u}) {
    const std::uint8_t payload[9]{}; // MPS synthétique : 8
    const auto old=t.epoch();
    assert(t.capture(1,45)==Error::None);
    assert(t.input(old,report,4,46)==Error::None);
    assert(t.input(old,payload,n,47)==Error::Length);
    assert(!t.connected() && !t.latest().valid && t.depth()==0 && t.descriptor_size()==0);
    assert(t.epoch()!=old && t.input(old,report,4,48)==Error::Stale);
    assert(t.attach(i)==Error::None);
    assert(t.set_descriptor(t.epoch(),descriptor,4)==Error::None);
  }
  t.fail(Error::Io);
  assert(!t.latest().valid && !t.connected() && t.error()==Error::Io);
  assert(t.attach(i)==Error::None);
  assert(t.set_descriptor(t.epoch(),descriptor,4)==Error::None);
  assert(t.capture(0,100)==Error::Length && t.capture(11,100)==Error::Length);
  assert(t.capture(1,0xfffffff0u)==Error::None);
  for (std::size_t k=0;k<kQueueSize;++k) assert(t.input(t.epoch(),report,4,0xfffffff1u)==Error::None);
  const auto overflow_epoch=t.epoch();
  assert(t.input(overflow_epoch,report,4,0xfffffff1u)==Error::Busy);
  assert(t.depth()==0 && t.dropped()==1 && !t.connected() && !t.latest().valid && t.epoch()!=overflow_epoch);
  Report r{}; assert(!t.take_capture(r));
  assert(t.attach(i)==Error::None); t.set_descriptor(t.epoch(),descriptor,4);
  assert(t.capture(1,0xfffffff0u)==Error::None);
  assert(t.input(t.epoch(),report,4,0xfffffff1u)==Error::None);
  assert(t.take_capture(r) && r.epoch==t.epoch() && r.valid);
  t.tick(984); // 1000 ms, wrap inclusif
  assert(!t.capturing());
  assert(t.capture(10,1000)==Error::None);
  assert(t.input(t.epoch(),report,4,1001)==Error::None);
  t.stop_capture(); assert(!t.capturing() && !t.take_capture(r));
  assert(t.capture(1,2000)==Error::None);
  assert(t.input(t.epoch(),report,4,3000)==Error::None);
  assert(!t.capturing() && !t.take_capture(r));
  assert(t.capture(10,4000)==Error::None);
  t.input(t.epoch(),report,4,4001); t.disconnect();
  assert(!t.capturing() && t.depth()==0);
  assert(!t.try_output(report,4));
  PassiveParser parser;
  auto feed=[&](const char* s, std::uint32_t now) { parser.feed({reinterpret_cast<const std::uint8_t*>(s),std::strlen(s)},now); };
  feed("1 usb describe\r\n",0);
  auto cmd=parser.take_command(); assert(cmd && cmd->request_id==1 && cmd->verb==rc::contracts::ConsoleVerb::UsbDescribe);
  feed("2 status\nSTOP\n",1);
  assert(parser.take_stop()); assert(parser.take_command());
  feed("01 status\n",2); assert(!parser.take_command());
  feed("3 bench prepare ffb positive\n",3); assert(!parser.take_command());
  feed("4 status",4); feed("\n5 health\n",254);
  cmd=parser.take_command(); assert(cmd && cmd->request_id==5);
  std::string too_long(129,'x'); too_long+="STOP\n6 status\n";
  feed(too_long.c_str(),255); assert(!parser.take_stop()); assert(parser.take_command()->request_id==6);
  Diagnostic diagnostic;
  char out[2304]{};
  diagnostic.handle({7,rc::contracts::ConsoleVerb::UsbDescribe,{}},t,0,out,sizeof(out));
  assert(std::strstr(out,"WRONG_STATE"));
  diagnostic.handle({8,rc::contracts::ConsoleVerb::ServiceEnterIsolated,{}},t,0,out,sizeof(out));
  assert(diagnostic.service());
  diagnostic.handle({9,rc::contracts::ConsoleVerb::BenchPrepare,{}},t,0,out,sizeof(out));
  assert(std::strstr(out,"NOT_QUALIFIED"));
  assert(t.attach(i)==Error::None); t.set_descriptor(t.epoch(),descriptor,4);
  diagnostic.handle({10,rc::contracts::ConsoleVerb::UsbDescribe,{}},t,0,out,sizeof(out));
  assert(std::strstr(out,"05010904") && std::strstr(out,"\"interface\":3"));
  diagnostic.handle({11,rc::contracts::ConsoleVerb::Capture,rc::contracts::CaptureArgs{rc::contracts::CaptureChannel::Usb,1}},t,0,out,sizeof(out));
  assert(t.capturing()); diagnostic.stop(t); assert(!t.capturing());
  diagnostic.handle({12,rc::contracts::ConsoleVerb::ServiceExit,{}},t,0,out,sizeof(out));
  assert(!diagnostic.service());
  // Refus fail-closed des configurations tronquées, ambiguës ou endpoints invalides.
  for (std::size_t n=0;n<c.size();++n) {
    Interface invalid{};
    assert(select_interface(0x046d,0xc24f,c.data(),n,invalid)!=Error::None);
    assert(invalid.packet_bytes==0);
  }
  auto bad=config(); bad[9]=0;
  assert(select_interface(0x046d,0xc24f,bad.data(),bad.size(),i)==Error::Descriptor);
  bad=config(); bad[29]=0x82; bad[31]=65;
  assert(select_interface(0x046d,0xc24f,bad.data(),bad.size(),i)!=Error::None);
  bad=config(); bad.insert(bad.end(),c.begin()+9,c.end()); bad[2]=static_cast<std::uint8_t>(bad.size());
  assert(select_interface(0x046d,0xc24f,bad.data(),bad.size(),i)==Error::Interface);
  bad=config(); assert(select_interface(0x046d,0xc24f,bad.data(),bad.size(),i)==Error::None);
  assert(t.capture(1,0)==Error::None); // ici périphérique toujours connecté
  t.stop_capture();
  assert(t.capture(10,0)==Error::None);
  for (unsigned k=0;k<512;++k) { t.input(t.epoch(),report,4,k); t.take_capture(r); }
  assert(!t.capturing() && t.capture_limit_reached());
  // Déconnexion dans une file pleine = purge, même sans consommateur.
  t.capture(10,1000);
  for (unsigned k=0;k<20;++k) t.input(t.epoch(),report,4,1001);
  t.disconnect(); assert(!t.take_capture(r) && !t.latest().valid);
  i.descriptor_bytes=kDescriptorBytes;
  assert(t.attach(i)==Error::None);
  std::array<std::uint8_t,kDescriptorBytes> maximum{};
  assert(t.set_descriptor(t.epoch(),maximum.data(),maximum.size())==Error::None);
  diagnostic.handle({13,rc::contracts::ConsoleVerb::ServiceEnterIsolated,{}},t,0,out,sizeof(out));
  char large[2560];
  diagnostic.handle({14,rc::contracts::ConsoleVerb::UsbDescribe,{}},t,0,large,sizeof(large));
  assert(std::strlen(large)<sizeof(large)-1 && std::strstr(large,"\"status\":\"OK\""));
  assert(std::string(large).substr(std::strlen(large)-3)=="}}\n");
  std::puts(large); // JSON réellement produit, vérifiable par le test Python.

// ── Tests mode compatible (C294) ─────────────────────────────────────────
{
  // Config C294 : interface HID de classe 3 avec un endpoint IN uniquement.
  std::vector<std::uint8_t> cc{
    9,2,25,0,1,1,0,0x80,50,  // config desc (25 total bytes)
    9,4,0,0,1,3,0,0,0,       // interface desc : class=3, subclass=0, protocol=0
    7,5,0x81,3,8,0,10         // endpoint IN 0x81, interrupt, 8 bytes, interval 10
  };
  cc[2]=static_cast<uint8_t>(cc.size()); cc[3]=0; // fix wTotalLength
  Interface ic{};
  // C294 accepté en mode compat (bcdDevice=kBcdDeviceG29Compat)
  assert(select_interface(0x046d,kPidCompatLogitech,kBcdDeviceG29Compat,
                          cc.data(),cc.size(),ic)==Error::None);
  assert(ic.compat_mode && ic.pid==kPidCompatLogitech);
  assert(ic.bcd_device==kBcdDeviceG29Compat);
  assert(!ic.has_out); // pas d'OUT dans ce descripteur
  // C294 avec bcdDevice inconnu : toujours accepté (ID pas forcé ici)
  assert(select_interface(0x046d,kPidCompatLogitech,0x1234,
                          cc.data(),cc.size(),ic)==Error::None);
  assert(ic.compat_mode && ic.bcd_device==0x1234);
  // C24F est rejeté comme Identity si compat_mode inattendu — non : C24F avec ce descripteur?
  // Le descripteur compat (sans HID descriptor_bytes) doit être rejeté en mode natif.
  Interface in2{};
  auto e=select_interface(0x046d,kPidG29Native,0,cc.data(),cc.size(),in2);
  assert(e==Error::Interface); // C24F sans rapport HID est invalide
  // Compat avec OUT endpoint
  std::vector<std::uint8_t> cc_out{
    9,2,32,0,1,1,0,0x80,50,
    9,4,0,0,2,3,0,0,0,
    7,5,0x81,3,8,0,10,  // IN
    7,5,0x01,3,8,0,10   // OUT (endpoint 0x01)
  };
  cc_out[2]=static_cast<uint8_t>(cc_out.size()); cc_out[3]=0;
  Interface ic_out{};
  assert(select_interface(0x046d,kPidCompatLogitech,kBcdDeviceG29Compat,
                          cc_out.data(),cc_out.size(),ic_out)==Error::None);
  assert(ic_out.compat_mode && ic_out.has_out);
  assert(ic_out.out_endpoint==0x01);
  // Transport::attach en mode compat
  Transport tc;
  assert(tc.attach(ic)==Error::None);
  assert(tc.connected() && tc.compat_mode());
  tc.disconnect(); assert(!tc.connected() && !tc.compat_mode());
}

}

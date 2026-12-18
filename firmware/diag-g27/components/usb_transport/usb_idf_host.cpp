#include "usb_idf_host.hpp"
#include <cstring>

namespace rc::usb {
esp_err_t IdfHost::start() {
  // IDF alloue ces buffers DMA en RAM interne ; jamais de malloc PSRAM applicatif.
  auto e=usb_host_transfer_alloc(kDescriptorBytes+8,0,&control_);
  if (e!=ESP_OK) return e;
  e=usb_host_transfer_alloc(kReportBytes,0,&input_);
  if (e!=ESP_OK) return e;
  control_->context=input_->context=this;
  control_->callback=input_->callback=completed;
  usb_host_client_config_t config{};
  config.is_synchronous=false; config.max_num_event_msg=kQueueSize;
  config.async.client_event_callback=event; config.async.callback_arg=this;
  return usb_host_client_register(&config,&client_);
}
void IdfHost::event(const usb_host_client_event_msg_t* e,void* arg) {
  auto& h=*static_cast<IdfHost*>(arg);
  if (e->event==USB_HOST_CLIENT_EVENT_NEW_DEV) {
    // Un seul volant actif ; conserver une réénumération arrivée avant le
    // drainage de l'ancien périphérique. Aucune ouverture concurrente.
    if (!h.retired_ && !h.pending_address_) h.pending_address_=e->new_dev.address;
  } else if (e->event==USB_HOST_CLIENT_EVENT_DEV_GONE && e->dev_gone.dev_hdl==h.device_) {
    h.transport_.disconnect(); h.closing_=true; h.reading_=false;
  }
}
void IdfHost::fail(Error e) { transport_.fail(e); closing_=true; reading_=false; }
void IdfHost::open(std::uint8_t address) {
  observed_vid_=observed_pid_=0;
  if (usb_host_device_open(client_,address,&device_)!=ESP_OK) { fail(Error::Io); return; }
  const usb_device_desc_t* d=nullptr;
  const usb_config_desc_t* c=nullptr;
  if (usb_host_get_device_descriptor(device_,&d)!=ESP_OK ||
      usb_host_get_active_config_descriptor(device_,&c)!=ESP_OK || !d || !c) { fail(Error::Descriptor); return; }
  observed_vid_=d->idVendor; observed_pid_=d->idProduct;
  auto e=select_interface(d->idVendor,d->idProduct,reinterpret_cast<const std::uint8_t*>(c),c->wTotalLength,interface_);
  if (e!=Error::None) { fail(e); return; }
  if (usb_host_interface_claim(client_,device_,interface_.number,0)!=ESP_OK) { fail(Error::Interface); return; }
  claimed_=true;
  if (transport_.attach(interface_)!=Error::None) { fail(Error::Interface); return; }
  transfer_epoch_=transport_.epoch();
  // Seul contrôle applicatif : standard GET_DESCRIPTOR(report), interface-to-host.
  // Aucun SET_REPORT, changement de mode, idle/protocol ou endpoint OUT.
  auto* p=control_->data_buffer;
  const std::uint8_t setup[]{0x81,6,0,0x22,interface_.number,0,
    static_cast<std::uint8_t>(interface_.descriptor_bytes),static_cast<std::uint8_t>(interface_.descriptor_bytes>>8)};
  std::memcpy(p,setup,8);
  control_->device_handle=device_; control_->bEndpointAddress=0;
  const unsigned mps=d->bMaxPacketSize0;
  if (mps!=8 && mps!=16 && mps!=32 && mps!=64) { fail(Error::Descriptor); return; }
  // wLength reste exact ; la capacité DMA IN est arrondie au paquet EP0.
  control_->num_bytes=8+((interface_.descriptor_bytes+mps-1)/mps)*mps;
  control_->timeout_ms=1000;
  descriptor_started_=now_;
  if (usb_host_transfer_submit_control(client_,control_)!=ESP_OK) { fail(Error::Io); return; }
  ctrl_pending_=true;
}
void IdfHost::completed(usb_transfer_t* t) {
  auto& h=*static_cast<IdfHost*>(t->context);
  const bool control=t==h.control_;
  if (control) h.ctrl_pending_=false; else h.input_pending_=false;
  if (h.closing_) return;
  if (t->status!=USB_TRANSFER_STATUS_COMPLETED) { h.fail(Error::Io); return; }
  if (control) {
    if (t->actual_num_bytes!=8+h.interface_.descriptor_bytes ||
        h.transport_.set_descriptor(h.transfer_epoch_,t->data_buffer+8,t->actual_num_bytes-8)!=Error::None) {
      h.fail(Error::Descriptor); return;
    }
    h.reading_=true;
  } else {
    if (t->actual_num_bytes<0) { h.fail(Error::Length); return; }
    const auto error=h.transport_.input(h.transfer_epoch_,t->data_buffer,static_cast<std::size_t>(t->actual_num_bytes),h.now_);
    if (error!=Error::None) {
      // Le noyau a déjà invalidé/purgé après une perte de file : conserver
      // sa cause et son nouvel epoch, sans réactiver ni masquer le défaut.
      if (h.transport_.connected()) h.fail(error);
      h.closing_=true; h.reading_=false;
    }
  }
}
void IdfHost::close_if_drained() {
  if (!closing_) return;
  if (input_pending_ && !flushed_) {
    // Pas de clear/retry implicite après STALL. Drainage avant release.
    if (usb_host_endpoint_halt(device_,interface_.endpoint)==ESP_OK &&
        usb_host_endpoint_flush(device_,interface_.endpoint)==ESP_OK) flushed_=true;
  }
  // EP0 ne dispose pas de cancellation publique IDF 5.4.2. En cas de timeout,
  // quarantaine jusqu'au callback/retrait : ne pas fermer ni réutiliser son buffer.
  if (ctrl_pending_ || input_pending_) return;
  if (claimed_) {
    if (usb_host_interface_release(client_,device_,interface_.number)!=ESP_OK) return;
    claimed_=false;
  }
  if (device_ && usb_host_device_close(client_,device_)!=ESP_OK) return;
  device_=nullptr; interface_={}; closing_=flushed_=false;
}
void IdfHost::step(std::uint32_t now) {
  now_=now;
  // L'échéance inclusive gagne sur un callback livré par la pompe à ce tick.
  // Invalider sans libérer EP0 : completed() drainera sans publier si closing_.
  if (ctrl_pending_ && !closing_ && std::uint32_t(now-descriptor_started_)>=1000) fail(Error::Io);
  auto e=usb_host_client_handle_events(client_,0);
  if (e!=ESP_OK && e!=ESP_ERR_TIMEOUT && !retired_) abort();
  transport_.tick(now);
  close_if_drained();
  if (!device_ && !closing_ && pending_address_) {
    auto address=pending_address_; pending_address_=0; open(address); close_if_drained();
  }
  if (reading_ && !closing_ && !input_pending_) {
    input_->device_handle=device_; input_->bEndpointAddress=interface_.endpoint;
    input_->num_bytes=interface_.packet_bytes;
    if (usb_host_transfer_submit(input_)!=ESP_OK) { fail(Error::Io); close_if_drained(); }
    else input_pending_=true;
  }
}
} // namespace rc::usb

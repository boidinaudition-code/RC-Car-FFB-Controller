#pragma once
#ifdef G29_FFB_SUPERVISED_V4
#include "pulse4.hpp"
#endif
#include "usb_transport.hpp"
#ifdef RC_PROTOTYPE
#include "prototype_ffb.hpp"
#endif
#include "usb/usb_host.h"

namespace rc::usb {

// Un client/un périphérique ; IN, EP0 et OUT FFB distincts en profil banc.
// Ne jamais libérer/fermer avant retour de tous les callbacks en vol.
class IdfHost {
 public:
  explicit IdfHost(Transport& transport) : transport_(transport) {}
  esp_err_t start();
  void step(std::uint32_t now_ms);
  void abort() { retired_=true; pending_address_=0; fail(Error::Io); }

  // Accesseurs diagnostic.
  std::uint16_t observed_vid() const { return observed_vid_; }
  std::uint16_t observed_pid() const { return observed_pid_; }
  std::uint16_t observed_bcd_device() const { return observed_bcd_device_; }
  ModeSwitchState mode_switch_state() const { return switch_state_; }
  unsigned mode_switch_attempts() const { return switch_attempts_; }
  bool expected_reconnect() const { return expected_reconnect_; }

  // Déclenche la bascule compat→natif.
  // Pré-conditions : service_mode actif, périphérique connecté en C294, tentative < 1.
  // Retourne false si les pré-conditions ne sont pas satisfaites.
  bool start_mode_switch();
  bool try_auto_mode_switch();
  bool request_set_idle(std::uint8_t duration_units);
  bool request_get_report();
  // Explicit bench-only request, serviced by USB task.
#ifdef G29_FFB_SUPERVISED_V4
  Pulse4 pulse;
  bool arm_native(unsigned now) {
#ifdef G29_FFB_DRIVE_V5
    (void)now; return false;
#else
    if (device_ || transport_.epoch() || boot_count_ || native_used || ffb_errors_ || ffb_state_) return false;
    native_used=native_wait=true; native_start=now; return true;
#endif
  }
  bool native_wait{},native_used{},native_live{},native_cancel{};
  unsigned native_start{};
  bool native_initialized() const {
    return native_live && !native_cancel && boot_epoch_ && boot_epoch_==transport_.epoch() && !stop_sequence_;
  }
  bool request4(int,unsigned,int,Pulse4::Settings settings={});
  bool safe4() const;
  void sample4(const std::uint8_t*);
  void tick4();
#endif
  bool ffb_request(int command, BenchSpring spring={});
#ifdef RC_G29_WATCHDOG
  WatchdogTrace wd_trace{};
#endif
#ifdef G29_FFB_SUPERVISED_V3
  bool bench_led(unsigned epoch,bool on);
  unsigned led_result_{};
#endif
  unsigned stop_epoch() const { return boot_epoch_; }
  unsigned boot_count() const { return boot_count_; }
  unsigned stop_sequence() const { return stop_sequence_; }
  unsigned ffb_state() const { return ffb_state_; }
  unsigned ffb_completed() const { return ffb_completed_; }
  unsigned ffb_errors() const { return ffb_errors_; }
  void enable_station_idle() { station_idle_=true; }
  unsigned get_accepted() const { return get_accepted_; }
  unsigned get_superseded() const { return get_superseded_; }
  unsigned get_invalid() const { return get_invalid_; }
  unsigned idle_result() const { return idle_result_; }
  unsigned get_report_result() const { return get_report_result_; }
  unsigned idle_attempts() const { return idle_attempts_; }
  unsigned get_report_attempts() const { return get_report_attempts_; }

 private:
  static void event(const usb_host_client_event_msg_t*,void*);
  static void completed(usb_transfer_t*);
  void open(std::uint8_t address);
  void fail(Error);
  void close_if_drained();
  // Envoi d'une commande de bascule via SET_REPORT (EP0) ou OUT endpoint.
  bool submit_switch_cmd(const std::uint8_t* payload, std::size_t len);

  unsigned stop_index() const {
#ifdef G29_FFB_SUPERVISED_V4
    // Stop the only known active effect first. On transfer faults try F5 first.
    if (native_live && (boot_epoch_ || ffb_state_==4) && (!pulse.played || ffb_state_==4)
        && ffb_stage_<2) return 1u-ffb_stage_;
    // A failed overlay transfer may still have reached the device. Try both stops.
    if (stop_sequence_ && pulse.overlay_sent && pulse.epoch==transfer_epoch_ && ffb_stage_<2)
      return (ffb_stop_failures_ & 1u)?1u-ffb_stage_:ffb_stage_;
    if (stop_sequence_ && pulse.settings.spring && pulse.played && (!pulse.overlay_sent || ffb_state_==4) &&
        pulse.epoch==transfer_epoch_ && ffb_stage_<2) return 1u-ffb_stage_;
#endif
    return ffb_stage_;
  }
  bool ffb_submit(const std::uint8_t* payload, bool stop_sequence=false);
  bool ffb_target() const;
  bool ffb_button_held_{};
  void ffb_buttons(const std::uint8_t* report);
  bool ffb_motion_safe() const;
  void ffb_stop(bool fault);
  void ffb_fault();
  bool ffb_out_recover();
  bool ffb_healthy() const;
  void ffb_tick();
#ifdef RC_PROTOTYPE
  void prototype_tick();
  bool prototype_ok() const;
  bool prototype_live_{};
  proto::Lease prototype_lease_{};
  proto::Packet prototype_packet_{};
#endif
  // 0 locked, 1 stopping, 2 ready, 3 effect, 4 fault.
#ifdef RC_G29_WATCHDOG
  enum class Wd { Idle, Fixed, Arm, Refresh, Observe, Disable, Restore
#ifdef RC_G29_LED_SILENCE
    , Drain, Led
#endif
  };
  Wd wd_=Wd::Idle;
  std::uint32_t wd_start_{};
  void wd_tick();
#endif
  bool session_stop_started_{};
  unsigned stop_sequence_{}, boot_epoch_{}, boot_count_{};
  unsigned ffb_state_{}, ffb_completed_{}, ffb_errors_{};
  bool ffb_pending_{}, ffb_stop_pending_{}, ffb_prepare_pending_{};
  unsigned ffb_stage_{}, ffb_stop_failures_{};
  bool ffb_tx_stop_{}, ffb_recover_{}, ffb_cancelled_{}, device_gone_{};
  BenchSpring spring_{};
  int last_error_{};
  int ffb_center_polarity_{}, ffb_level_{};
  std::uint32_t ffb_last_update_{}, ffb_retry_ms_{};
  usb_transfer_t* ffb_out_{};
  std::uint32_t ffb_started_{}, ffb_tx_started_{}, ffb_ready_ms_{};
  Transport& transport_;
  usb_host_client_handle_t client_{};
  usb_device_handle_t device_{};
  usb_transfer_t *control_{}, *input_{};
  Interface interface_{};
  std::uint32_t now_{}, descriptor_started_{}, transfer_epoch_{};
  std::uint8_t pending_address_{};
  std::uint16_t observed_vid_{}, observed_pid_{}, observed_bcd_device_{};
  bool claimed_{}, ctrl_pending_{}, input_pending_{}, reading_{}, closing_{}, flushed_{};
  bool retired_{};
  bool station_idle_{}, idle_auto_attempted_{};
  enum class HidControl { None, SetIdle, GetReport };
  HidControl hid_control_{HidControl::None};
  std::uint32_t hid_control_started_{};
  unsigned idle_result_{}, get_report_result_{}, idle_attempts_{}, get_report_attempts_{};
  unsigned ep0_mps_{64};
  std::uint32_t last_get_attempt_ms_{}, interrupt_generation_{}, get_start_generation_{};
  bool get_attempted_{};
  static constexpr std::uint32_t kPollMs=100;
  unsigned get_accepted_{}, get_superseded_{}, get_invalid_{};
  bool expected_reconnect_{};  // true si on attend une réénumération C24F après bascule

  // État de la bascule de mode.
  ModeSwitchState switch_state_{ModeSwitchState::Idle};
  std::uint32_t switch_started_{};   // timestamp du début de la tentative courante
  std::uint32_t delay_started_{};    // timestamp du début du délai inter-commandes
  unsigned switch_attempts_{};       // nombre de tentatives (anti-boucle infinie)
  bool switch_cmd_out_used_{};       // true = commande envoyée via OUT endpoint

  static constexpr std::uint32_t kSwitchDelayMs     =  50u;  // délai entre CMD1 et CMD2
  static constexpr std::uint32_t kReconnectTimeoutMs = 5000u; // attente C24F max
};
} // namespace rc::usb

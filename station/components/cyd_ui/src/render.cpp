#include "cyd_ui/render.hpp"

namespace rc::cyd_ui {
namespace {

using namespace contracts;

constexpr auto kStopBits = static_cast<std::uint32_t>(Fault::StopGt) |
                           static_cast<std::uint32_t>(Fault::StopNc);
constexpr unsigned kCarValid = 1u << 0;
constexpr unsigned kRadioOk = 1u << 1;
constexpr unsigned kFfbEnabled = 1u << 3;

constexpr std::array<std::string_view, 5> kTitles{
    "Conduite", "Rapides", "FFB avance", "Telemetrie", "Systeme"};

static_assert(kHeight % kStripeRows == 0);
static_assert(sizeof(StripeBuffer) == 5120);

std::string_view state_label(State state) {
  switch (state) {
    case State::Boot: return "INIT";
    case State::Disarmed: return "DESARME";
    case State::Armed: return "ARME";
    case State::Failsafe: return "FAILSAFE";
    case State::ArmPending: return "ARM ATT.";
    default: return kUnknown;
  }
}

Color state_color(State state) {
  switch (state) {
    case State::Armed: return kGreen;
    case State::Failsafe: return kRed;
    case State::Disarmed: return kCyan;
    case State::ArmPending: return kAmber;
    default: return kAmber;
  }
}

std::string_view reason_label(Reason reason) {
  switch (reason) {
    case Reason::Stop: return "Arret demande";
    case Reason::Link: return "Liaison perdue";
    case Reason::Usb: return "Defaut USB";
    case Reason::Imu: return "Defaut IMU";
    case Reason::Cyd: return "Defaut CYD";
    case Reason::Config: return "Config invalide";
    case Reason::PwmPower: return "Defaut PWM / alim";
    case Reason::Session: return "Session perdue";
    case Reason::NotDisarmed: return "Desarmer d'abord";
    case Reason::NotNeutral: return "Revenir au neutre";
    case Reason::NotDrivePage: return "Revenir a Conduite";
    case Reason::EditActive: return "Edition en cours";
    case Reason::NotCalibrated: return "Non calibre";
    case Reason::OutOfRange: return "Hors plage";
    case Reason::Unsupported: return "Non pris en charge";
    case Reason::SaveFailed: return "Echec sauvegarde";
    case Reason::FfbLocked: return "FFB verrouille";
    case Reason::ArmTimeout: return "Delai ARM depasse";
    case Reason::Busy: return "Occupe";
    case Reason::Internal: return "Defaut interne";
    case Reason::StartReleaseRequired: return "Relacher START";
    default: return kUnknown;
  }
}

void header_alert(Canvas& c, Color color, std::string_view label, bool is_demo) {
  c.fill(kHeader, color);
  c.text({8, 5, is_demo ? 236 : 304, 18}, label, kBackground, 2);
  if (is_demo) {
    c.fill({250, 4, 64, 20}, kBackground);
    c.text({256, 9, 54, 9}, "DEMO", kAmber);
  }
}

void fault_details(Canvas& c, const Snapshot& s, bool car_valid) {
  c.text({10, 98, 96, 9}, "Def. station", kMuted);
  c.text({110, 98, 98, 9}, integer(true, s.local_fault).view(), kWhite);
  c.text({10, 113, 96, 9}, "Def. vehicule", kMuted);
  c.text({110, 113, 98, 9}, integer(car_valid, s.car_fault).view(), kWhite);
}

bool draw_special(Canvas& c, SnapshotView input) {
  if (!input.snapshot) {
    header_alert(c, kAmber, "Station indisponible", input.is_demo);
    c.text({10, 52, 300, 18}, "Pas de snapshot frais", kWhite, 2);
    c.text({10, 82, 300, 18}, "Vehicule : --", kMuted, 2);
    c.fill(kFooter, kPanel);
    c.text({8, 224, 220, 9}, "Attente liaison UART v5...", kMuted);
    if (input.is_demo) c.text_right({232, 224, 80, 9}, "SIMULATION", kAmber);
    return true;
  }

  const auto& s = *input.snapshot;
  const bool linked = wire::radio_link_ok(s);
  const bool car_valid = linked && (s.validity & kCarValid);
  const bool stop = s.reason == Reason::Stop || (s.local_fault & kStopBits) ||
                    ((s.validity & kCarValid) && (s.car_fault & kStopBits));
  const bool failsafe = s.local_state == State::Failsafe ||
                        (car_valid && s.car_state == State::Failsafe);
  const bool lost = wire::known_link_loss(s) ||
      (!car_valid && (s.local_state == State::Armed || s.local_state == State::ArmPending));
  // The dashboard never grants permission. Keep the actual red state and
  // fault masks in the chrome during setup, including before radio pairing
  // for the two local G29 calibrations. STOP and link faults always win.
  const unsigned faults = s.local_fault | s.car_fault;
  constexpr unsigned setup_faults = unsigned(Fault::ImuInvalid) | unsigned(Fault::ConfigInvalid);
  const auto safe = [](State state) { return state == State::Disarmed || state == State::Failsafe; };
  const bool local_only = !car_valid && s.car_state == State::Unknown && !s.car_fault &&
      s.local_fault == unsigned(Fault::ConfigInvalid) && s.subpage != 5;
  const bool repair = failsafe && !stop && !lost && safe(s.local_state) &&
      (local_only || (car_valid && safe(s.car_state))) && faults && !(faults & ~setup_faults) &&
      s.operating_mode == OperatingMode::Normal && !(s.flags & (8u | 16u | 1024u | 4096u)) &&
      s.reason != Reason::PwmPower && s.reason != Reason::Cyd &&
      s.reason != Reason::Usb && s.reason != Reason::Internal;
  if (repair && s.ui_mode != unsigned(UiMode::Fault)) return false;

  if (stop || failsafe || lost || View{s, nullptr, input.is_demo, input.cyd_version}.mode() == UiMode::Fault) {
    header_alert(c, kRed, stop ? "STOP" : (failsafe ? "Defaut / FAILSAFE" : "Defaut"), input.is_demo);
    c.text({10, 48, 300, 18}, reason_label(stop ? Reason::Stop : s.reason), kWhite, 2);
    c.text({10, 76, 86, 9}, "Vehicule :", kMuted);
    c.text({100, 76, 138, 9}, !linked ? "Etat inconnu" : (car_valid ? state_label(s.car_state) : kUnknown), kWhite);
    fault_details(c, s, car_valid);
    c.text({10, 138, 300, 18}, (s.flags & kFfbEnabled) ? "FFB autorise signale" : "FFB non confirme", kWhite, 2);
    if (input.notice && input.notice->notice != ImuNotice::Unknown) {
      const std::string_view label =
          input.notice->notice == ImuNotice::SensorFault ? "Defaut capteur" : "Calibration obligatoire";
      c.text({10, 160, 300, 18}, label, kAmber);
    }
    if (repair)
      c.text({10, 184, 300, 9}, "Triangle puis gauche > Systeme > Calibration IMU", kAmber);
    else if (s.page == 5 && s.subpage == 5)
      c.text({10, 184, 300, 9}, "Calibration interrompue. Resultat inconnu.", kAmber);
    else
      c.text({10, 184, 300, 9}, "Apres resolution : rearmement manuel", kMuted);
    c.text({10, 202, 300, 9}, "Arret physique independant", kMuted);
    c.fill(kFooter, kPanel);
    c.text({8, 224, 210, 9}, "Etat securite prioritaire", kRed);
    if (input.is_demo) c.text_right({222, 224, 90, 9}, "SIMULATION", kAmber);
    return true;
  }

  if (s.operating_mode == OperatingMode::DegradedCyd) {
    header_alert(c, kAmber, "Mode degrade CYD", input.is_demo);
    c.text({10, 48, 300, 18}, "FFB OFF", kWhite, 2);
    c.text({10, 76, 86, 9}, "Vehicule :", kMuted);
    c.text({100, 76, 138, 9}, !linked ? "Etat inconnu" : (car_valid ? state_label(s.car_state) : kUnknown), kWhite);
    fault_details(c, s, car_valid);
    c.text({10, 135, 300, 9}, (s.flags & (1u << 5)) ? "Ecran retabli" : "CYD non confirme", kMuted);
    c.text({10, 154, 300, 18}, "SELECT : Desarmement", kWhite, 2);
    c.fill(kFooter, kPanel);
    if (input.is_demo) c.text_right({222, 224, 90, 9}, "SIMULATION", kAmber);
    return true;
  }

  return false;
}

void draw_chrome(Canvas& c, const View& view) {
  const auto& s = view.snapshot;
  const bool car_valid = wire::radio_link_ok(s) && (s.validity & kCarValid);

  c.fill(kHeader, kPanel);
  c.hline(0, kHeader.h, kWidth, kBorder);

  c.text({6, 9, 64, 9}, state_label(s.local_state), state_color(s.local_state));
  c.text({74, 9, 18, 9}, "V:", kMuted);
  c.text({92, 9, 64, 9},
         !car_valid ? kUnknown : (s.car_state == State::ArmPending ? "ARM ATT." : state_label(s.car_state)),
         car_valid ? state_color(s.car_state) : kMuted);
  // Keep room for the eight-character FFB status and ten-character page titles.
  c.text({160, 9, 40, 9}, (s.flags & kRadioOk) ? "RADIO" : "R-NOK",
         (s.flags & kRadioOk) ? kGreen : kAmber);
  const bool active=s.flags & kFfbEnabled;
  const bool stopping=s.reason==Reason::Busy && !s.subpage;
  const bool confirmed=(s.flags & (1u<<11)) && (s.flags&1) &&
      s.reason!=Reason::FfbLocked && s.reason!=Reason::Usb && !stopping;
  const bool vehicle = !view.is_demo && !(s.flags & (1u<<10)) && (car_valid || s.ffb_cap_permille);
  const bool locked = s.flags & (1u<<11);
  const auto ffb = vehicle ? (active ? "FFB ON" : s.reason==Reason::Usb ? "ERR USB" :
       locked ? "FFB OFF" : s.ffb_preference ? "FFB PRET" : "FFB ?") :
      (active ? "FFB ON" : s.reason==Reason::Usb ? "ERR USB" :
       stopping ? "STOP..." : confirmed ? "STOP OK" : "FFB ?");
  c.text({202, 9, 48, 9}, ffb, active || (!vehicle && !confirmed) ? kAmber : kMuted);

  if (view.is_demo) {
    c.fill({266, 4, 48, 20}, kPanelAlt);
    c.stroke_rect({266, 4, 48, 20}, kAmber, 1);
    c.text({272, 9, 36, 9}, "DEMO", kAmber);
  } else {
    c.text_right({252, 9, 62, 9},
                 view.page() != Page::Unknown ? kTitles[static_cast<unsigned>(view.page()) - 1] : kUnknown,
                 kCyan);
  }

  c.fill(kFooter, kPanel);
  c.hline(0, kFooter.y - 1, kWidth, kBorder);

  if (s.local_fault || (car_valid && s.car_fault)) {
    c.text({8, 224, 18, 9}, "S", kAmber);
    c.text({24, 224, 42, 9}, integer(true, s.local_fault).view(), kWhite);
    c.text({70, 224, 18, 9}, "V", kAmber);
    c.text({86, 224, 42, 9}, integer(car_valid, s.car_fault).view(), kWhite);
    const auto mask=s.local_fault | (car_valid ? s.car_fault : 0u);
    const bool local=(s.local_fault & unsigned(Fault::ConfigInvalid)) && !(s.flags & 64u);
    // A virgin car may retain ImuInvalid until a PWM profile is installed.
    // Live data and an actual calibration result take priority over an old
    // advisory. Keep both fault masks and the red FAILSAFE header visible.
    const bool current_imu=car_valid && (s.flags & 4u) && (s.validity & 16u) &&
        (s.validity & 1024u) && s.imu_age_ms<15;
    const bool no_pwm=car_valid && !(s.validity & 2048u) &&
        (s.car_fault & unsigned(Fault::ConfigInvalid));
    const auto detail = s.subpage == 5 ? "Conduite bloquée" :
        local ? "Système > Volant + pédales" :
        no_pwm && current_imu ? "IMU OK / PWM inhibé" :
        (mask & unsigned(Fault::ImuInvalid)) && !current_imu ? "Système > Calibration IMU" :
        (mask & unsigned(Fault::ConfigInvalid)) ? "Configuration incomplète" : "Vérifier défauts";
    c.text_right({130, 224, 182, 9}, view.is_demo ? "DEMO" : detail, kAmber);
    return;
  }

  switch (view.mode()) {
    case UiMode::Edit:
      c.text({8, 224, 304, 9}, "Edition  Enter: valider / Rond: annuler", kCyan);
      break;
    case UiMode::View: {
      const bool driving = vehicle && view.page() == Page::Drive && !s.subpage;
      if (s.subpage != 0 || view.page() == Page::Unknown ||
          s.local_state == State::Boot || (!driving && s.local_state == State::ArmPending)) {
        if (view.is_demo) c.text_right({220, 224, 92, 9}, "SIMULATION", kAmber);
        break;
      }
      if (driving) {
        const bool available = s.ffb_cap_permille && car_valid;
        const bool armable = (s.flags & (1u << 12)) && car_valid;
        const bool armed = s.local_state == State::Armed;
        c.text({8,224,86,9},armed ? "Share desarme" :
               s.local_state == State::ArmPending ? "Attente" :
               armable ? "Options 1s" :
               s.reason == Reason::NotNeutral ? "Au neutre" : "ARM bloque",
               armed || armable ? kCyan : kAmber);
        c.text_right({170,224,142,9},active ? "Carré coupe le FFB" :
                     !available || armed ? "FFB verrouillé" : s.ffb_preference ?
                     "FFB demande" : "R3 1s pour FFB", active ? kWhite : kMuted);
      } else c.text({8, 224, 78, 9}, "< > Pages", kMuted);
      for (unsigned i = 0; i < kTitles.size(); ++i) {
        const auto page = static_cast<Page>(i + 1);
        const bool restricted = s.local_state == State::Armed &&
                                (page == Page::Ffb || page == Page::System);
        const Rect dot{96 + 14 * static_cast<int>(i), 226, 6, 6};
        if (restricted) {
          c.stroke_rect(dot, kMuted, 1);
        } else {
          c.fill(dot, view.page() == page ? kCyan : kMuted);
        }
      }
      if (driving) break;
      if (view.is_demo) {
        c.text_right({182, 224, 130, 9}, "SIMULATION", kAmber);
      } else {
        if (s.flags & (1u<<8)) c.text_right({182,224,130,9},"Non sauvegarde",kAmber);
        else c.text_right({182, 224, 130, 9}, "Triangle: accueil", kMuted);
      }
      break;
    }
    case UiMode::Subpage:
      c.text({8, 224, 220, 9}, "Rond: retour / Triangle: accueil", kMuted);
      if (view.is_demo) c.text_right({232, 224, 80, 9}, "SIMULATION", kAmber);
      break;
    case UiMode::Confirm:
      c.text({8, 224, 220, 9}, "Confirmation  Enter/Rond", kCyan);
      if (view.is_demo) c.text_right({232, 224, 80, 9}, "SIMULATION", kAmber);
      break;
    default:
      break;
  }
}

bool render_frame_impl(SnapshotView input, const Pages& pages, StripeBuffer& stripe,
                       StripeSink sink, StripeHashes* prev_hashes, bool force_full) {
  if (!sink.write) return false;
  if (!input.snapshot || !wire::radio_link_ok(*input.snapshot) ||
      !(input.snapshot->validity & kCarValid)) {
    input.notice.reset();
  }
  const bool dated = input.notice && input.notice->notice != ImuNotice::Unknown;
  const auto deadline = dated ? std::optional{input.notice->deadline_us} : std::nullopt;
  if (sink.notice_deadline && !sink.notice_deadline(sink.context, deadline)) {
    input.notice.reset();
  }

  for (int y = 0, idx = 0; y < kHeight; y += kStripeRows, ++idx) {
    stripe.fill(kBackground);
    Canvas frame(stripe, y, kScreen);
    if (!draw_special(frame, input)) {
      const View view{*input.snapshot, input.diag, input.is_demo, input.cyd_version};
      draw_chrome(frame, view);
      if (y < kFooter.y && y + kStripeRows > kBody.y) {
        Canvas body(stripe, y, kBody);
        const auto page = static_cast<unsigned>(view.page());
        if (page != 0 && pages[page - 1]) {
          pages[page - 1](body, view);
        } else {
          body.text({10, 46, 300, 18}, page ? kTitles[page - 1] : kUnknown, kWhite, 2);
          body.text({10, 76, 300, 18}, "Vue indisponible", kMuted, 2);
        }
      }
    }
    const auto h = hash_stripe(stripe);
    if (!prev_hashes || force_full || (*prev_hashes)[idx] != h) {
      if (!sink.write(sink.context, y, stripe.data(), stripe.size())) return false;
      if (prev_hashes) (*prev_hashes)[idx] = h;
    }
  }
  return true;
}

} // namespace

contracts::Page View::page() const {
  return snapshot.page >= 1 && snapshot.page <= kTitles.size()
      ? static_cast<contracts::Page>(snapshot.page)
      : contracts::Page::Unknown;
}

bool render_frame(SnapshotView input, const Pages& pages, StripeBuffer& stripe, StripeSink sink) {
  return render_frame_impl(input, pages, stripe, sink, nullptr, true);
}

bool render_frame_partial(SnapshotView input, const Pages& pages, StripeBuffer& stripe,
                          StripeSink sink, StripeHashes& prev_hashes, bool force_full) {
  return render_frame_impl(input, pages, stripe, sink, &prev_hashes, force_full);
}

} // namespace rc::cyd_ui

#include "display/render.hpp"

namespace rc::display {
namespace {
using namespace contracts;
constexpr Rect kScreen{0, 0, kWidth, kHeight};
constexpr int kFooter = kBody.y + kBody.h;
constexpr auto kStopBits = static_cast<std::uint32_t>(Fault::StopGt) |
                           static_cast<std::uint32_t>(Fault::StopNc);
constexpr unsigned kCarValid = 1u, kRadioOk = 1u << 1, kFfbEnabled = 1u << 3;
constexpr std::array<std::string_view, 5> kTitles{
    "Conduite", "Rapides", "FFB avancé", "Télémétrie", "Système"};
static_assert(kHeight % kStripeRows == 0);
static_assert(sizeof(StripeBuffer) == 5120);

std::string_view state_label(State state) {
  switch (state) {
    case State::Boot: return "INIT";
    case State::Disarmed: return "DÉSARMÉ";
    case State::Armed: return "ARMÉ";
    case State::Failsafe: return "FAILSAFE";
    case State::ArmPending: return "ARM EN ATTENTE";
    default: return kUnknown;
  }
}
std::string_view reason_label(Reason reason) {
  switch (reason) {
    case Reason::Stop: return "Arrêt demandé";
    case Reason::Link: return "Liaison perdue";
    case Reason::Usb: return "Défaut USB";
    case Reason::Imu: return "Défaut IMU";
    case Reason::Cyd: return "Défaut CYD";
    case Reason::Config: return "Configuration invalide";
    case Reason::PwmPower: return "Défaut PWM / alimentation";
    case Reason::Session: return "Session perdue";
    case Reason::NotDisarmed: return "Désarmer d'abord";
    case Reason::NotNeutral: return "Revenir au neutre";
    case Reason::NotDrivePage: return "Revenir à Conduite";
    case Reason::EditActive: return "Édition en cours";
    case Reason::NotCalibrated: return "Non calibré";
    case Reason::OutOfRange: return "Hors plage";
    case Reason::Unsupported: return "Non pris en charge";
    case Reason::SaveFailed: return "Échec de sauvegarde";
    case Reason::FfbLocked: return "FFB verrouillé";
    case Reason::ArmTimeout: return "Délai ARM dépassé";
    case Reason::Busy: return "Occupé";
    case Reason::Internal: return "Défaut interne";
    case Reason::StartReleaseRequired: return "Relâcher START";
    default: return kUnknown;
  }
}

void header(Canvas& c, Color color, std::string_view label) {
  c.fill({0, 0, kWidth, 29}, color);
  c.text({8, 5, 304, 18}, label, kBackground, 2);
}
void fault_details(Canvas& c, const Snapshot& s, bool car_valid) {
  c.text({10, 98, 88, 9}, "Déf. station", kMuted);
  c.text({100, 98, 98, 9}, integer(true, s.local_fault).view(), kWhite);
  c.text({10, 113, 88, 9}, "Déf. véhicule", kMuted);
  c.text({100, 113, 98, 9}, integer(car_valid, s.car_fault).view(), kWhite);
}

bool draw_special(Canvas& c, SnapshotView input) {
  if (!input.snapshot) {
    header(c, kAmber, "Station indisponible");
    c.text({10, 52, 300, 18}, "Pas de snapshot frais", kWhite, 2);
    c.text({10, 82, 300, 18}, "Véhicule : --", kMuted, 2);
    return true;
  }
  const auto& s = *input.snapshot;
  const bool linked = wire::radio_link_ok(s);
  const bool car_valid = linked && (s.validity & kCarValid);
  // Signaux d'affichage rapportés : aucun masque bloquant, autorisation ou latch calculé.
  const bool stop = s.reason == Reason::Stop || (s.local_fault & kStopBits) ||
                    ((s.validity & kCarValid) && (s.car_fault & kStopBits));
  const bool failsafe = s.local_state == State::Failsafe ||
                        (car_valid && s.car_state == State::Failsafe);
  const bool lost = wire::known_link_loss(s);
  if (stop || failsafe || lost || View{s, nullptr}.mode() == UiMode::Fault) {
    header(c, kRed, stop ? "STOP" : (failsafe ? "Défaut / FAILSAFE" : "Défaut"));
    c.text({10, 48, 300, 18}, reason_label(stop ? Reason::Stop : s.reason), kWhite, 2);
    c.text({10, 76, 80, 9}, "Véhicule :", kMuted);
    c.text({100, 76, 138, 9}, !linked ? "État inconnu" : (car_valid ? state_label(s.car_state) : kUnknown), kWhite);
    fault_details(c, s, car_valid);
    c.text({10, 138, 300, 18}, (s.flags & kFfbEnabled) ? "FFB autorisé signalé" : "FFB OFF", kWhite, 2);
    std::string_view label="État inconnu";
    if(input.notice) switch(input.notice->notice) {
      case ImuNotice::SensorFault: label="Défaut capteur"; break;
      case ImuNotice::CalibrationRequired: label="Calibration obligatoire"; break;
      case ImuNotice::Unknown: break;
    }
    c.text({10,160,300,18},label,kAmber);
    c.text({10, 184, 300, 9}, "Après résolution : réarmement manuel", kMuted);
    c.text({10, 202, 300, 9}, "Arrêt physique indépendant", kMuted);
    return true;
  }
  if (s.operating_mode == OperatingMode::DegradedCyd) {
    header(c, kAmber, "Mode dégradé CYD");
    c.text({10, 48, 300, 18}, "FFB OFF", kWhite, 2);
    c.text({10, 76, 80, 9}, "Véhicule :", kMuted);
    c.text({100, 76, 138, 9}, !linked ? "État inconnu" : (car_valid ? state_label(s.car_state) : kUnknown), kWhite);
    fault_details(c, s, car_valid);
    c.text({10, 135, 300, 9}, (s.flags & (1u << 5)) ? "Écran rétabli" : "CYD non confirmé", kMuted);
    c.text({10, 154, 300, 18}, "SELECT : Désarmement", kWhite, 2);
    return true;
  }
  return false;
}

void draw_chrome(Canvas& c, const View& view) {
  const auto& s = view.snapshot;
  const bool car_valid = wire::radio_link_ok(s) && (s.validity & kCarValid);
  c.fill({0, 0, kWidth, 28}, kPanel);
  c.text({8, 9, 94, 9}, state_label(s.local_state), kWhite);
  c.text({104, 9, 24, 9}, "V :", kMuted);
  c.text({128, 9, 54, 9}, !car_valid ? kUnknown :
      s.car_state == State::ArmPending ? "ARM ATT." : state_label(s.car_state), kWhite);
  c.text({188, 9, 66, 9}, (s.flags & kRadioOk) ? "RADIO OK" : "RADIO NOK", kMuted);
  c.text({260, 9, 56, 9}, (s.flags & kFfbEnabled) ? "FFB ON" : "FFB OFF", kWhite);
  c.fill({0, kFooter + 1, kWidth, kHeight - kFooter - 1}, kPanel);
  if (s.local_fault || (car_valid && s.car_fault)) {
    c.text({8, 224, 52, 9}, "Défaut S", kAmber);
    c.text({63, 224, 66, 9}, integer(true, s.local_fault).view(), kWhite);
    c.text({154, 224, 52, 9}, "Défaut V", kAmber);
    c.text({209, 224, 66, 9}, integer(car_valid, s.car_fault).view(), kWhite);
    return;
  }
  switch (view.mode()) {
    case UiMode::Edit:
      c.text({8, 224, 304, 9}, "Édition   Enter : valider / Rond : annuler", kCyan);
      break;
    case UiMode::View:
      if (s.subpage != 0 || view.page() == Page::Unknown ||
          s.local_state == State::Boot || s.local_state == State::ArmPending) break;
      c.text({8, 224, 88, 9}, "< > : Pages", kMuted);
      for (unsigned i = 0; i < kTitles.size(); ++i) {
        const auto page = static_cast<Page>(i + 1);
        const bool restricted = s.local_state == State::Armed &&
                                (page == Page::Ffb || page == Page::System);
        c.fill({104 + 14 * static_cast<int>(i), 226, 5, restricted ? 1 : 5},
               view.page() == page ? kCyan : kMuted);
      }
      c.text({182, 224, 130, 9}, "Triangle : accueil", kMuted);
      break;
    case UiMode::Subpage:
      c.text({8, 224, 304, 9}, "Rond : retour / Triangle : accueil", kMuted);
      break;
    case UiMode::Confirm:
      c.text({8, 224, 304, 9}, "Confirmation", kCyan);
      break;
    default: break;
  }
}
} // namespace

contracts::Page View::page() const {
  return snapshot.page >= 1 && snapshot.page <= kTitles.size()
      ? static_cast<contracts::Page>(snapshot.page) : contracts::Page::Unknown;
}

bool render_frame(SnapshotView input, const Pages& pages, StripeBuffer& stripe, StripeSink sink) {
  if (!sink.write) return false;
  if (!input.snapshot || !wire::radio_link_ok(*input.snapshot) || !(input.snapshot->validity & kCarValid)) input.notice.reset();
  const bool dated=input.notice && input.notice->notice!=ImuNotice::Unknown;
  const auto deadline=dated?std::optional{input.notice->deadline_us}:std::nullopt;
  if(!sink.notice_deadline || !sink.notice_deadline(sink.context,deadline)) input.notice.reset();
  for (int y = 0; y < kHeight; y += kStripeRows) {
    stripe.fill(kBackground);
    Canvas frame(stripe, y, kScreen);
    if (!draw_special(frame, input)) {
      const View view{*input.snapshot, input.diag};
      draw_chrome(frame, view);
      if (y < kFooter && y + kStripeRows > kBody.y) {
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
    if (!sink.write(sink.context, y, stripe.data(), stripe.size())) {
      // Some stripes may already be visible. Their deadline stays armed.
      return false;
    }
  }
  return true;
}
} // namespace rc::display

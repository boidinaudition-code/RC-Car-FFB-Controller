#include "cyd_ui/render.hpp"

#include <algorithm>
#include <array>
#include <string_view>

namespace rc::cyd_ui {
namespace {

using namespace contracts;

constexpr unsigned kCarValid = 1u << 0;
constexpr unsigned kRadioOk = 1u << 1;
constexpr unsigned kFfbEnabled = 1u << 3;
constexpr unsigned kImuFresh = 1u << 4;
constexpr unsigned kImuOk = 1u << 2;  // flag, not validity bit 5 (RSSI)

std::string_view profile_label(std::uint8_t id) {
  switch (id) {
    case 0: return "P1";
    case 1: return "P2";
    case 2: return "P3";
    default: return kUnknown;
  }
}

std::string_view imu_step_instruction(std::uint8_t step) {
  switch (step) {
    case 1: return "Vérifier l’isolement du moteur";
    case 2: return "Voiture à plat, roues en bas (+Z)";
    case 3: return "Retourner, roues en haut (-Z)";
    case 4: return "Nez vers le haut (+X)";
    case 5: return "Nez vers le bas (-X)";
    case 6: return "Côté droit en bas (+Y)";
    case 7: return "Côté gauche en bas (-Y)";
    case 8: return "Reposer à plat. Ne plus bouger.";
    case 9: return "À plat, attendre le signal";
    case 10: return "IMU vérifiée. Enregistrer ?";
    default: return "Consultation état IMU";
  }
}

std::string_view imu_phase_label(ImuPhase phase) {
  switch (phase) {
    case ImuPhase::Wait: return "ATTENTE";
    case ImuPhase::Capturing: return "MESURE";
    case ImuPhase::Retry: return "À REFAIRE";
    case ImuPhase::Review: return "REVUE";
    case ImuPhase::Saving: return "SAUVEGARDE";
    case ImuPhase::Committed: return "VALIDÉ";
    case ImuPhase::Cancelled: return "ANNULÉ";
    case ImuPhase::Error: return "ERREUR";
    case ImuPhase::RecordStatus: return "MÉMOIRE";
    default: return kUnknown;
  }
}

Color imu_phase_color(ImuPhase phase) {
  switch (phase) {
    case ImuPhase::Capturing: return kCyan;
    case ImuPhase::Committed: return kGreen;
    case ImuPhase::Retry: return kAmber;
    case ImuPhase::Error: return kRed;
    case ImuPhase::Cancelled: return kAmber;
    case ImuPhase::Saving: return kCyan;
    default: return kWhite;
  }
}

std::string_view imu_reason_label(ImuReason reason) {
  switch (reason) {
    case ImuReason::None: return "";
    case ImuReason::Moving: return "Mouvement détecté";
    case ImuReason::WrongFace: return "Mauvaise face";
    case ImuReason::Sensor: return "Défaut capteur";
    case ImuReason::Orientation: return "Orientation invalide";
    case ImuReason::Interlock: return "Conditions non remplies";
    case ImuReason::Timeout: return "Délai expiré";
    case ImuReason::SaveFailed: return "Échec sauvegarde";
    case ImuReason::Busy: return "Occupé";
    case ImuReason::Link: return "Liaison perdue";
    case ImuReason::InvalidRequest: return "Requête invalide";
    default: return kUnknown;
  }
}

void draw_imu_pictogram(Canvas& c, Rect box, std::uint8_t step) {
  c.fill(box, kPanel);
  c.stroke_rect(box, kBorder, 1);
  const int cx = box.x + box.w / 2;
  const int cy = box.y + box.h / 2;
  // Silhouette simplifiee de voiture (chassis + nez) selon l'orientation attendue.
  switch (step) {
    case 2: // +Z a plat roues en bas
    case 8:
    case 10:
      c.fill({cx - 18, cy - 4, 36, 10}, kCyan);
      c.fill({cx + 12, cy - 6, 6, 4}, kWhite); // nez
      c.fill({cx - 14, cy + 6, 8, 4}, kMuted); // roue arr
      c.fill({cx + 6, cy + 6, 8, 4}, kMuted);  // roue av
      break;
    case 3: // -Z retournee
      c.fill({cx - 18, cy - 6, 36, 10}, kAmber);
      c.fill({cx + 12, cy + 4, 6, 4}, kWhite);
      c.fill({cx - 14, cy - 10, 8, 4}, kMuted);
      c.fill({cx + 6, cy - 10, 8, 4}, kMuted);
      break;
    case 4: // +X nez haut
      c.fill({cx - 5, cy - 16, 10, 32}, kCyan);
      c.fill({cx - 3, cy - 20, 6, 5}, kWhite);
      break;
    case 5: // -X nez bas
      c.fill({cx - 5, cy - 16, 10, 32}, kAmber);
      c.fill({cx - 3, cy + 15, 6, 5}, kWhite);
      break;
    case 6: // +Y cote droit en bas
      c.fill({cx - 16, cy - 10, 32, 20}, kCyan);
      c.hline(cx - 16, cy + 9, 32, kWhite);
      break;
    case 7: // -Y cote gauche en bas
      c.fill({cx - 16, cy - 10, 32, 20}, kAmber);
      c.hline(cx - 16, cy - 10, 32, kWhite);
      break;
    case 9: // lacet gauche
      c.fill({cx - 14, cy - 6, 28, 12}, kCyan);
      c.text({cx - 9, cy - 20, 24, 9}, "<<", kWhite);
      break;
    default:
      c.text({cx - 6, cy - 4, 18, 9}, "--", kMuted);
      break;
  }
}

void draw_imu_wizard(Canvas& c, const View& view) {
  const auto& s = view.snapshot;
  c.fill({8, 33, 304, 20}, kPanel);
  c.stroke_rect({8, 33, 304, 20}, kCyan, 1);
  c.text({14, 39, 190, 9}, "CALIBRATION IMU", kCyan);
  const auto phase = s.imu_cal_phase;
  const auto step = s.calibration_step;
  const bool pending = phase == ImuPhase::Absent;
  const bool interrupted = pending && !step && s.selection == 255;
  const bool isolate = pending && step == 1 && s.selection == 2;
  const bool record = phase == ImuPhase::RecordStatus;
  const bool committed = phase == ImuPhase::Committed;
  const bool measuring = phase == ImuPhase::Capturing;
  if (step) {
    c.text_right({210, 39, 92, 9}, integer(true, step, " / 10").view(), kWhite);
  }

  c.fill({8, 57, 224, 44}, kPanel);
  c.stroke_rect({8, 57, 224, 44}, kBorder, 1);
  auto instruction = imu_step_instruction(step);
  if (interrupted) instruction = "Service interrompu";
  else if (committed) instruction = "Remettre la voiture à plat";
  else if (phase == ImuPhase::Saving) instruction = "Écriture et contrôle en cours";
  else if (step == 9 && measuring)
    instruction = s.imu_cal_progress_pct < 50 ? "Rester à plat, ne pas bouger" :
                  s.imu_cal_progress_pct == 50 ? "Pivoter à gauche de 45°" :
                  "Ne plus bouger, rester à plat";
  else if (phase == ImuPhase::Error || phase == ImuPhase::Cancelled) instruction = "Service terminé";
  c.text({14, 63, 212, 9}, instruction, kWhite);
  c.text({14, 80, 212, 9}, pending ? (interrupted ? "RÉSULTAT INCONNU" :
          isolate ? "ISOLER LA TRACTION" : "ATTENTE VOITURE") : imu_phase_label(phase),
          pending ? kAmber : imu_phase_color(phase));

  draw_imu_pictogram(c, {238, 57, 74, 56}, s.calibration_step);

  // Barre de progression
  if (!pending && step) {
    c.text({8, 107, 90, 9}, "Progression", kMuted);
    c.text_right({170, 107, 62, 9}, integer(true, s.imu_cal_progress_pct, "%").view(), kWhite);
    c.bar({8, 119, 224, 14}, s.imu_cal_progress_pct, 100,
          imu_phase_color(s.imu_cal_phase), kPanelAlt, kBorder);

    // Faces validees (bits 0..5)
    constexpr std::array<std::string_view, 6> kFaceNames{"+Z", "-Z", "+X", "-X", "+Y", "-Y"};
    c.text({8, 140, 60, 9}, "Faces :", kMuted);
    for (unsigned i = 0; i < 6; ++i) {
      const bool ok = (s.imu_cal_faces & (1u << i)) != 0;
      const int bx = 68 + static_cast<int>(i) * 40;
      c.fill({bx, 138, 36, 15}, ok ? kPanelAlt : kPanel);
      c.stroke_rect({bx, 138, 36, 15}, ok ? kGreen : kBorder, 1);
      c.text({bx + 8, 141, 24, 9}, kFaceNames[i], ok ? kGreen : kMuted);
    }

  } else if (isolate) {
    c.text({14, 116, 296, 9}, "Moteur débranché hors tension ?", kAmber);
    c.text({14, 132, 296, 9}, "Roues dégagées et voiture stable ?", kAmber);
  } else if (record) {
    c.text({14, 116, 296, 9}, s.imu_cal_valid ? "Calibration actuelle valide" :
             "Calibration actuelle invalide", s.imu_cal_valid ? kGreen : kAmber);
    c.text({14, 132, 296, 9}, "Ne confirme pas le dernier enregistrement.", kMuted);
  }
  c.fill({8, 159, 304, 30}, kPanel);
  c.stroke_rect({8, 159, 304, 30}, kBorder, 1);
  const auto detail = imu_reason_label(s.imu_cal_reason);
  const char* action = "Croix pour capturer   Rond pour annuler";
  if (interrupted) {
    c.text({14, 165, 290, 9}, "Vérifier la liaison avant de reprendre.", kAmber);
    c.text({14, 177, 290, 9}, "Consulter ensuite la mémoire IMU.", kMuted);
    action = "Rond pour sortir";
  } else if (isolate) {
    c.text({14, 165, 290, 9}, "Ne jamais débrancher le moteur sous tension.", kWhite);
    c.text({14, 177, 290, 9}, "Flèche haut pour consulter la mémoire.", kMuted);
    action = "Croix pour confirmer   Rond pour annuler";
  } else if (record || committed) {
    if (committed) c.text({14, 165, 290, 9}, "IMU enregistrée et relue", kGreen);
    c.text({14, 177, 130, 9}, "Révision en mémoire", kMuted);
    c.text({146, 177, 100, 9}, integer(s.imu_cal_valid, s.imu_cal_revision).view(), kWhite);
    action = "Croix pour quitter le service";
  } else if (phase == ImuPhase::Error || phase == ImuPhase::Cancelled) {
    c.text({14, 165, 290, 9}, detail, kAmber);
    c.text({14, 177, 290, 9}, "Vérifier la calibration en mémoire.", kMuted);
    action = "Rond pour sortir";
  } else if (phase == ImuPhase::Retry) {
    c.text({14, 165, 290, 9}, detail, kAmber);
    action = "Croix pour réessayer   Rond pour annuler";
  } else if (phase == ImuPhase::Review) {
    c.text({14, 165, 290, 9}, "Six faces, gyroscope et lacet validés.", kGreen);
    action = "Croix pour enregistrer   Rond pour annuler";
  } else if (pending || phase == ImuPhase::Saving) {
    action = "Attendre la réponse de la voiture";
  } else {
    c.text({14, 165, 290, 9}, step == 8 ? "Immobile 6 s pour le gyroscope" :
           step == 9 ? "Immobile 3 s, rotation à gauche, immobile 3 s" :
                       "Maintenir la position 3 s", kWhite);
    if (measuring) action = "Mesure en cours   Rond pour annuler";
  }
  c.text({8, 196, 304, 9}, action, kCyan);
}

void draw_row(Canvas& c, int idx, std::string_view label, std::string_view value,
              bool selected, bool editing, bool locked) {
  const int top = 34 + idx * 30;
  const Color bg = selected ? kPanelAlt : kPanel;
  const Color border = editing ? kCyan : (selected ? kCyan : kBorder);
  c.fill({8, top, 304, 26}, bg);
  c.stroke_rect({8, top, 304, 26}, border, 1);
  c.text({16, top + 9, 175, 9}, label, selected ? kWhite : kMuted);
  if (locked) {
    c.text({194, top + 9, 36, 9}, "[V]", kAmber);
  }
  const Color val_col = editing ? kCyan : (locked ? kMuted : kWhite);
  c.text_right({228, top + 9, 76, 9}, value, val_col);
}

void page_drive(Canvas& c, const View& view) {
  const auto& s = view.snapshot;
  const bool car_valid = wire::radio_link_ok(s) && (s.validity & kCarValid);
  // Validité Snapshot v5 : bit 1 = INPUT_AXES, flag 10 = BENCH (direction non qualifiée sur banc)
  const bool raw_axes_qualified = (s.validity & (1u << 1)) != 0;
  const bool steering_qualified = raw_axes_qualified && ((s.flags & (1u << 10)) == 0);

  // Carte principale Gain FFB + Profil
  c.fill({8, 33, 184, 52}, kPanel);
  c.stroke_rect({8, 33, 184, 52}, kBorder, 1);
  c.text({14, 38, 90, 9}, "GAIN FFB", kMuted);
  const auto gain = integer(true, s.gain_pct, "%");
  c.text({14, 52, 168, 28}, gain.view(), (s.flags & kFfbEnabled) ? kGreen : kWhite, 3);

  c.fill({198, 33, 114, 52}, kPanel);
  c.stroke_rect({198, 33, 114, 52}, kBorder, 1);
  c.text({206, 38, 96, 9}, "PROFIL", kMuted);
  c.text({206, 52, 96, 28}, profile_label(s.profile_id), kCyan, 3);

  // Force FFB signée
  const bool vehicle = !view.is_demo && !(s.flags & (1u<<10)) && (car_valid || s.ffb_cap_permille);
  const bool ffb_known = !vehicle || (s.validity & (1u << 2));
  c.text({8, 92, 96, 9}, vehicle ? "CONSIGNE FFB" : "FORCE FFB", kMuted);
  c.signed_bar({106, 90, 146, 13}, s.ffb_permille,
               vehicle && s.ffb_cap_permille ? s.ffb_cap_permille : 1000, kCyan, kAmber);
  c.text_right({256, 92, 56, 9}, integer(ffb_known, s.ffb_permille).view(), kWhite);

  // Accélérateur : "--" si non qualifié
  c.text({8, 112, 96, 9}, "ACCEL", kMuted);
  if (raw_axes_qualified) {
    c.bar({106, 110, 146, 13}, s.accel, 1000, kGreen);
    c.text_right({256, 112, 56, 9}, integer(true, s.accel / 10, "%").view(), kWhite);
  } else {
    c.text({106, 110, 146, 13}, "--", kMuted);
    c.text_right({256, 112, 56, 9}, "--", kMuted);
  }

  // Frein : "--" si non qualifié
  c.text({8, 132, 96, 9}, "FREIN", kMuted);
  if (raw_axes_qualified) {
    c.bar({106, 130, 146, 13}, s.brake, 1000, kRed);
    c.text_right({256, 132, 56, 9}, integer(true, s.brake / 10, "%").view(), kWhite);
  } else {
    c.text({106, 130, 146, 13}, "--", kMuted);
    c.text_right({256, 132, 56, 9}, "--", kMuted);
  }

  // Direction : "--" si non qualifiée (bit STEERING)
  c.text({8, 152, 96, 9}, "DIRECTION", kMuted);
  if (steering_qualified) {
    c.signed_bar({106, 150, 146, 13}, s.steering, 1000, kCyan, kCyan);
    c.text_right({256, 152, 56, 9}, integer(true, s.steering).view(), kWhite);
  } else {
    c.text({106, 150, 146, 13}, "--", kMuted);
    c.text_right({256, 152, 56, 9}, "--", kMuted);
  }

  // Bandeau bas : radio, batterie, cap accel
  c.fill({8, 172, 304, 38}, kPanel);
  c.stroke_rect({8, 172, 304, 38}, kBorder, 1);
  c.text({16, 178, 56, 9}, "RADIO :", kMuted);
  c.text({74, 178, 72, 9},
         wire::radio_link_ok(s) ? integer(s.rssi > -128, s.rssi, "dBm").view() : "NOK",
         wire::radio_link_ok(s) ? kGreen : kAmber);
  c.text({166, 178, 66, 9}, "BATT :", kMuted);
  c.text_right({232, 178, 72, 9}, battery_volts(car_valid, s.battery_mv).view(),
               car_valid ? kWhite : kMuted);

  c.text({16, 194, 80, 9}, "LIMITE :", kMuted);
  const bool car_cap = car_valid && (s.validity & (1u<<11));
  c.text({96, 194, 60, 9}, integer(!vehicle || car_cap,
         car_cap ? std::min(s.accel_limit_pct,s.car_accel_cap_pct) : s.accel_limit_pct, "%").view(), kWhite);
  c.text({166, 194, 66, 9}, "IMU :", kMuted);
  const bool imu_ok = car_valid && (s.flags & kImuOk) && (s.validity & kImuFresh);
  c.text_right({232, 194, 72, 9}, imu_ok ? "OK" : "--", imu_ok ? kGreen : kMuted);
}

void page_quick(Canvas& c, const View& view) {
  const auto& s = view.snapshot;
  const bool armed = s.local_state == State::Armed || s.local_state == State::ArmPending;
  const bool editing = view.mode() == UiMode::Edit;
  const auto sel = s.selection;

  const auto val_or_cand = [&](std::uint16_t param_id, std::int32_t current, std::string_view unit) {
    if (editing && s.edit_param == param_id) {
      return integer(true, s.candidate, unit);
    }
    return integer(true, current, unit);
  };

  // IDs ParamId : GainPct=1, ProfileId=2, BrightnessPct=4, SteeringExpoPct=13, AccelProgressPct=14, WheelRangeDeg=10
  draw_row(c, 0, "Gain FFB global", val_or_cand(1, s.gain_pct, "%").view(), sel == 0,
           editing && s.edit_param == 1, false);
  const std::string_view prof = (editing && s.edit_param == 2)
      ? profile_label(static_cast<std::uint8_t>(s.candidate))
      : profile_label(s.profile_id);
  draw_row(c, 1, "Profil actif", prof, sel == 1, editing && s.edit_param == 2, armed);
  draw_row(c, 2, "Luminosite", val_or_cand(4, s.brightness_pct, "%").view(), sel == 2,
           editing && s.edit_param == 4, false);
  draw_row(c, 3, "Expo direction", val_or_cand(13, s.steering_expo_pct, "%").view(), sel == 3,
           editing && s.edit_param == 13, armed);
  draw_row(c, 4, "Progressivite accel.", val_or_cand(14, s.accel_progress_pct, "%").view(), sel == 4,
           editing && s.edit_param == 14, armed);
  draw_row(c, 5, "Plage volant", val_or_cand(10, s.wheel_range_deg, " deg").view(), sel == 5,
           editing && s.edit_param == 10, armed);
}

void page_ffb(Canvas& c, const View& view) {
  const auto& s = view.snapshot;
  const bool armed = s.local_state == State::Armed || s.local_state == State::ArmPending;
  const bool editing = view.mode() == UiMode::Edit;
  const auto sel = s.selection;

  const auto val_or_cand = [&](std::uint16_t param_id, std::int32_t current) {
    if (editing && s.edit_param == param_id) return integer(true, s.candidate, "%");
    return integer(true, current, "%");
  };

  // IDs ParamId : CenterPct=5, DampingPct=6, LateralPct=7, YawPct=8, RoadPct=9, GainPct=1
  draw_row(c, 0, "Recentrage", val_or_cand(5, s.center_pct).view(), sel == 0,
           editing && s.edit_param == 5, armed);
  draw_row(c, 1, "Amortissement", val_or_cand(6, s.damping_pct).view(), sel == 1,
           editing && s.edit_param == 6, armed);
  draw_row(c, 2, "Effort lateral", val_or_cand(7, s.lateral_pct).view(), sel == 2,
           editing && s.edit_param == 7, armed);
  draw_row(c, 3, "Lacet", val_or_cand(8, s.yaw_pct).view(), sel == 3,
           editing && s.edit_param == 8, armed);
  draw_row(c, 4, "Bosses", val_or_cand(9, s.road_pct).view(), sel == 4,
           editing && s.edit_param == 9, armed);
  draw_row(c, 5, "Gain global", val_or_cand(1, s.gain_pct).view(), sel == 5,
           editing && s.edit_param == 1, armed);
}

void page_telemetry(Canvas& c, const View& view) {
  const auto& s = view.snapshot;
  const bool linked = wire::radio_link_ok(s);
  const bool car_valid = linked && (s.validity & kCarValid);
  const bool imu_fresh = car_valid && (s.validity & kImuFresh);

  draw_row(c, 0, "Accel. laterale",
           fixed_hundredths(imu_fresh, s.ay_cms2, " m/s2").view(), false, false, !imu_fresh);
  draw_row(c, 1, "Vitesse lacet",
           fixed_tenths(imu_fresh, s.yaw_ddeg_s, " deg/s").view(), false, false, !imu_fresh);
  draw_row(c, 2, "Qualite radio",
           linked ? integer(s.rssi > -128, s.rssi, " dBm").view() : "PERDUE",
           false, false, !linked);
  draw_row(c, 3, "Latence RTT",
           integer(linked && s.rtt_ms != 0xffffu, s.rtt_ms, " ms").view(), false, false, !linked);
  draw_row(c, 4, "Tension batterie",
           battery_volts(car_valid, s.battery_mv).view(), false, false, !car_valid);

  const std::string_view imu_state = !car_valid ? kUnknown :
      !(s.flags & kImuOk) ? "A VERIFIER" :
      imu_fresh ? "OK" : "PERIME";
  draw_row(c, 5, "Etat IMU", imu_state, false, false, !imu_fresh);
}

void page_system(Canvas& c, const View& view) {
  const auto& s = view.snapshot;
  if ((s.subpage==2 || s.subpage==3) && s.calibration_step>=1 && s.calibration_step<=5) {
    const bool wheel=s.subpage==2;
    const char* pedals[]={"Relacher les trois pedales","Accelerateur a fond","Frein a fond","Relacher les pedales","Confirmer et enregistrer"};
    c.text({14,42,292,10},wheel?"CENTRE VOLANT":"CALIBRATION PEDALES",kCyan);
    c.text({14,68,70,10},integer(true,s.calibration_step," / 5").view(),kWhite);
    const char* steering[]={"Volant horizontal","Butee gauche sans forcer","Butee droite sans forcer","Retour au centre","Confirmer et enregistrer"};
    c.text({14,94,292,10},wheel?steering[s.calibration_step-1]:
           pedals[s.calibration_step-1],kWhite);
    c.text({14,124,292,10},wheel?"Pedales relachees":"Une seule pedale a la fois",kMuted);
    c.text({14,155,292,10},s.reason==Reason::Busy?"Sauvegarde en cours":"Maintenir 0,5 s puis Croix",kCyan);
    c.text({14,181,292,10},s.reason==Reason::NotNeutral?"Maintenir la position":
           s.reason==Reason::OutOfRange?"Position hors plage":
           s.reason==Reason::SaveFailed?"Echec sauvegarde":"",kAmber);
    return;
  }
  if (s.subpage == 5) {
    draw_imu_wizard(c, view);
    return;
  }
  const auto sel = s.selection;
  draw_row(c, 0, "Calibration volant", "OUVRIR", sel == 0, false, false);
  draw_row(c, 1, "Calibration pedales", "OUVRIR", sel == 1, false, false);
  const bool car = wire::radio_link_ok(s) && (s.validity & kCarValid);
  const bool armed = s.local_state == State::Armed || s.local_state == State::ArmPending ||
                     (car && s.car_state == State::Armed);
  const auto imu = !car ? "SANS LIEN" : armed ? "DESARMER" :
                   !(s.flags & 64u) ? "VOLANT+PED." : !(s.flags & 1u) ? "VERIFIER USB" :
                   (s.steering || s.accel || s.brake) ? "AU NEUTRE" :
                   (s.flags & 256u) ? "ATTENDRE" : "OUVRIR";
  draw_row(c, 2, "Calibration IMU", imu, sel == 2, false, !car || armed);
  if (car && !view.is_demo && !(s.flags & (1u<<10))) {
    // The station edits only its own limit. Show the vehicle's
    // independent cap beside it without ever turning it into an editor.
    const bool editing = view.mode() == UiMode::Edit && s.edit_param == 3 && !armed;
    draw_row(c, 3, "Accél. station / voiture", "", sel == 3, editing, armed);
    const int limit = editing ? s.candidate : s.accel_limit_pct;
    c.text_right({226,133,32,9}, integer(true,limit,"%").view(), editing ? kCyan : kWhite);
    c.text({264,133,8,9}, "/", kMuted);
    c.text_right({272,133,32,9}, integer(s.validity & (1u<<11),s.car_accel_cap_pct,"%").view(), kMuted);
  } else {
    draw_row(c, 3, "Qualification ESC", "SERVICE LOCAL", sel == 3, false, true);
  }

  const bool diag_ok = view.diag && (view.diag->diag_validity != 0);
  draw_row(c, 4, "Diagnostics",
           diag_ok ? integer(true, view.diag->raw_steering).view() : kUnknown,
           sel == 4, false, !diag_ok);

  const std::uint32_t ver = view.diag ? view.diag->station_version : view.cyd_version;
  draw_row(c, 5, car ? "Versions et liaison" : "Versions & Comms",
           version_str(ver != 0, ver).view(), sel == 5, false, false);
}

} // namespace

Pages default_pages() {
  return {page_drive, page_quick, page_ffb, page_telemetry, page_system};
}

} // namespace rc::cyd_ui

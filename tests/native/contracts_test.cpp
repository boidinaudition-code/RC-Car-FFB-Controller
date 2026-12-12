#include "contracts/ports.hpp"
#include "contracts/validation.hpp"
#include "contracts/parameters.hpp"
#include <cstdlib>
#include <iostream>
#include <type_traits>
using namespace rc::contracts;
void check(bool ok) { if (!ok) { std::cerr << "contract assertion failed\n"; std::exit(1); } }
int main() {
  static_assert(std::is_abstract_v<CalibrationCodec> && std::is_abstract_v<CalibrationStore>);
  static_assert(std::is_abstract_v<OrdinaryCodec> && std::is_abstract_v<OrdinaryStore>);
  static_assert(kRadioSizes[5].payload_bytes+kRadioHeaderBytes+kCrcBytes==42);
  static_assert(kRadioSizes[6].payload_bytes+kRadioHeaderBytes+kCrcBytes==50);
  static_assert(kUartSizes[1].payload_bytes+kUartHeaderBytes+kCrcBytes==125);
  static_assert(kCalibrationMagic==0x4341 && kCalibrationSchema==1);
  static_assert(kOrdinaryV2PayloadBytes==24 && kOrdinaryV2RecordBytes==34);
  static_assert(std::is_abstract_v<WireCodec> && std::is_abstract_v<ConsoleParser>);
  static_assert(std::is_abstract_v<BenchLease> && std::is_abstract_v<LogSink>);
  static_assert(std::is_abstract_v<Clock> && std::is_abstract_v<Transport>);
  static_assert(std::is_abstract_v<ActuatorWriter> && std::is_abstract_v<FfbWriter>);
  check(sequence_newer(0,0xffffffffu));
  check(!sequence_newer(8,8) && !sequence_newer(7,8));
  check(!sequence_newer(0x80000000u,0));
  check(elapsed_ms(5,0xfffffff0u)==21);
  SafetyInput safety{}; SafetyOutput output{}; ActuatorCommand command{}; FfbInput ffb{};
  check(!safety.config_valid && !output.run_allowed && !output.ffb_allowed);
  check(!command.run_allowed && !ffb.allowed);
  // B1 : observations distinctes, sans implémenter la machine DEV-04.
  check(!safety.admission.valid && safety.admission.page==Page::Unknown);
  check(!safety.arm_request.valid && !safety.arm_confirmation.valid && !safety.session.valid);
  check(!safety.wheel.valid && safety.wheel.input_epoch==0);
  SafetyState initial{};
  check(!initial.arm_request.valid && !initial.input_epoch_valid);
  auto drive=safety;
  drive.admission={true,Page::Drive,false};
  auto system=drive; system.admission.page=Page::System;
  check(drive.admission.page!=system.admission.page);
  auto clean_edit=drive; clean_edit.admission.edit_active=true;
  check(clean_edit.admission.edit_active && !clean_edit.dirty && !drive.admission.edit_active);
  drive.wheel.valid=true; drive.wheel.input_epoch=7;
  auto reconnected=drive; reconnected.wheel.input_epoch=8;
  check(drive.wheel.input_epoch!=reconnected.wheel.input_epoch);
  drive.session={true,11,22};
  initial.arm_request={true,drive.session,7,100,20};
  drive.arm_request=initial.arm_request;
  drive.arm_confirmation={true,drive.session,7,20,100,21,19,90,110,
                          ArmAckKind::None}; // ACK pré-ARM, aucune preuve admissible
  auto confirmed=drive;
  confirmed.arm_confirmation.ack_seq=20;
  confirmed.arm_confirmation.ack_sent_ms=100;
  confirmed.arm_confirmation.ack_kind=ArmAckKind::Arm;
  check(drive.arm_confirmation.ack_kind!=confirmed.arm_confirmation.ack_kind);
  auto neutral_ack=confirmed;
  neutral_ack.arm_confirmation.ack_seq=21;
  neutral_ack.arm_confirmation.ack_sent_ms=105;
  neutral_ack.arm_confirmation.ack_kind=ArmAckKind::PostArmNeutral;
  check(neutral_ack.arm_confirmation.arm_seq==initial.arm_request.arm_seq);
  auto old_tuple=confirmed; old_tuple.arm_confirmation.session.car_epoch=23;
  check(old_tuple.arm_confirmation.session.car_epoch!=confirmed.session.car_epoch);
  auto old_request=confirmed; old_request.arm_confirmation.arm_seq=18;
  check(old_request.arm_confirmation.arm_seq!=initial.arm_request.arm_seq);
  auto old_epoch=confirmed; old_epoch.arm_confirmation.input_epoch=6;
  check(old_epoch.arm_confirmation.input_epoch!=confirmed.wheel.input_epoch);
  auto invalidated=confirmed; invalidated.arm_confirmation={};
  check(!invalidated.arm_confirmation.valid && invalidated.arm_confirmation.ack_kind==ArmAckKind::None);
  Snapshot snapshot{};
  check(snapshot.car_state==State::Unknown && snapshot.battery_mv==0xffff);
  ImuCalRequest req{1,1,ImuAction::Begin,1};
  check(valid_imu_request(req)); req.request_id=2; check(!valid_imu_request(req));
  req={1,7,ImuAction::Capture,9}; check(valid_imu_request(req));
  req.step=10; check(!valid_imu_request(req));
  req={1,1,ImuAction::Query,0}; check(valid_imu_request(req));
  req.transaction_id=0; check(!valid_imu_request(req));
  ImuCalStatus status{1,1,2,ImuPhase::Wait,ImuReason::None,0,0,0,0};
  check(valid_imu_status(status)); status.accepted_faces=1; check(!valid_imu_status(status));
  status={1,2,10,ImuPhase::Committed,ImuReason::None,100,63,1,0};
  check(valid_imu_status(status)); // révision zéro valide au wrap, pas preuve seule
  status.record_flags=0; check(!valid_imu_status(status));
  status={1,1,0,ImuPhase::RecordStatus,ImuReason::None,0,0,2,4};
  check(valid_imu_status(status)); status.record_flags=3; check(!valid_imu_status(status));
  status={1,1,0,ImuPhase::Error,ImuReason::Sensor,0,0,0,0};
  check(valid_imu_status(status)); status.durable_revision=1; check(!valid_imu_status(status));
  status={1,2,8,ImuPhase::Retry,ImuReason::WrongFace,0,63,0,0};
  check(!valid_imu_status(status)); status.reason=ImuReason::Moving; check(valid_imu_status(status));
  // Extraction compilée pour comparaison exhaustive au JSON, sans parseur embarqué.
  for (const auto& p : kParameters) {
    std::cout << "P " << p.id << ' ' << p.key << ' ' << p.type << ' ' << p.unit << ' '
      << p.minimum << ' ' << p.maximum << ' ' << p.step << ' ' << p.default_value << ' '
      << p.scope << ' ' << p.access << ' ' << p.persistence << '\n';
    check(valid_parameter_value(p.id,p.default_value));
    check(!valid_parameter_value(p.id,p.minimum-1));
    check(!valid_parameter_value(p.id,p.maximum+1));
    if(p.step>1) check(!valid_parameter_value(p.id,p.minimum+1));
  }
  check(!valid_parameter_value(0,0) && !valid_parameter_value(15,0));
  for (const auto& c : kSafetyConstants) std::cout << "S " << c.key << ' ' << c.value << '\n';
  for (const auto& p : kProfileDefaults) std::cout << "D " << unsigned(p.gain_pct) << ' ' << unsigned(p.center_pct) << ' ' << unsigned(p.damping_pct) << ' ' << unsigned(p.lateral_pct) << ' ' << unsigned(p.yaw_pct) << ' ' << unsigned(p.road_pct) << '\n';
}

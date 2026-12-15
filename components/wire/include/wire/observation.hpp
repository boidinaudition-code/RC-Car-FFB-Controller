#pragma once
#include "wire/codec.hpp"
#include "contracts/observation.hpp"
namespace rc::wire {
// No new alternative in the driving dispatcher's frame types.
constexpr auto kRadioProbe=static_cast<contracts::RadioType>(0x22), kCarNotice=static_cast<contracts::RadioType>(0x23);
constexpr auto kScreenProbe=static_cast<contracts::UartType>(7), kScreenNotice=static_cast<contracts::UartType>(8);
struct RadioObservation { contracts::RadioHeader header; std::variant<contracts::RadioProbe,contracts::CarNotice> payload; };
struct UartObservation { contracts::UartHeader header; std::variant<contracts::ObservationProbe,contracts::ScreenNotice> payload; };
contracts::Result<std::size_t> encode(RadioObservation,contracts::Direction,contracts::MutableBytes);
contracts::Result<std::size_t> encode(UartObservation,contracts::Direction,contracts::MutableBytes);
contracts::Result<RadioObservation> radio_observation(contracts::Bytes,contracts::Direction);
contracts::Result<UartObservation> uart_observation(contracts::Bytes,contracts::Direction); // COBS without delimiter
}

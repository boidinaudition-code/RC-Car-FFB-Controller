#pragma once
#include "contracts/ports.hpp"

namespace rc::wire {
// Pur, borné, sans allocation dynamique ni horloge. CRC n'est pas authentification.
std::uint16_t crc16(contracts::Bytes bytes);
contracts::Result<std::size_t> cobs_encode(contracts::Bytes, contracts::MutableBytes);
contracts::Result<std::size_t> cobs_decode(contracts::Bytes, contracts::MutableBytes);

class Codec final : public contracts::WireCodec {
 public:
  contracts::Result<contracts::RadioFrame> decode_radio(contracts::Bytes, contracts::Direction) const override;
  // Entrée COBS SANS séparateur ; encode_uart inclut le séparateur final.
  contracts::Result<contracts::UartFrame> decode_uart(contracts::Bytes, contracts::Direction) const override;
  contracts::Result<std::size_t> encode_radio(const contracts::RadioFrame&, contracts::Direction, contracts::MutableBytes) const override;
  contracts::Result<std::size_t> encode_uart(const contracts::UartFrame&, contracts::Direction, contracts::MutableBytes) const override;
};

// Collecte un octet à la fois. Overflow : abandon jusqu'au prochain séparateur.
// Aucun timer/session/ACK n'est modifié ; seul un Result accepté est exploitable.
class UartReceiver {
 public:
  std::optional<contracts::Result<contracts::UartFrame>> feed(std::uint8_t, contracts::Direction);
  void reset();
 private:
  std::array<std::uint8_t, contracts::kMaxCobsBytes> bytes_{};
  std::size_t size_{};
  bool overflow_{};
};
} // namespace rc::wire

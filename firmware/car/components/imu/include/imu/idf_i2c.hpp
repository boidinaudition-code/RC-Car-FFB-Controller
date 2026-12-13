#pragma once
#include "imu/imu.hpp"
#include "driver/i2c_master.h"

namespace rc::imu {
// Explicit construction only in isolated, qualified integration. No global
// constructor, boot auto-start, scan or actuator access.
class IdfI2c final: public I2c {
 public:
  IdfI2c()=default;
  IdfI2c(const IdfI2c&)=delete;
  IdfI2c& operator=(const IdfI2c&)=delete;
  Error open(std::uint8_t attested_address);
  Error close();
  Error read(std::uint8_t reg,std::uint8_t* out,std::size_t n,unsigned timeout_ms) override;
  Error write(std::uint8_t reg,std::uint8_t value,unsigned timeout_ms) override;
 private:
  i2c_master_bus_handle_t bus_{};
  i2c_master_dev_handle_t device_{};
};
} // namespace rc::imu

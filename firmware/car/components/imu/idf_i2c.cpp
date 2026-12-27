#include "imu/idf_i2c.hpp"
#include "board_profile.hpp"
#include "esp_err.h"

namespace rc::imu {
namespace {
Error convert(esp_err_t e) {return e==ESP_OK?Error::None:(e==ESP_ERR_TIMEOUT?Error::Timeout:Error::Io);}
}
Error IdfI2c::open(std::uint8_t address) {
  if(bus_||device_||(address!=0x6a&&address!=0x6b)) return Error::Configuration;
  i2c_master_bus_config_t config{};
  config.i2c_port=I2C_NUM_0;config.sda_io_num=static_cast<gpio_num_t>(board::car::i2c_sda);
  config.scl_io_num=static_cast<gpio_num_t>(board::car::i2c_scl);
  config.clk_source=I2C_CLK_SRC_DEFAULT;config.glitch_ignore_cnt=7;
  // External pullups required and qualified on the installed breakout.
  auto e=i2c_new_master_bus(&config,&bus_);if(e!=ESP_OK) return convert(e);
  i2c_device_config_t dev{};dev.dev_addr_length=I2C_ADDR_BIT_LEN_7;dev.device_address=address;dev.scl_speed_hz=400000;
  e=i2c_master_bus_add_device(bus_,&dev,&device_);
  if(e!=ESP_OK) {const auto cleanup=i2c_del_master_bus(bus_);if(cleanup==ESP_OK)bus_=nullptr;}
  return convert(e);
}
Error IdfI2c::close() {
  if(device_) {const auto e=i2c_master_bus_rm_device(device_);if(e!=ESP_OK)return convert(e);device_=nullptr;}
  if(bus_) {const auto e=i2c_del_master_bus(bus_);if(e!=ESP_OK)return convert(e);bus_=nullptr;}
  return Error::None;
}
Error IdfI2c::read(std::uint8_t reg,std::uint8_t* out,std::size_t n,unsigned timeout) {
  if(!device_||!out||!n||n>7||timeout!=1) return Error::Configuration;
  return convert(i2c_master_transmit_receive(device_,&reg,1,out,n,static_cast<int>(timeout)+partial_tick_));
}
Error IdfI2c::write(std::uint8_t reg,std::uint8_t value,unsigned timeout) {
  if(!device_||timeout!=1) return Error::Configuration;
  const std::uint8_t bytes[]{reg,value};return convert(i2c_master_transmit(device_,bytes,2,static_cast<int>(timeout)+partial_tick_));
}
} // namespace rc::imu

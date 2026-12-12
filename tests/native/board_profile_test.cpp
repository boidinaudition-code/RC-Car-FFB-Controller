#include "board_profile.hpp"

static_assert(board::station::usb_dm == 19 && board::station::usb_dp == 20);
static_assert(board::station::uart_tx == 17 && board::station::uart_rx == 18);
static_assert(board::car::i2c_sda == 8 && board::car::i2c_scl == 9);
static_assert(board::car::servo == 4 && board::car::esc == 5);
static_assert(board::car::stop_nc == 6 && board::car::led == 7 && board::car::buffer_enable == 10);
static_assert(board::dashboard::uart_tx == 27 && board::dashboard::uart_rx == 22);
int main() { return 0; }

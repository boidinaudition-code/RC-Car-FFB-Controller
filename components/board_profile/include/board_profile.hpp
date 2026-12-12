#pragma once

namespace board {
namespace station {
constexpr int usb_dm = 19, usb_dp = 20, uart_tx = 17, uart_rx = 18;
}
namespace car {
constexpr int i2c_sda = 8, i2c_scl = 9, servo = 4, esc = 5;
constexpr int stop_nc = 6, led = 7, buffer_enable = 10;
}
namespace dashboard {
// Proposition seulement : révision du CYD à confirmer.
constexpr int uart_tx = 27, uart_rx = 22;
}
}

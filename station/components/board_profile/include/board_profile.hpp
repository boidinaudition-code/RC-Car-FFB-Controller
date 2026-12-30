#pragma once

// La voiture D1 mini Pro a son propre brochage dans d1/src/main.cpp
// et d1/include/imu.hpp. Ici, uniquement les deux cartes côté volant.
namespace board {
namespace station {
constexpr int usb_dm = 19, usb_dp = 20, uart_tx = 17, uart_rx = 18;
}
namespace dashboard {
constexpr int uart_tx = 27, uart_rx = 22;
}
}

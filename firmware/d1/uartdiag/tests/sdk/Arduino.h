#pragma once
#include <cstddef>
#include <cstdint>

#ifdef SIM_WRONG_PINS
constexpr uint8_t D5 = 5;
#else
constexpr uint8_t D5 = 14;
#endif
constexpr uint8_t D6 = 12, D7 = 13;
#ifdef SIM_WRONG_RX
constexpr uint8_t RX = 13;
#else
constexpr uint8_t RX = 3;
#endif
#ifdef SIM_WRONG_NUM_PINS
#define NUM_DIGITAL_PINS 16
#else
#define NUM_DIGITAL_PINS 17
#endif
// Variante D1 mini Pro, branche ESP8266 (hors ESP8285) de generic/common.h.
constexpr bool isFlashInterfacePin(uint8_t pin) { return pin >= 6 && pin <= 11; }
constexpr uint8_t INPUT = 0, INPUT_PULLUP = 2;
constexpr uint8_t SERIAL_8N1 = 0x1c;

// Read-only register expressions. Positions come from SDK 3.1.2 esp8266_peri.h.
#define U0S sim_reg('S')
#define U0IR sim_reg('I')
#define U0C1 sim_reg('C')
#define GPI sim_reg('G')
#define GPF3 sim_reg('M')
#define IOSWAP sim_reg('W')
#define U0C0 sim_reg('D')
#define GPFFS0 4
#define GPFFS1 5
#define GPFFS2 8
#define GPFPU 7
#define IOSWAPU0 2
#define UCRXI 19
#define USRXC 0
#define USRXD 15
#define UIPE 2
#define UIFR 3
#define UIOF 4
#define UIBD 7
#define UITO 8
#define UCTOT 24
#define UCTOE 31

uint32_t sim_reg(char reg);
uint32_t micros();
void pinMode(uint8_t pin, uint8_t mode);

struct MockSerial {
    void begin(unsigned long baud, uint8_t config);
    int available();
    bool hasOverrun();
    bool hasRxError();
    int availableForWrite();
    size_t write(uint8_t byte);
};
extern MockSerial Serial;

#pragma once
#include "radio/esp_now_backend.hpp"

namespace rc::radio {
// Once per boot, only on the two prototype S3 boards. The caller initializes
// NVS and keeps all outputs inhibited through provisioning and session startup.
// A null result never authorizes a fallback peer or actuator output.
EspNowBackend* start_prototype(Role role);
}

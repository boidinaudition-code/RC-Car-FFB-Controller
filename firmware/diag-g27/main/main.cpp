#include "board_profile.hpp"
#include "usb_diagnostic.hpp"
extern "C" void app_main() {
    // Profil DEV-05 passif uniquement : aucune radio ni sortie HID/FFB.
    rc::usb::start_passive_host();
}

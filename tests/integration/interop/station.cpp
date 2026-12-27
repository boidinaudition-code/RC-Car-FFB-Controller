#include "test_sdk.hpp"
#include "radio/prototype.hpp"
#include "prototype_ffb.hpp"
#include "usb_runtime.hpp"
#include "bench.hpp"
#include <string_view>

namespace sim {
using namespace rc::contracts;
using namespace bench;
Datagram inbox;
unsigned arrival{}, last_rx{}, hello{}, offers{}, confirms{}, sessions{}, stops{}, disarms{}, dropped{};
unsigned remote_fault{}, boot_stop{}, nc_stop{};
std::uint64_t nonce{}, epoch{};
rc::wire::Codec codec;
std::optional<UartFrame> ui;
std::string_view scenario;
unsigned snapshots{}, load_statuses{}, load_faults{};
unsigned fault_rx{}, last_ack{}, last_progress{};
bool tx_rejected{}, ack_expired{};
constexpr unsigned kReport = 4100; // Dernier échantillon de la troisième fenêtre sous charge.

bool broken_display() {
    return scenario == "--cyd-fault" || scenario == "--ack-stall" || scenario == "--tx-error";
}

void render(const UartHeader& h) {
    // Comme dashboard-cyd : aucun progrès de rendu en cas d'erreur du pilote.
    static unsigned rendered{}, status_seq{}, last_status{};
    ++snapshots;
    const bool fault = broken_display() && ms > kLoadStart && ms < kResume;
    if (!fault) ++rendered;
    // Garder le scénario d'origine (chaque snapshot) et comparer à cadence égale.
    if (!scenario.empty() && last_status && ms - last_status < 200) return;
    if (last_status) assert(ms - last_status == (scenario.empty() ? 50u : 200u));
    last_status = ms;
    if (load(ms)) { ++load_statuses; load_faults += fault; }
    const auto version = scenario.empty() ? 1u : (1u << 24) | (6u << 16);
    ui = UartFrame{{UartType::UiStatus,h.station_boot,9,++status_seq},
                   UiStatus{h.seq,rendered,std::uint8_t(fault),version}};
}

struct Stream {
    unsigned n{}, ms{}, seq{}, ack{};
    void record(const RadioHeader& h, unsigned t) {
        if (!load(t)) return;
        assert(h.ack_valid && h.ack_seq);
        if (n) assert(t == ms + 20 && h.seq == seq + 1 && h.ack_seq == ack + 1);
        ++n; ms = t; seq = h.seq; ack = h.ack_seq;
    }
} commands, telemetry;
}

void bench::to_station(Datagram data) {
    // En coupure aller seule, le vrai D1 continue brièvement d'émettre avec le même ACK.
    if (blackout(sim::ms) && sim::scenario != "--ack-stall") { ++sim::dropped; return; }
    assert(sim::inbox.empty());
    sim::arrival = sim::ms;
    sim::inbox = std::move(data);
}

// Doublure du transport IDF seulement. La session et le filtre d1_bench sont ceux d'app_main.
namespace rc::radio {
using namespace bench;
EspNowBackend* start_prototype(Role role) {
    assert(role == Role::Station);
    return EspNowBackend::start_local({});
}
EspNowBackend* EspNowBackend::start_local(const LocalPairing&) {
    static EspNowBackend link(Mac{});
    link.ready_ = true;
    return &link;
}
bool EspNowBackend::encrypted_peer_ready() const { return ready_.load(); }
bool EspNowBackend::fresh_nonce(std::uint64_t& n) { n = sim::ms; return true; }
bool EspNowBackend::try_send(Bytes b) {
    Datagram data(b.data, b.data + b.size);
    const auto f = check::canonical(data, Direction::StationToCar);
    if (f.header.type == RadioType::Hello) ++sim::hello;
    else if (f.header.type == RadioType::Confirm) ++sim::confirms;
    else {
        const auto flags = std::get<Command>(f.payload).flags;
        if (sim::scenario == "--tx-error" && sim::ms == sim::kReport) {
            assert(!flags && sim::fault_rx == sim::ms && sim::ms - sim::last_progress <= 20);
            sim::tx_rejected = true;
            return false;
        }
        if (flags == kCommandStop && sim::ms == kStop) ++sim::stops;
        else if (flags == kCommandStop) {
            // Un STOP initial est légitime ; pas de boucle sur la même cause mémorisée.
            assert((sim::remote_fault & unsigned(Fault::StopNc)) && sim::ms - sim::last_rx < 150);
            assert(sim::ms <= kLoadStart || sim::ms >= kClose + 30);
            auto& count = sim::ms <= kLoadStart ? sim::boot_stop : sim::nc_stop;
            if (sim::scenario.empty() || count)
                std::fprintf(stderr, "S3 : STOP NC à %u ms, session %u, défauts D1=%#x\n",
                             sim::ms, sim::sessions, sim::remote_fault);
            assert(!count && "STOP NC répété sans nouveau front D5");
            ++count;
        } else if (flags == kCommandDisarm) { assert(sim::ms == kDisarm); ++sim::disarms; }
        else sim::commands.record(f.header, sim::ms);
    }
    if (!blackout(sim::ms)) to_car(std::move(data));
    else ++sim::dropped;
    return true; // Succès SDK ≠ ACK applicatif.
}
unsigned EspNowBackend::poll(Session& station, unsigned now) {
    station.tick(now);
    if (!sim::inbox.empty()) {
        Datagram data;
        data.swap(sim::inbox);
        const auto h = check::canonical(data, Direction::CarToStation).header;
        station.receive_at({data.data(), data.size()}, sim::arrival, now);
        const auto o = station.observation(now);
        if (h.type == RadioType::Offer) ++sim::offers;
        else if (sim::arrival == kStop + 1 || sim::arrival == kDisarm + 1) {
            // Le premier tick D1 peut émettre avant de dépiler l'arrêt : ancien tuple.
            assert(!o.session.valid && !o.telemetry && !o.ack_health.valid);
            assert(station.status(now).reject_reason == Reject::Tuple);
        } else {
            assert(o.session.valid && o.telemetry && o.ack_health.valid);
            check::safe(*o.telemetry);
            const auto log = station.status(now);
            assert(log.rx_seq == h.seq && log.ack_seq == h.ack_seq);
            sim::remote_fault = o.remote_fault;
            assert(sim::remote_fault & unsigned(Fault::StopNc)); // Mémorisé aussi après refermeture.
            if (h.seq == 1) {
                assert(h.ack_seq == 1 && h.station_nonce != sim::nonce && h.car_epoch != sim::epoch);
                sim::nonce = h.station_nonce; sim::epoch = h.car_epoch; ++sim::sessions;
            }
            assert(h.station_nonce == sim::nonce && h.car_epoch == sim::epoch);
            sim::last_rx = o.link_health.last_valid_ms;
            if (h.seq == 1 || h.ack_seq != sim::last_ack) {
                sim::last_ack = h.ack_seq;
                sim::last_progress = sim::arrival;
            }
            assert(o.ack_health.last_progress_ms == sim::last_progress);
            assert(sim::last_rx == sim::arrival);
            if (load(now)) assert(o.ack_health.last_progress_ms == sim::arrival);
            sim::telemetry.record(h, sim::arrival);
        }
    }
    const auto o = station.observation(now);
    if (load(now)) assert(o.session.valid && o.ack_health.progressing);
    if (blackout(now) && sim::scenario == "--ack-stall") {
        assert(o.session.valid == (now - sim::last_progress < 150));
        if (!o.session.valid && now - sim::last_rx < 150 && !sim::ack_expired) {
            sim::ack_expired = true;
            std::fprintf(stderr, "Expiration à %u ms : dernier progrès ACK %u ms, dernière RX %u ms\n",
                         now, sim::last_progress, sim::last_rx);
        }
    } else if (blackout(now)) {
        assert(sim::last_rx >= kCut - 30 && sim::last_rx < kCut);
        assert(o.session.valid == (now - sim::last_rx < 150));
    }
    if (now == 6200 || now == 8200 || now == 11400)
        assert(o.session.valid && o.ack_health.progressing && now - o.ack_health.last_progress_ms <= 20);
    return now;
}
}

// HID non neutre et CYD synthétique, d'après tests/integration/station/runtime_test.cpp.
namespace rc::usb {
bool UsbRuntimeService::start() { sim::usb = true; return true; }
// Symboles de la console de StationApp : aucun appel permis sur ce banc.
UsbRuntimeSnapshot UsbRuntimeService::snapshot() const { assert(false); return {}; }
bool UsbRuntimeService::hid_queue_empty() const { assert(false); return false; }
size_t UsbRuntimeService::hid_queue_size() const { assert(false); return 0; }
bool UsbRuntimeService::request_set_idle(unsigned) { assert(false); return false; }
bool UsbRuntimeService::request_get_report() { assert(false); return false; }
bool UsbRuntimeService::request_ffb_bench(int, BenchSpring) { assert(false); return false; }
UsbRuntimeSnapshot UsbRuntimeService::snapshot_and_drain() {
    ++proto::usb_cycles;
    const auto t = sim::ms;
    UsbRuntimeSnapshot u{};
    u.state = UsbHostState::NativeReady;
    u.usb_epoch = u.stop_epoch = u.stop_sequence = 1;
    u.device = {0x046d,0xc24f,0x6401,true,0x81,1,16,64};
    u.interface_claimed = u.last_report_valid = u.hid_batch_valid = true;
    u.last_report_ms = u.report_seq = t;
    auto report = [&](unsigned buttons) {
        Transport::HidEvent e{};
        e.size = 12; e.epoch = u.usb_epoch; e.timestamp_ms = t;
        const auto word = (buttons << 4) | 8;
        for (unsigned i=0; i<4; ++i) e.data[i] = std::uint8_t(word >> (8*i));
        e.data[5] = 240; e.data[6] = 0; e.data[7] = 100; e.data[8] = 255;
        u.hid_batch.push_back(e);
        u.last_report_bytes.assign(e.data.begin(), e.data.begin()+12);
    };
    if (t == bench::kStop) { report((1u<<24) | (1u<<8)); report(0); } // PS + Share
    else if (t >= bench::kDisarm && t <= 6100) report(1u<<8);
    else if (t >= 1200 && t <= 3000) report((1u<<9) | (1u<<10)); // Options + R3
    else report(0);
    return u;
}
}
int uart_read_bytes(int, std::uint8_t* b, size_t n, int) {
    using namespace rc::contracts;
    // Décaler le CYD pour livrer l'erreur de rendu au tick exact du refus TX.
    const unsigned hello_ms = sim::scenario == "--tx-error" ? 290 : 200;
    if (sim::ms == hello_ms && sim::scenario != "--no-cyd") sim::ui = UartFrame{{UartType::Hello,0,9,0},{}};
    if (!sim::ui) return 0;
    if (const auto* u = std::get_if<UiStatus>(&sim::ui->payload); u && u->render_fault) sim::fault_rx = sim::ms;
    auto r = sim::codec.encode_uart(*sim::ui, Direction::CydToStation, {b,n});
    sim::ui.reset(); assert(r.value); return int(*r.value);
}
int uart_write_bytes(int, const std::uint8_t* b, size_t n) {
    using namespace rc::contracts;
    assert(n && !b[n-1]);
    auto r = sim::codec.decode_uart({b,n-1}, Direction::StationToCyd);
    assert(r.value);
    if (const auto* s = std::get_if<Snapshot>(&r.value->payload)) {
        sim::render(r.value->header);
        assert(s->local_state == State::Failsafe && (s->local_fault & unsigned(Fault::ConfigInvalid)));
        assert((s->flags & 1024) && (s->flags & 2048) && !(s->flags & (4|8|16|64|256|512|4096)));
        assert(!s->ffb_permille && !s->ffb_cap_permille && !s->ffb_preference && !s->car_accel_cap_pct);
        assert(s->accel == 1000 && s->brake && !s->steering && !(s->validity & ~(1u|2u|64u|128u)));
        assert(s->steering_pwm_us == 0xffff && s->esc_pwm_us == 0xffff && s->imu_age_ms == 0xffff);
        if (sim::fault_rx && sim::ms < bench::kResume) assert(!(s->flags & 32)); // Pas de CYD_OK fictif.
        if (s->flags & 2) assert(s->car_state == State::Failsafe && (s->car_fault & rc::check::required) == rc::check::required);
        else assert(s->car_state == State::Unknown && !s->car_fault);
        if (bench::load(sim::ms) || sim::ms > 10000) assert(s->flags & 2);
        if (bench::blackout(sim::ms) && sim::scenario == "--ack-stall") {
            // Le retour reste ouvert : le dernier ACK de commande peut arriver après kCut.
            assert(bool(s->flags & 2) == (sim::ms - sim::last_progress < 150));
        } else if (bench::blackout(sim::ms) && sim::ms >= bench::kCut + 150) assert(!(s->flags & 2));
    }
    return int(n);
}

extern "C" void app_main();
extern "C" void station_rtc_start() { sim::rtc_started = true; }
extern "C" void station_rtc_feed() { assert(sim::rtc_started); ++sim::rtc; }
std::int64_t esp_timer_get_time() { return std::int64_t(sim::ms)*1000; }
void esp_fill_random(void* out, size_t n) { std::memset(out, 1, n); }
int xTaskDelayUntil(TickType_t* t, unsigned step) {
    assert(step == 10 && *t == sim::ms);
    rc::usb::proto::Lease lease{};
    rc::usb::proto::mailbox.read(lease);
    assert(!lease.token && !lease.command && !lease.sent_ms);
    *t += step;
    while (sim::ms < *t) bench::tick_car(++sim::ms);
    if (sim::tx_rejected || sim::ms == bench::kEnd) throw sim::Done{};
    return pdTRUE;
}
int main(int argc, char** argv) {
    using namespace sim;
    if (argc > 1) scenario = argv[1];
    const bool absent = scenario == "--no-cyd", fault = broken_display();
    assert(scenario.empty() || scenario == "--cyd-ok" || absent || fault);
    bench::start_car();
    for (unsigned t=1; t<=ms; ++t) bench::tick_car(t);
    try { app_main(); assert(false); } catch (const Done&) {}
    assert(banner && usb && wdt_started && watchdog && rtc == watchdog && !nvs_calls && !stores);
    assert(reports == 1 && boot_stop == 1 && nc_stop == 0);
    if (scenario == "--tx-error") {
        // Sans tenir compte de l'invalidation après poll(), le dernier bilan serait 5.
        assert(tx_rejected && masks.size() == 4 && masks[1] == 5 && masks[2] == 5 && masks[3] == 4);
        std::printf("PASS refus TX + render_fault au même tick (%u ms) : RCCHK1 %u\n", fault_rx, masks[3]);
        return 0;
    }
    assert(masks.size() == 11);
    if (absent) assert(!snapshots && !load_statuses);
    else assert(snapshots > 200 && load_statuses == (scenario.empty() ? 80u : 20u));
    assert(load_faults == (fault ? 20u : 0u));
    assert(commands.n == 200 && telemetry.n == 200 && stops == 1 && disarms == 1);
    assert(hello > sessions && offers == sessions && confirms == sessions && dropped);
    assert(ack_expired == (scenario == "--ack-stall"));
    assert(sessions == 5 + boot_stop + nc_stop);
    bench::finish_car();
    const unsigned expected = fault || absent ? 5 : 7, offline = fault || absent ? 4 : 6;
    std::fprintf(stderr, "%s : RCCHK1 %u,%u,%u (attendu %u), PS/Share/coupure %u,%u,%u ; %u cmd / %u télémétries, ACK %u/%u\n",
                 argc > 1 ? argv[1] : "origine", masks[1], masks[2], masks[3], expected, masks[4], masks[5], masks[6],
                 commands.n, telemetry.n, commands.ack, telemetry.ack);
    assert(masks[1] == expected && masks[2] == expected && masks[3] == expected);
    // PS, Share puis vraie coupure : aucune de ces fenêtres ne peut garder le bit radio.
    assert(masks[4] == offline && masks[5] == offline && masks[6] == offline);
    assert(masks.back() == (absent ? 5u : 7u));
    if (scenario.empty())
        std::printf("S3 ↔ D1 : %u sessions, STOP NC initial=%u après refermeture=%u, STOP PS=%u DISARM=%u ; "
                    "coupure (%u pertes), reprise ; PWM/FFB/services interdits\n",
                    sessions, boot_stop, nc_stop, stops, disarms, dropped);
}

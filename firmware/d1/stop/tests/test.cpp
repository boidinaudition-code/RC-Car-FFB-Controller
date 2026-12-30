#include <Arduino.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string_view>

#ifdef NDEBUG
#error Les assertions doivent rester actives
#endif
extern "C" void resetPins();
void setup();
void loop();
namespace {
using namespace sim;
constexpr auto kBoot="PWM STOP D6 V1 BOOT\n";
constexpr auto kReady="PWM STOP D6 V1 READY\n";
constexpr auto kLine="STOP LAB D6\n";
constexpr auto kBetween="RESULT OBSERVED_BETWEEN";
constexpr auto kHigh="RESULT OBSERVED_HIGH";
constexpr auto kNcResult="RESULT INCONCLUSIVE";

bool has(std::string_view text) { return Serial.out.find(text)!=std::string::npos; }
uint32_t mask() {
    const auto result=Serial.out.find("PWM STOP D6 V1 RESULT ");
    assert(result!=std::string::npos && Serial.out.find('\n',result)!=std::string::npos);
    const auto start=Serial.out.find("mask=",result);
    assert(start!=std::string::npos);
    return static_cast<uint32_t>(std::strtoul(Serial.out.c_str()+start+5,nullptr,16));
}
void send(std::string_view s) { for (char c : s) Serial.in.push_back(c); }
void tick() { dispatch(); loop(); dispatch(); }
void at(uint64_t t) {
    assert(t>=sim::time);
    if (timer_due && !timer_suppressed && timer_due<=t) {
        assert(timer_due>=sim::time);
        sim::time=timer_due;
        timer_due=0;
        inside=true; timer(); inside=false; dispatch();
    }
    sim::time=t;
    tick();
}
void go(uint64_t d) {
    const auto end=sim::time+d;
    while (sim::time<end) at(sim::time+100<end?sim::time+100:end);
}
void start() {
    // Entrées initiales hors RX et bus flash. Oracle indépendant du filtre simulé.
    const std::vector<int> expected_pins{0,1,2,4,5,12,13,14,15,16};
    const auto status=U0S,raw=U0IR;
    const auto fifo=Serial.in;
    const bool error=Serial.error,overrun=Serial.overrun;
    assert(reset_pins.empty() && !resetting);
    resetting=true;
    resetPins();
    resetting=false;
    assert(reset_pins==expected_pins);
    assert(U0S==status && U0IR==raw && Serial.in==fifo);
    assert(Serial.error==error && Serial.overrun==overrun);
    assert(!Serial.begins && !Serial.reads && !available_calls && Serial.out.empty());
    assert(!output_modes && !enabled && !latch && !arms && pulses.empty() && !timer_due);
    setup(); tick();
    assert(Serial.begins==1);
    assert(has(kBoot));
    assert(!latch && !arms && output_modes==1);
}
void ready() {
    start();
    go(29999); assert(!has(kReady));
    go(10001); assert(has(kReady));
    assert(pulses.empty());
}
unsigned rises() { return static_cast<unsigned>((pulses.size()+1)/2); }
void arm(std::string_view s=kLine) {
    send(s); tick(); go(9999); assert(!latch && !arms);
    go(1); assert(latch==pwm && rises()==1 && arms==1);
}
void start_high() { ready(); arm("STOP LAB D6\r\n"); go(20500); assert(arms==2 && latch==pwm); }
void start_low() { ready(); arm(); go(2000); assert(arms==1 && !latch); }
void nc_edge(bool open) { edge(nc,open); tick(); }
void stop_now(bool hold_echo_irq=false) {
    const auto at=sim::time;
    edge(nc,true);
    if (hold_echo_irq) { inside=true; gpio(nullptr,nullptr); inside=false; }
    else dispatch(); // No loop, TX polling or report is needed for the cut.
    assert(!latch && !timer_due && !T1C && !TEIE && !T1I);
    assert(sim::time==at); // No waiting for the echo before cutting.
    assert(!has(kHigh) && !has(kBetween));
    if (!hold_echo_irq) tick();
}
void no_restart() {
    assert(!latch && !(pins&pwm) && !timer_due && !T1C && !TEIE && !T1I);
    const auto before=pulses.size(); const auto old_arms=arms;
    const auto reads=Serial.reads;
    const auto report=Serial.out;
    send(kLine); go(3100000);
    assert(!latch && !(pins&pwm) && !timer_due && !T1C && !TEIE && !T1I);
    assert(pulses.size()==before && arms==old_arms && Serial.reads==reads && Serial.out==report);
}
void nonconclusive() {
    go(20000);
    assert(has(kNcResult) && !has(kHigh) && !has(kBetween));
    assert(mask()!=0 && mask()!=1);
    no_restart();
}
void finish_bad() { go(10000); nonconclusive(); }
void after_release() { go(1031000); }
void first_age(uint32_t age) {
    const auto base=sim::time;
    send(kLine);
    at(base+age-10000);
    at(base+age);
}
void inject_lf_on_empty() {
    if (Serial.in.empty()) send("\n");
    else on_available=inject_lf_on_empty;
}
void late_uart(const std::string_view name) {
    start_low();
    const auto when=sim::time+18000;
    go(17900);
    if (name=="uart-extra") send("x");
    if (name=="uart-raw") U0IR=1u<<UIFR;
    if (name=="uart-sw") Serial.error=true;
    if (name=="uart-fifo") U0S=1;
    auto reads=Serial.reads;
    at(when);
    assert(arms==1 && rises()==1 && Serial.reads==reads);
    finish_bad();
}
void print_report() { std::fputs(Serial.out.c_str(),stdout); std::fflush(stdout); }

void stop_uart_case(std::string_view name) {
    start_low();
    go(17900);
    const auto n=pulses.size();
    const auto reads=Serial.reads;
    static const auto kind=name;
    if (name=="prior-error" || name=="prior-overrun") {
        assert(!ps && !inside);
        Serial.error=name=="prior-error";
        Serial.overrun=name=="prior-overrun";
        edge(nc,true);
    } else if (name=="raw-snapshot-stop") {
        // After the first RX check, inject a raw flag for the last pre-GPOS
        // snapshot only. Remove it at the next GPIO read to rule out recovery
        // by rereading UART. Like sticky-*, this is a synthetic interleaving.
        on_cycle=[] { on_cycle=[] {
            assert(ps==15 && !inside && !(pins&nc) && !U0IR);
            U0IR=1u<<UIFR;
            edge(nc,true);
            on_pins=[] { assert((pins&nc) && (pending&nc) && U0IR); U0IR=0; };
        }; };
    } else {
        // Skip poll(): inject during rise() before the destructive flag reads.
        on_available=[] { on_available=[] {
            assert(ps==15 && !inside && !(pins&nc) && !latch && !U0IR && !Serial.error && !Serial.overrun);
            // Only these two cases artificially write a software flag under mask.
            Serial.error=kind=="sticky-error";
            Serial.overrun=kind=="sticky-overrun";
            if (kind=="raw-control" || kind=="frame-during-rise") U0IR=1u<<UIFR;
            if (kind=="fifo-during-rise") U0S=1u<<USRXC;
            edge(nc,true);
            assert(pending&nc);
        }; };
    }
    go(100);
    assert(!on_available && !on_cycle && !on_pins && !Serial.error && !Serial.overrun);
    assert((pins&nc) && !(pins&pwm) && !latch && !T1C && !TEIE && !T1I && !timer_due);
    assert(arms==1 && pulses.size()==n && Serial.reads==reads);
    if (name=="raw-snapshot-stop") assert(!U0IR);
    if (name=="frame-during-rise") {
        // Model the UART ISR transfer only after the mask has been restored.
        assert(!ps && !inside && U0IR==(1u<<UIFR));
        U0IR=0;
        Serial.error=true;
    }
    assert(!has("PWM STOP D6 V1 RESULT "));
    go(1000); nc_edge(false);
    go(1029999); assert(!has("PWM STOP D6 V1 RESULT "));
    go(20001); print_report();
    assert(has("raw_rising=1 rising=1 complete=1") && has("d5_evt=2") && has("post_evt=0 post_fall=0 release=1"));
    assert(has("low=1\n") && Serial.reads==reads && arms==1 && pulses.size()==n);
    const auto result=Serial.out.find("PWM STOP D6 V1 RESULT ");
    assert(result!=std::string::npos && Serial.out.find('\n',result)==Serial.out.size()-1);
    no_restart();
    if (name=="nc-only") assert(has(kBetween) && mask()==1u);
    else {
        const auto expected=name=="fifo-during-rise"?0x9u:0x5u;
        assert(has(kNcResult) && !has(kBetween) && !has(kHigh) && mask()==expected &&
               "un defaut UART observe doit rester dans le verdict avec STOP");
    }
}

void boot_uart_before_begin(uint32_t status,uint32_t raw,uint32_t expected) {
    // Simulation sans commande avec NC fermé, écho relié, D6 bas et radio coupée.
    // Les seuls témoins d'une faute antérieure disparaissent dans Serial.begin().
    model_echo_pullup=true;
    U0S=status;
    U0IR=raw;
    Serial.reset_rx_on_begin=true;
    start();
    assert(Serial.status_before_begin==status && Serial.raw_before_begin==raw);
    assert(U0S==(1u<<USRXD) && U0IR==2 && !Serial.error && !Serial.overrun && Serial.in.empty());
    go(29999);
    assert(!has(kReady) && !arms && pulses.empty() && !Serial.reads);
    go(10001);
    if (expected==0) {
        assert(has(kReady) && !has(kNcResult) && !has(kHigh) && !has(kBetween));
        assert(!arms && pulses.empty() && !latch && !timer_due && !Serial.reads);
        // Sans ligne valide le seul motif admis est l'expiration des 10 secondes.
        at(9999999);
        assert(!has(kNcResult) && !arms && pulses.empty() && !Serial.reads);
        at(10000000);
        go(20000);
        assert(mask()==0x40u);
    } else {
        assert(!has(kReady) && mask()==expected);
    }
    assert(has(kNcResult) && has("raw_rising=0 rising=0 complete=0") && has("low=1\n"));
    assert(pulses.empty() && !arms && !timer_due && !latch && !Serial.reads);
    print_report();
    nonconclusive();
}

// USB-only checks with no D6-D7 connection. O = NC open, C = NC closed.
// Pre-begin FIFO/BREAK are injected independently of D5 and D7.
void passive_free_d7(bool open,unsigned pre) {
    model_echo_pullup=true;
    linked=false;
    if (open) pins|=nc;
    U0S=(pre&2 ? 1u : 0u) | (pre&4 ? 0u : (1u<<USRXD));
    U0IR=2u | (pre&2 ? 1u : 0u) | (pre&4 ? 0x80u : 0u);
    Serial.reset_rx_on_begin=true;
    start(); go(40000);
    print_report();
    assert(!has(kReady) && pulses.empty() && !arms && !Serial.reads);
    assert(mask()==(open ? 0x801u | pre : pre ? pre : 0x100u));
    assert(has(open ? "phase=1" : "phase=0"));
    assert(has(open ? "d5_evt=1" : "d5_evt=0"));
    assert(has("d7_evt=0") && has("low=0") && has("raw_rising=0 rising=0 complete=0"));
    assert((pins&echo) && !(pins&pwm) && !latch);
    nonconclusive();
}
void boot_stop_uart() {
    pins|=nc;
    U0IR=1u<<UIFR;
    start(); go(40000); print_report();
    assert(!has(kReady) && pulses.empty() && !arms && !Serial.reads);
    nonconclusive();
    assert((mask()&0x5u)==0x5u && "le diagnostic RX initial reste acquis apres STOP");
}

void startup_case(std::string_view name) {
    model_echo_pullup=name!="boot-d7-after-arm";
    linked=name!="boot-unlinked-pullup";
    if (name=="boot-open-pullup") pins|=nc;
    if (name=="boot-nc-during-output") after_output=[] {
        edge(nc,true); edge(nc,false);
        assert(!(pins&nc));
    };
    if (name=="boot-d7-after-arm") after_output=[] {
        // After the level read, before the raw pending sample; D7 is low again.
        on_pins=[] { edge(echo,true); edge(echo,false); assert(pending&echo); };
    };
    start(); go(40000);
    assert(!arms && pulses.empty());
    print_report();
    if (name=="boot-linked-pullup") {
        assert(has(kReady) && !has(kNcResult) && "la chute de mise en sortie n'est pas un defaut D7");
        assert(!(pins&echo) && !pending);
        arm(); go(3000000); nonconclusive();
    } else {
        assert(!has(kReady));
        assert(mask() & (name=="boot-nc-during-output" || name=="boot-open-pullup"?1u:0x100u));
        nonconclusive();
    }
}

void echo_order_case(std::string_view name) {
    start_high();
    const auto n=pulses.size();
    const auto when=sim::time;
    if (name=="echo-before-cut") {
        linked=false;
        before_clear=[] {
            assert((latch&pwm) && (pins&pwm) && (pins&echo));
            edge(echo,false);
            assert((pending&echo) && (pins&pwm) && !(pins&echo));
            std::puts("D7 basse et pending avant GPOC; D6 encore haute");
        };
    } else if (name=="echo-pending-high") {
        linked=false;
        before_clear=[] { edge(echo,false); edge(echo,true); assert((pins&echo) && (pending&echo)); };
    }
    stop_now(true);
    assert(pulses.size()==n+1 && !pulses.back().high && pulses.back().us==when);
    if (name=="echo-pending-high") { assert((pins&echo) && (pending&echo)); edge(echo,false); }
    assert(!(pins&(pwm|echo)) && (pending&echo));
    at(when+4); // L'IRQ D7 est tardive, le front D7 ne l'est pas.
    go(996); nc_edge(false);
    go(1029999); assert(!has(kHigh) && !has(kBetween));
    go(20001); print_report();
    assert(has("post_fall=0") && !has(kHigh) && "pas de chute D7 ordonnee apres GPOC");
    nonconclusive();
}

void deadline_case(std::string_view name) {
    const bool wrap=name.find("wrap")!=name.npos;
    const bool after=name.find("after")!=name.npos;
    const bool arming=name.find("arming")!=name.npos;
    const bool ok=name=="deadline-last-valid";
    const auto boot=wrap?(1ull<<32)-5000000:0;
    const uint64_t limit=boot+10000000;
    const uint64_t attempt=limit-1;
    sim::time=boot;
    ready(); at(attempt-10000); send(kLine); tick(); go(9999);
    assert(!arms && pulses.empty());
    if (arming) after_set=[] { on_cycle=[] { ++sim::time; }; };
    else if (after) after_set=[] { sim::time+=2; };
    else if (!ok) on_cycle=[] { sim::time+=2; };
    at(attempt);
    std::printf("%.*s t=%llu limite=%llu arms=%u rises=%u\n",int(name.size()),name.data(),
                static_cast<unsigned long long>(sim::time),static_cast<unsigned long long>(limit),arms,rises());
    std::fflush(stdout);
    if (ok) {
        assert(latch==pwm && arms==1 && rises()==1 && pulses.front().us==attempt);
        go(3000000); nonconclusive();
    } else {
        assert(!arms && !latch && rises()==unsigned(after || arming) && "aucun armement a partir de 10 s");
        if (after || arming) assert(pulses.size()==2 && pulses.front().us==attempt);
        go(20000); print_report();
        assert(mask()==0x40 && has("rising=0 complete=0") && has("low=1"));
        nonconclusive();
    }
}

void late_ready() {
    start(); Serial.room=0;
    go(9999998); assert(!has(kReady));
    Serial.room=128;
    on_tx_room=[] { ++sim::time; };
    at(9999999);
    assert(sim::time==10000000);
    go(20000); print_report();
    assert(!has(kReady) && !arms && pulses.empty() && mask()==0x40);
    nonconclusive();
}

void release_limit_case(std::string_view name) {
    start_low(); stop_now();
    const auto cut=sim::time;
    const bool release_late=name=="release-limit";
    const bool finish_late=name=="observation-limit";
    go(4999999);
    if (release_late) ++sim::time;
    nc_edge(false);
    go(1029999); assert(!has(kHigh) && !has(kBetween));
    if (!release_late) at(cut+6030000-(finish_late?0:1));
    go(20000); print_report();
    if (release_late || finish_late) {
        assert((mask() & (release_late?0x1000u:0x2000u)) && has("low=1"));
        nonconclusive();
    } else {
        assert(has(kBetween) && mask()==1 && has("release=1 watch_us=1000000 low=1"));
        no_restart();
    }
}

void stop_case(std::string_view name) {
    if (name=="high" || name=="stuck-stop" || name=="saturated-tx" || name=="coalesced" ||
        name=="timer-concurrent" || name=="timer-pending") start_high();
    else start_low();
    const bool delayed=name=="high" || name=="saturated-tx" || name=="coalesced" || name=="timer-pending";
    if (name=="stuck-stop" || delayed) linked=false;
    if (name=="saturated-tx") Serial.room=0;
    if (name=="coalesced") pending|=echo;
    if (name=="timer-pending") T1I=1;
    if (name=="timer-concurrent") {
        edge(nc,true);
        assert(latch && timer_due);
        sim::time=timer_due;
        timer_due=0;
        inside=true; timer(); inside=false;
        assert(!latch && !timer_due && !T1C);
        tick();
    } else stop_now();
    if (delayed) {
        assert((pins&echo) && !(pins&pwm));
        sim::time+=4; // Front externe distinct du store GPOC, pas seulement IRQ retardée.
        edge(echo,false); tick();
    }
    go(1000);
    if (name=="no-release") { go(6100000); nonconclusive(); return; }
    if (name=="post-edge") { edge(echo,true); tick(); edge(echo,false); tick(); }
    if (name=="saturated-echo") for (unsigned i=0;i<320;++i) { edge(echo,i%2==0); tick(); }
    if (name=="bounce") { edge(nc,false); edge(nc,true); tick(); }
    nc_edge(false);
    if (name=="reopen") { go(990000); nc_edge(true); nc_edge(false); }
    if (name=="post-close") { go(990000); edge(echo,true); tick(); edge(echo,false); tick(); }
    if (name=="observation-gap") { sim::time+=2500; tick(); }
    if (name=="final-pending" || name=="final-race" || name=="final-uart" || name=="final-d7-glitch") {
        go(1029900);
        if (name=="final-pending") { sim::time+=100; edge(echo,true); loop(); dispatch(); }
        else {
            sim::time+=100;
            if (name=="final-race") on_tx_room=[] { edge(echo,true); };
            if (name=="final-uart") on_cycle=[] { U0IR=1u<<UIBD; };
            if (name=="final-d7-glitch") on_pins=[] { on_pins=[] { edge(echo,true); edge(echo,false); }; };
            loop(); dispatch();
        }
    }
    if (name=="high" || name=="between" || name=="wrap" || name=="wrap-micros" || name=="tx-fail") {
        go(1029999);
        assert(!has(kHigh) && !has(kBetween));
        if (name=="tx-fail") Serial.short_tx=true;
        go(1);
        go(20000);
        if (name=="tx-fail") { assert(!has(kHigh) && !has(kBetween)); }
        else {
            if (name=="high") print_report();
            assert(has(name=="high"?kHigh:kBetween));
            assert(mask()==1 && has("d5_evt=2"));
            assert(!has(kNcResult) && has("complete=1") && has("wmin_c=120000"));
            assert(has("watch_us=1000000") && has("low=1"));
            assert(has(name=="high"?"post_evt=1 post_fall=1":"post_evt=0 post_fall=0"));
        }
        no_restart();
    } else {
        after_release();
        if (name=="saturated-tx") { assert(!has(kNcResult)); Serial.room=127; go(20000); assert(mask()==0x10001); }
        if (name=="saturated-echo") { go(20000); assert(has("d7_evt=304") && (mask()&0x4000)); }
        nonconclusive();
    }
}
}

int main(int argc,char** argv) {
    assert(argc==2); const std::string_view name=argv[1];
    if (name=="sticky-error" || name=="sticky-overrun" || name=="raw-control" || name=="raw-snapshot-stop" ||
        name=="prior-error" || name=="prior-overrun" || name=="frame-during-rise" || name=="fifo-during-rise" ||
        name=="nc-only") stop_uart_case(name);
    else if (name.size()==10 && name.substr(0,8)=="passive-" &&
             (name[8]=='O' || name[8]=='C') && (name[9]=='0' || name[9]=='2' || name[9]=='4' || name[9]=='6'))
        passive_free_d7(name[8]=='O',name[9]-'0');
    else if (name=="boot-stop-uart") boot_stop_uart();
    else if (name=="boot-uart-v2") boot_uart_before_begin(1u,0x83u,0x06u);
    else if (name=="boot-uart-v3") boot_uart_before_begin(1u<<USRXD,0x02u,0u);
    else if (name=="boot-uart-fifo-only") boot_uart_before_begin((1u<<USRXD)|1u,0x03u,0x02u);
    else if (name=="boot-uart-break-only") boot_uart_before_begin(0u,0x82u,0x04u);
    else if (name=="echo-immediate" || name=="echo-before-cut" || name=="echo-pending-high") echo_order_case(name);
    else if (name=="deadline-ready") late_ready();
    else if (name.substr(0,9)=="deadline-") deadline_case(name);
    else if (name=="release-limit" || name=="observation-limit" || name=="last-valid-release") release_limit_case(name);
    else if (name=="boot-linked-pullup" || name=="boot-unlinked-pullup" || name=="boot-open-pullup" ||
             name=="boot-nc-during-output" || name=="boot-d7-after-arm") startup_case(name);
    else if (name=="between" || name=="high" || name=="no-release" || name=="bounce" || name=="coalesced" ||
        name=="post-edge" || name=="post-close" || name=="stuck-stop" || name=="saturated-tx" ||
        name=="saturated-echo" || name=="final-pending" || name=="final-race" || name=="observation-gap" ||
        name=="wrap" || name=="wrap-micros" || name=="tx-fail" || name=="timer-concurrent" ||
        name=="timer-pending" || name=="final-uart" || name=="final-d7-glitch" || name=="reopen") {
        if (name=="wrap") sim::time=(1ull<<32)/80-50750; // CCOUNT wraps during first high.
        if (name=="wrap-micros") sim::time=(1ull<<32)-39950; // micros wraps in the command window.
        stop_case(name);
    } else if (name=="full" || name=="late-stop") {
        ready(); arm(); go(3000000);
        assert(rises()==150 && arms==150 && pulses.size()==300);
        for (size_t i=0;i<pulses.size();i+=2) {
            assert(pulses[i].high && !pulses[i+1].high && pulses[i+1].us-pulses[i].us==1500);
            if (i) assert(pulses[i].us-pulses[i-2].us==20000);
        }
        if (name=="late-stop") { nc_edge(true); nc_edge(false); }
        assert(has("complete=150")); nonconclusive();
    } else if (name=="boot-rx" || name=="boot-fifo" || name=="boot-nc" || name=="no-echo" || name=="radio") {
        if (name=="boot-rx") send(kLine);
        if (name=="boot-fifo") U0S=1;
        if (name=="boot-nc") pins|=nc;
        if (name=="no-echo") { pins|=echo; linked=false; }
        if (name=="radio") wifi=1;
        start(); go(40000); assert(!has(kReady) && pulses.empty()); nonconclusive();
    } else if (name=="transient") {
        start(); go(1200); edge(nc,true); edge(nc,false); assert(!bool(pins&nc)); tick();
        go(40000); assert(!has(kReady) && pulses.empty()); nonconclusive();
    } else if (name=="early-stop") {
        ready(); arm(); go(500); stop_now(); nc_edge(false); after_release(); nonconclusive();
    } else if (name=="idle-limit" || name=="ready-fence" || name=="lf-extra" || name=="first-stop-race" ||
               name=="first-uart-race") {
        if (name=="ready-fence") {
            start(); go(30000); assert(has(kReady)); send(kLine); tick();
        } else {
            ready();
            if (name=="idle-limit") { at(10000000); send(kLine); tick(); }
            if (name=="lf-extra") { send(kLine); tick(); go(9999); send("X"); go(1); }
            if (name=="first-stop-race") {
                send(kLine); tick(); on_set=[] { edge(nc,true); }; go(10000);
                assert(rises()==1 && !latch && !arms);
                edge(nc,false); tick(); after_release();
            }
            if (name=="first-uart-race") {
                send(kLine); tick(); on_set=[] { U0IR=1u<<UIOF; }; go(10000);
                assert(rises()==1 && !latch && !arms);
            }
        }
        assert(!arms && (name=="first-stop-race" || name=="first-uart-race" || pulses.empty()));
        nonconclusive();
    } else if (name=="uart-extra" || name=="uart-raw" || name=="uart-sw" || name=="uart-fifo") {
        late_uart(name);
    } else if (name=="old" || name=="partial" || name=="syntax" || name=="readfail" || name=="saturated-rx") {
        ready();
        if (name=="old") { send(kLine); at(sim::time+250000); }
        if (name=="partial") { send("STOP LAB D6\r"); tick(); go(250000); }
        if (name=="syntax") { send("STOP LAB D6 \n"); tick(); }
        if (name=="readfail") { send(kLine); Serial.bad_read=true; tick(); }
        if (name=="saturated-rx") { send(kLine); Serial.overrun=true; U0IR=1u<<UIOF; tick(); }
        assert(pulses.empty() && !arms); finish_bad();
    } else if (name=="stale" || name=="reserve" || name=="just-fresh" || name=="pause-clock" || name=="pause-write") {
        ready();
        if (name=="pause-write") on_set=[] { sim::time+=251; };
        if (name=="pause-clock") {
            send(kLine); at(sim::time+239749);
            // Pause when CCOUNT is sampled for the first front (not at byte RX).
            on_cycle=[] { sim::time+=251; };
            at(sim::time+10000);
        } else first_age(name=="stale"?250000:name=="reserve"?249750:249749);
        if (name=="just-fresh") { assert(arms==1 && rises()==1); go(3000000); nonconclusive(); }
        else {
            assert(arms==0 && rises()==(name=="pause-write"?1u:0u) && !latch);
            finish_bad();
        }
    } else if (name=="concurrent" || name=="concurrent-late") {
        ready(); const auto base=sim::time; send("STOP LAB D6");
        // Inject a byte just after the bounded drain's first empty observation.
        on_available=inject_lf_on_empty;
        if (name=="concurrent") tick(); else at(base+249999);
        assert(Serial.reads==11 && !arms);
        if (name=="concurrent-late") {
            at(base+250000); assert(!arms && !rises() && Serial.reads==11); finish_bad(); return 0;
        }
        go(100); assert(Serial.reads==12);
        go(10000); assert(arms==1 && rises()==1);
        go(3000000); nonconclusive();
    } else if (name=="pending-rise" || name=="mode" || name=="irq-mode" || name=="late-rise" ||
               name=="bad-echo-time" || name=="rise-late-fifo" || name=="rise-echo-pending") {
        start_low();
        const auto due=sim::time+18000;
        go(17900);
        if (name=="pending-rise") {
            sim::time=due; edge(nc,true); edge(nc,false); loop(); dispatch();
            assert(!latch && rises()==1 && !timer_due && !T1C);
            go(5000000);
        }
        if (name=="mode") { GPE|=echo; at(due); }
        if (name=="irq-mode") { GPC(D7)=0; at(due); }
        if (name=="rise-late-fifo") { on_cycle=[] { on_cycle=[] { U0S=1; }; }; at(due); }
        if (name=="rise-echo-pending") { sim::time=due; pending|=echo; loop(); dispatch(); }
        if (name=="late-rise") at(due+251);
        if (name=="bad-echo-time") {
            linked=false; at(due); assert(arms==2);
            // An echo never delivered within the admissible window.
            sim::time=due+301; edge(echo,true); tick();
        }
        assert(!latch && rises()==(name=="bad-echo-time"?2u:1u)); finish_bad();
    } else if (name=="bad-width" || name=="timer-lost" || name=="timer-late" || name=="timer-mode") {
        ready(); arm();
        if (name=="bad-width") { go(1400); edge(echo,false); tick(); }
        else if (name=="timer-mode") { TEIE=0; go(100); }
        else {
            timer_suppressed=true;
            if (name=="timer-late") {
                sim::time+=1526; timer_due=0;
                inside=true; timer(); inside=false; tick();
            } else go(1600);
        }
        assert(rises()==1); finish_bad();
    } else assert(false && "scénario inconnu");
}

#include <Arduino.h>
#include "pulses.hpp"

void setup();
void loop();
namespace {
constexpr uint32_t signal=1u<<D6, sense=1u<<D7, stop=1u<<D5;
constexpr auto ready="PWM LOOP RXFIX D6 OUT D7 IN READY\n";
constexpr auto lock="PWM LOCK ";
constexpr auto done="PWM DONE\n";

void input(const char* line) {
    for (;*line;++line) Serial.in.push_back(*line);
    loop();
}
void advance(uint32_t delta) { sim::us+=delta; loop(); }
void lateByte(char byte,uint32_t delay=0,void (*fault)()=nullptr) {
    static char pending;
    static uint32_t delay_us;
    static void (*on_arrival)();
    pending=byte;
    delay_us=delay;
    on_arrival=fault;
    // The drain sees an empty FIFO, just before the byte arrives.
    Serial.after_available=[] {
        if (!Serial.in.empty()) return;
        Serial.after_available=nullptr;
        sim::us+=delay_us;
        Serial.in.push_back(pending);
        if (on_arrival) on_arrival();
    };
}
void feedback(bool high) {
    assert(!sim::ps && sim::feedback && static_cast<bool>(GPI&sense)!=high);
    GPI^=sense;
    sim::irq(sim::feedback);
}
void noRestart() {
    assert(!sim::outputs && Serial.out.find(lock)!=std::string::npos);
    const auto count=sim::edges.size();
    GPI=GPIE=sim::pending_on_mask=0;
    GPE=signal;
    Serial.overrun=Serial.rx_error=false;
    U0IR=0;
    U0S=0;
    if (sim::timer_ticks) expire();
    advance(30000);
    input("SCOPE REF\n");
    advance(10000);
    advance(20000);
    assert(!sim::outputs && sim::edges.size()==count);
}
void failed(const char* cause) {
    assert(Serial.out.find(done)==std::string::npos);
    assert(Serial.out==std::string(ready)+lock+cause+"\n");
    const auto report=Serial.out;
    noRestart();
    assert(Serial.out==report);
}
} // namespace

// Nouveau processus à chaque scénario : le verrou doit survivre aux défauts,
// aux rétablissements des entrées et à un deuxième ordre, pas au redémarrage.
int main(int argc,char** argv) {
    assert(argc==2);
    const std::string id=argv[1];
    if (id=="wrap") sim::us=UINT32_MAX-45000u;
    if (id=="cycle-wrap") sim::us=UINT32_MAX/80u-45000u;
    if (id=="high" || id=="idle-high") GPI=sense;
    setup(); loop();
    assert(sim::nc && sim::contact && sim::feedback_pullup && sim::feedback && sim::timer);
    assert(GPE==signal && !sim::outputs && !sim::timer_ticks && sim::edges.empty());
    advance(29999);
    assert(Serial.out.empty() && sim::edges.empty());
    advance(1);
    assert(sim::edges.empty());
    assert(Serial.out==ready);
    if (id=="idle" || id=="idle-high") {
        advance(3000000);
        assert(Serial.out==ready && sim::edges.empty() && !sim::timer_ticks);
        return 0;
    }
    if (id=="esc" || id=="esc-only") {
        rc::pwm::Burst burst;
        assert(!burst.start({static_cast<uint16_t>(id=="esc" ? 1500 : 0),1500},sim::us));
        burst.poll(); loop();
        assert(sim::edges.empty()); failed("D7_START"); return 0;
    }
    if (id=="rx-race-extra" || id=="rx-race-extra-limit") {
        if (id=="rx-race-extra-limit") {
            input("SCOPE REF\n");
            lateByte('X');
            advance(10000); // Even when take() would otherwise succeed.
        } else {
            lateByte('X');
            input("SCOPE REF\n");
        }
        assert(sim::edges.empty());
        failed("UART_RX_AFTER_DRAIN"); return 0;
    }
    if (id=="rx-race-error" || id=="rx-race-overrun" || id=="rx-race-stop") {
        if (id=="rx-race-error") lateByte('\n',0,[] { Serial.rx_error=true; });
        if (id=="rx-race-overrun") lateByte('\n',0,[] { Serial.overrun=true; });
        if (id=="rx-race-stop") lateByte('\n',0,[] {
            GPI|=stop;
            sim::irq(sim::contact);
            GPI&=~stop;
        });
        input("SCOPE REF");
        assert(sim::edges.empty());
        failed(id=="rx-race-error" ? "UART_RX_ERROR" :
               id=="rx-race-overrun" ? "UART_OVERRUN" : "D5_STOP"); return 0;
    }
    if (id=="rx-boundary-extra" || id=="rx-boundary-error" || id=="rx-boundary-overrun" ||
        id=="rx-boundary-stop") {
        input("SCOPE REF\n");
        const auto lf=sim::us;
        static const auto fault=id;
        Serial.after_available=[] {
            // Skip the drain's empty observation, then inject just after rxEmpty's snapshot.
            Serial.after_available=[] {
                assert(Serial.in.empty());
                Serial.after_available=nullptr;
                ++sim::us;
                if (fault=="rx-boundary-extra") Serial.in.push_back('X');
                else if (fault=="rx-boundary-error") Serial.rx_error=true;
                else if (fault=="rx-boundary-overrun") Serial.overrun=true;
                else GPI|=stop;
            };
        };
        advance(9999);
        assert(sim::us-lf==10000);
        assert(sim::edges.empty());
        failed(id=="rx-boundary-extra" ? "UART_RX_AFTER_DRAIN" :
               id=="rx-boundary-error" ? "UART_RX_ERROR" :
               id=="rx-boundary-overrun" ? "UART_OVERRUN" : "D5_STOP"); return 0;
    }
    if (id=="rx-boundary-stale") {
        const auto start=sim::us;
        input("SCOPE REF");
        advance(239999);
        input("\n");
        Serial.after_available=[] {
            static unsigned checks=0;
            if (++checks!=3) return; // Let the post-silence RX sample cross the age limit.
            Serial.after_available=nullptr;
            ++sim::us;
        };
        advance(10000);
        assert(sim::us-start==250000 && sim::edges.empty());
        failed("UART_TIMEOUT"); return 0;
    }
    const bool pauseAfterCycle=id=="rx-age-after-ccount";
    const bool pauseBeforeGpos=id=="rx-age-before-gpos";
    const bool nearExpiry=id=="rx-age-accept" || id=="rx-age-reserve" || id=="rx-age-cross" ||
                          pauseAfterCycle || pauseBeforeGpos;
    if (nearExpiry) {
        const auto start=sim::us;
        input("SCOPE REF");
        advance(id=="rx-age-cross" ? 239999 : id=="rx-age-reserve" ? 239750 : 239749);
        input("\n");
        assert(sim::edges.empty() && Serial.out==ready);
        if (id=="rx-age-cross") {
            // Return 249999 from the critical sample but cross the deadline
            // before any GPIO write, with no UART or GPIO ISR delivered.
            sim::after_micros=[] { ++sim::us; };
        }
        if (pauseAfterCycle) {
            // Return the valid 249749 us sample, then pause immediately after
            // the rise's CCOUNT snapshot, with no UART or GPIO ISR delivered.
            sim::after_micros=[] {
                sim::after_cycle_count=[] {
                    assert(sim::ps==15 && sim::edges.empty());
                    sim::us+=251;
                };
            };
        }
        if (pauseBeforeGpos) {
            // Pause at the write itself, even after the last pre-write check.
            sim::before_gpos=[] {
                assert(sim::ps==15 && sim::edges.empty() && !sim::timer_ticks);
                sim::us+=251;
            };
        }
        advance(10000);
        if (pauseAfterCycle || pauseBeforeGpos) {
            assert(sim::us-start==250000);
            if (pauseAfterCycle) assert(sim::edges.empty());
            else {
                assert(sim::edges.size()==2);
                assert(sim::edges[0].us==sim::us && sim::edges[0].high==signal);
                assert(sim::edges[1].us==sim::us && !sim::edges[1].high);
            }
            assert(!sim::outputs && !sim::timer_ticks);
            failed("UART_TIMEOUT"); return 0;
        }
        if (id!="rx-age-accept") {
            assert(sim::us-start==(id=="rx-age-cross" ? 250000u : 249750u));
            assert(sim::edges.empty() && !sim::timer_ticks);
            failed("UART_TIMEOUT"); return 0;
        }
        // The first front is fresh; the already bounded burst crosses 250 ms.
        assert(sim::us-start==249749 && sim::outputs==signal);
    }
    if (id.rfind("rx-first-",0)==0) {
        const bool stale=id=="rx-first-stale";
        const auto start=sim::us;
        if (stale) {
            input("SCOPE REF");
            advance(239999);
            input("\n");
        } else input("SCOPE REF\n");
        const auto lf=sim::us;
        static const auto fault=id;
        Serial.after_available=[] {
            static unsigned checks=0;
            // Delayed ISR: set raw errors after rxEmpty at LF+9999 us, but
            // never deliver the UART callback before the first rise decision.
            const bool raw=fault=="rx-first-raw-frame" || fault=="rx-first-raw-overrun";
            if (++checks!=(raw ? 2u : 3u)) return;
            Serial.after_available=nullptr;
            if (raw) U0IR=1u<<(fault=="rx-first-raw-frame" ? UIFR : UIOF);
            // All other injections follow the last empty snapshot in main.
            else if (fault=="rx-first-fifo") U0S=1u<<USRXC;
            else if (fault=="rx-first-buffer") Serial.in.push_back('X');
            else if (fault=="rx-first-fifo-final") {
                Serial.after_available=[] {
                    assert(sim::ps==15 && !sim::in_isr && !U0S && Serial.in.empty());
                    Serial.after_available=nullptr;
                    U0S=1u<<USRXC; // After even the critical section's Arduino snapshot.
                };
            }
            else {
                // Inject in start(), after main has checked errors and spent the permit.
                sim::after_cycle_count=[] {
                    if (fault=="rx-first-sw-overrun") Serial.overrun=true;
                    else if (fault=="rx-first-sw-error") Serial.rx_error=true;
                    else ++sim::us;
                };
            }
        };
        const bool raw=id=="rx-first-raw-frame" || id=="rx-first-raw-overrun";
        if (raw) {
            advance(9999);
            assert(sim::us-lf==9999 && U0IR && !Serial.overrun && !Serial.rx_error);
            assert(sim::edges.empty() && Serial.out==ready);
            advance(1);
        } else advance(10000);
        if (stale) assert(sim::us-start==250000);
        assert(sim::edges.empty() && !sim::timer_ticks);
        failed(stale ? "UART_TIMEOUT" : id=="rx-first-raw-overrun" || id=="rx-first-sw-overrun" ?
               "UART_OVERRUN" : id=="rx-first-raw-frame" || id=="rx-first-sw-error" ?
               "UART_RX_ERROR" : "UART_RX_AFTER_DRAIN");
        return 0;
    }
    if (id=="rx-empty-race" || id=="rx-race-crlf" || id=="rx-race-fresh" || id=="rx-race-lf-stale" ||
        id=="rx-race-first" || id=="rx-race-first-stale" || id=="rx-race-middle" ||
        id=="rx-race-invalid") {
        const bool first=id=="rx-race-first" || id=="rx-race-first-stale";
        const bool middle=id=="rx-race-middle" || id=="rx-race-invalid";
        if (id=="rx-race-lf-stale") {
            input("SCOPE REF");
            advance(240000); // A later empty observation cannot rejuvenate the prefix.
        }
        const auto before=sim::us;
        lateByte(first ? 'S' : id=="rx-race-invalid" ? 'X' : middle ? 'P' : '\n',1400);
        input(first || id=="rx-race-lf-stale" ? "" : middle ? "SCO" :
              id=="rx-race-crlf" ? "SCOPE REF\r" : "SCOPE REF");
        assert(sim::us-before==1400 && Serial.in.size()==1 && sim::edges.empty());
        assert(rc::pwm::healthy() && Serial.out==ready);
        advance(id=="rx-race-first-stale" ? 248600 : id=="rx-race-lf-stale" ? 8600 :
                id=="rx-race-fresh" ? 238349 : 500); // LF lu à 239749 µs dans le cas frais.
        assert(sim::edges.empty());
        if (id=="rx-race-lf-stale") {
            // The pre-drain tick locks before reading the now-stale LF.
            assert(Serial.in.size()==1 && Serial.in.front()=='\n');
            failed("UART_TIMEOUT"); return 0;
        }
        assert(Serial.in.empty());
        if (id=="rx-race-first-stale" || id=="rx-race-invalid") {
            failed(id=="rx-race-invalid" ? "UART_COMMAND" : "UART_TIMEOUT"); return 0;
        }
        if (first || middle) {
            assert(Serial.out==ready);
            input(first ? "COPE REF\n" : "E REF\n");
        }
    } else if (id=="rx-stale") {
        Serial.in.push_back('S');
        sim::us+=240000;
        input("COPE REF\n");
    } else if (!nearExpiry) {
        if (id=="rx-overrun") Serial.overrun=true;
        if (id=="rx-error") Serial.rx_error=true;
        if (id=="double") input("SCOPE REF\nSCOPE REF\n");
        else if (id=="raw") input("SCOPE 1500\n");
        else input(id=="low" ? "SCOPE LOW\n" : id=="top" ? "SCOPE TOP\n" : "SCOPE REF\r\n");
    }
    if (!nearExpiry) {
        advance(9999);
        assert(sim::edges.empty());
        if (id=="pending") sim::pending_on_mask=sense;
        if (id=="d7-output") GPE|=sense;
        if (id=="d6-input") GPE&=~signal;
        if (id=="stop-level") GPI|=stop;
        advance(1);
    }
    if (id=="high" || id=="pending" || id=="d7-output" || id=="d6-input" ||
        id=="stop-level" || id=="rx-stale" || id=="rx-overrun" ||
        id=="rx-error" || id=="double" || id=="raw") {
        assert(sim::edges.empty());
        failed(id=="high" || id=="pending" ? "D7_START" :
               id=="d7-output" || id=="d6-input" ? "D7_GPIO_MODE" :
               id=="stop-level" ? "D5_STOP" : id=="rx-stale" ? "UART_TIMEOUT" :
               id=="rx-overrun" ? "UART_OVERRUN" : id=="rx-error" ? "UART_RX_ERROR" :
               "UART_COMMAND"); return 0;
    }

    const uint32_t width=id=="low" ? 1450 : id=="top" ? 1550 : 1500;
    const bool bad_capture=id=="missing-rise" || id=="missing-fall" || id=="order" ||
                           id=="short" || id=="long" || id=="period" || id=="period-short";
    const auto t0=sim::us;
    const auto capture_cause=id=="short" || id=="long" ? "D7_WIDTH" :
                             id=="period" || id=="period-short" ? "D7_PERIOD" :
                             id=="order" ? "D7_EDGE" : "D7_MISSING";
    for (unsigned i=0;i<5;++i) {
        if (bad_capture && !sim::outputs) { loop(); failed(capture_cause); return 0; }
        assert(Serial.out==ready && sim::outputs==signal && sim::timer_ticks==5*width);
        assert(sim::edges.size()==2*i+1 && sim::edges.back().us==t0+i*20000u);
        if (id=="stop" || id=="first-cause") {
            feedback(true);
            sim::us+=400;
            GPI|=stop;
            sim::irq(sim::contact);
            assert(!sim::outputs && Serial.out==ready);
            if (id=="first-cause") {
                GPI=0;
                GPE|=sense;
                Serial.rx_error=true;
                Serial.space=0;
                loop();
                assert(!sim::outputs && Serial.out==ready);
                Serial.space=127;
            }
            loop(); failed("D5_STOP"); return 0;
        }
        if (id=="pulse-overdue") { advance(width+26); failed("TIMING_FALL"); return 0; }
        // Aucun couplage automatique : chaque CHANGE entre explicitement
        // après la montée D6 ou après le retour de l'ISR Timer1.
        const uint32_t period_shift=((id=="period" && i==1) || (id=="period-short" && i==0)) ? 301 : 0;
        const uint32_t rise_delay=id=="short" ? 26 : id=="min-width" ? 25 : period_shift;
        const uint32_t fall_delay=id=="long" ? 26 : id=="max-width" ? 25 : id=="fall-lag" ? 2 : period_shift;
        sim::us+=rise_delay;
        if (id=="order" && i==0) GPI|=sense; // Front montant non livré : le premier CHANGE sera descendant.
        else if (id!="missing-rise" && !(GPI&sense)) feedback(true);
        if (bad_capture && !sim::outputs) { loop(); failed(capture_cause); return 0; }
        sim::us=t0+i*20000u+width;
        if (id=="timer-early" || id=="timer-late") {
            sim::us=id=="timer-early" ? sim::us-1 : sim::us+26;
            expire();
            assert(!sim::outputs && Serial.out==ready);
            loop(); failed("TIMING_TIMER1"); return 0;
        }
        expire();
        assert(!sim::outputs && sim::edges.size()==2*i+2 && sim::edges.back().us==sim::us);
        sim::us+=fall_delay;
        if (id!="missing-rise" && id!="missing-fall") feedback(false);
        loop();
        if (bad_capture && Serial.out.find(lock)!=std::string::npos) { failed(capture_cause); return 0; }
        if (id=="rise-late") { advance(20251u-width); failed("TIMING_RISE"); return 0; }
        if (id=="burst-timeout") { advance(100000u-width); failed("TIMING_BURST"); return 0; }
        if (i<4) {
            if (id.rfind("rise-guard-",0)==0 && id.back()==char('2'+i)) {
                static const auto fault=id.substr(11,id.size()-13);
                Serial.after_available=[] {
                    static unsigned checks=0;
                    if (++checks!=2) return; // After the ordinary loop's final RX snapshot.
                    Serial.after_available=nullptr;
                    if (fault=="buffer") Serial.in.push_back('X');
                    else if (fault=="sw-error") Serial.rx_error=true;
                    else if (fault=="sw-overrun") Serial.overrun=true;
                    else if (fault=="fifo") U0S=1u<<USRXC;
                    else if (fault=="raw-overrun") U0IR=1u<<UIOF;
                    else if (fault=="raw-frame") U0IR=1u<<UIFR;
                    else if (fault=="raw-parity") U0IR=1u<<UIPE;
                    else if (fault=="raw-break") U0IR=1u<<UIBD;
                    else if (fault=="raw-timeout") U0IR=1u<<UITO;
                    else Serial.after_available=[] {
                        assert(sim::ps==15 && !sim::in_isr);
                        Serial.after_available=nullptr;
                        if (fault=="fifo-final") U0S=1u<<USRXC;
                        else sim::after_cycle_count=[] {
                            if (fault=="stop") GPIE|=stop;
                            else if (fault=="d7-edge") GPIE|=sense;
                            else if (fault=="d7-mode") GPE|=sense;
                            else assert(false);
                        };
                    };
                };
                advance(20000u-width-fall_delay);
                assert(sim::edges.size()==2*i+2 && !sim::outputs && !sim::timer_ticks);
                assert(!(GPE&sense) || fault=="d7-mode");
                failed(fault=="stop" ? "D5_STOP" : fault=="d7-edge" ? "D7_MISSING" :
                       fault=="d7-mode" ? "D7_GPIO_MODE" :
                       fault.find("overrun")!=std::string::npos ? "UART_OVERRUN" :
                       fault=="buffer" || fault.rfind("fifo",0)==0 ? "UART_RX_AFTER_DRAIN" : "UART_RX_ERROR");
                return 0;
            }
            advance(20000u-width-fall_delay);
        }
    }
    if (bad_capture) { advance(2000); failed(capture_cause); return 0; }
    assert(Serial.out==ready);
    if (id=="extra") {
        ++sim::us;
        feedback(true);
        ++sim::us;
        feedback(false);
        loop();
        advance(2000);
        failed("D7_EDGE"); return 0;
    }
    advance(2000);
    assert(sim::us-t0<100000u && sim::edges.size()==10 && !sim::outputs && !sim::timer_ticks);
    const int offset=id=="fall-lag" ? 2 : id=="max-width" ? 25 : id=="min-width" ? -25 : 0;
    const auto measured=std::to_string(static_cast<int>(width)+offset);
    const auto success=std::string(ready)+"PWM LOOP W="+measured+","+measured+","+measured+","+
                       measured+","+measured+" P=20000,20000,20000,20000\n"+done;
    assert(Serial.out==success);
    advance(20000);
    assert(Serial.out==success && sim::edges.size()==10);
    input("SCOPE REF\n");
    noRestart();
    assert(Serial.out==success+lock+"UART_COMMAND\n");
}

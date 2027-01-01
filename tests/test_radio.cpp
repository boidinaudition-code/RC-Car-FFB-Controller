// Exécute le firmware D1 et la classe Bridge S3. Horloge, SDK et GPIO simulés.
#include "feedback.hpp"
#include "dashboard_state.hpp"
#include "idle_center.hpp"
#include "tuning_menu.hpp"
#include <twi.h>
#include "d1_radio.hpp"
#include <Arduino.h>
#include "d1_nonos.hpp"
#include <iostream>
#include <cmath>
#include "local_pair.hpp"
#include "follow.hpp"

void setup();
void loop();
extern "C" void resetPins();

namespace {
using namespace sim;
unsigned station_us=5000;
unsigned test_phase=0;
bool delayed_start=false;
struct Peer final:rc::radio::Backend {
    bool verify_ack=false, muted=false, mute_telemetry=false;
    uint64_t nonce=20;
    unsigned sent=0, arrivals=0, repeated=0;
    bool encrypted_peer_ready() const override { return true; }
    bool fresh_nonce(std::uint64_t& n) override { n=++nonce; return true; }
    bool tx_available() const { return !delayed_start || sim::time>=200000; }
    bool try_send(rc::contracts::Bytes b) override {
        if(!muted) {
            std::vector<uint8_t> v(b.data,b.data+b.size);
            rxCallback(testPair.station.data(),v.data(),v.size());
        }
        ++sent;
        return true;
    }
    uint32_t poll(rc::radio::Session& station,uint32_t now) {
        station.tick(now);
        if(outbound.size) {
            ++arrivals; const auto first=station.status(now);
            txCallback(testPair.station.data(),muted?1:0);
            if(!muted && !mute_telemetry) station.receive({outbound.bytes.data(),outbound.size},now);
            const auto second=station.status(now);
            if (verify_ack) assert(second.rejected==0);
            if(first.ack_seq && second.ack_seq==first.ack_seq) ++repeated;
            outbound.size=0;
        }
        return now;
    }
} peer;
rc::steer::Bridge<Peer> bridge(peer);
rc::steer::Feedback feedback;
rc::steer::StartupCenter startup;
rc::steer::IdleCenter standby;
bool auto_test=false;
rc::steer::TuningMenu menu;
rc::steer::DashboardState dash;
struct TestStore {
    unsigned writes{};
    rc::steer::Tuning data{};
    bool save(const rc::steer::Tuning& t) { data=t; ++writes; return true; }
} store;
bool use_menu=false;
bool simulate_hold=false, p3=false;
unsigned test_profile=0;
enum class Inject { none, missing_imu, stale_imu, stale_hid };
Inject inject=Inject::none;
unsigned simulated_rx_age=0;
rc::contracts::ProfileSettings tuning{50,5,5,5,5,5};
unsigned hat=8;
constexpr unsigned r3=1u<<10, square=1u<<1;
unsigned previous_buttons=0;
bool batch=false;
int axis=33007;
uint8_t throttle=255,brake=255;
unsigned buttons=0;
bool usb=true;
uint64_t resume_d1=0;
rc::steer::Status last_status;
constexpr unsigned options=1u<<9,share=1u<<8,psbutton=1u<<24;
constexpr unsigned left_paddle=1u<<5,right_paddle=1u<<4;
void tick() {
    dispatch();
    loop();
    dispatch();
    assert(ps==0 && !inside && (enabled==pwm || enabled==both));
}
void send(const std::string& line) {
    for(char c:line) Serial.in.push_back(c);
    tick();
}
void wait_us(uint64_t dt) {
    assert(dt%100==0);
    for(;dt;dt-=100) {
        const auto target=sim::time+100;
        if(timer_due && timer_due<=target) {
            assert(timer_due>=sim::time && (TEIE&TEIE1));
            sim::time=timer_due;
            timer_due=0;
            TEIE&=~TEIE1;
            inside=true;
            timer();
            inside=false;
        }
        sim::time=target;
        if(sim::time%station_us==0 && peerAdded) {
            rc::usb::UsbRuntimeSnapshot u;
            u.state=rc::usb::UsbHostState::NativeReady;
            u.interface_claimed=u.hid_batch_valid=u.last_report_valid=true;
            u.usb_epoch=u.stop_epoch=u.stop_sequence=1;
            u.device={0x046d,0xc24f,0x6401,true,0x81,1,16,64};
            u.last_report_ms=millis();
            const auto bits=hat|(buttons<<4);
            u.last_report_bytes={uint8_t(bits),uint8_t(bits>>8),uint8_t(bits>>16),uint8_t(bits>>24),
                                  uint8_t(axis),uint8_t(axis>>8),
                                  throttle,brake,255,0x80,0x80,0x10};
            u.last_report_valid=usb;
            u.proto_generation=rc::usb::proto::generation.load();
            if(batch && buttons==r3 && !previous_buttons) {
                u.hid_batch.push_back({{8,0,0,0,0xef,0x80,255,255,255},12,millis()-1,1});
                u.hid_batch.push_back({{8,64,0,0,0xef,0x80,255,255,255},12,millis(),1});
            }
            previous_buttons=buttons;
            if(auto_test) {
                namespace p=rc::usb::proto;
                p::Lease old{}; p::mailbox.read(old);
                if (old.current(1)) {
                    assert(old.valid(millis()));
                    if(p::timed_packet(old,axis,false,millis())[6]) u.ffb_state=3;
                }
            }
            last_status=bridge.step(u,millis(),menu.drive_page() && !startup.busy());
            // Profil de mesure distinct du P1 de départ. Le signal est
            // assez fort pour distinguer chaque effet de la quantification.
            if(use_menu) menu.step(u,last_status,true);
            else if(simulate_hold) { last_status.spring=tuning; last_status.profile=p3?2:test_profile; }
            else last_status.spring={50,25,10,75,60,65};
            if (!use_menu) last_status.target=last_status.spring;
            // Timing tests may alter just the timestamp after radio decoding.
            // The loss tests below instead withhold the actual radio frames.
            if(simulated_rx_age && last_status.radio.telemetry) {
                last_status.radio.link_health.last_valid_ms=last_status.now-simulated_rx_age+
                    (station_us==5000 && sim::time%10000==5000 ? 5 : 0);
                if(simulated_rx_age==65) {
                    last_status.radio.telemetry->imu_age_ms=7;
                    u.last_report_ms-=2;
                }
            }
            if(inject==Inject::missing_imu) {
                last_status.radio.telemetry->validity&=~33u;
                last_status.radio.telemetry->imu_age_ms=65535;
            }
            if(inject==Inject::stale_imu) last_status.radio.telemetry->imu_age_ms=15;
            if(inject==Inject::stale_hid) u.last_report_ms-=40;
            if(auto_test) startup.step(u,last_status,feedback.usb_ready(u));
            feedback.step(u,last_status,startup.busy());
            if(auto_test) standby.step(u,last_status,startup,feedback.usb_ready(u),false);
            last_status.dashboard=dash.step(last_status,startup.phase(),startup.reason());
            if(use_menu) menu.persist(store,last_status,u);
            if(last_status.ffb_active) {
                assert(last_status.ffb_requested && last_status.imu_ok &&
                       last_status.local==rc::contracts::State::Armed);
                rc::usb::proto::Lease l{};
                rc::usb::proto::mailbox.read(l);
                assert(l.current(1) && l.valid(millis()));
                assert(std::abs(l.center-33007)<=2175);
                assert(!l.command || (axis-l.target_raw())*l.command>0);
                if (l.turn_origin) {
                    assert(last_status.profile<3 && !l.wall && l.turn_ok());
                    assert(l.target_raw()>=rc::g29range::left(119) && l.target_raw()<=rc::g29range::right(119));
                    assert(l.turn_limit>0 && l.turn_limit<=last_status.spring.gain_pct*255u/100u);
                }
                if(last_status.wheel.steering*last_status.force>0)
                    assert(last_status.profile<3 && !l.wall && l.center!=33007);
                if(l.wall) {
                    const int cap=rc::g29range::wall(axis,true);
                    assert(cap*l.command>0 && std::abs(l.command)<=std::abs(cap));
                    assert(std::abs(l.command)>=std::abs(rc::g29range::wall(axis)));
                }
                else assert(std::abs(last_status.force)<=last_status.spring.gain_pct);
                assert(rc::steer::panel_snapshot(last_status,true).wheel_range_deg==270);
            }
        }
        if(sim::time>=resume_d1) tick();
    }
}
uint64_t last(const std::vector<Edge>& ch) {
    auto n=ch.size();
    if(n%2) --n;
    assert(n>=2 && ch[n-2].high && !ch[n-1].high);
    return ch[n-1].us-ch[n-2].us;
}
void quiet() {
    const auto old=arms;
    wait_us(300000);
    assert(arms==old && !latch && led==HIGH);
}
void idle() {
    assert(!last_status.reverse);
    if(last(gas)!=1500 || last(pulses)!=1500 || last_status.local==rc::contracts::State::Armed) {
        std::cerr << Serial.out.substr(Serial.out.size()>550?Serial.out.size()-550:0) << std::endl;
        assert(false);
    }
}
void arm() {
    axis=33007; throttle=brake=255; buttons=0;
    wait_us(1300000); idle(); assert(last_status.armable);
    buttons=options; wait_us(1100000); idle();
    buttons=0; wait_us(250000);
    if(last_status.local!=rc::contracts::State::Armed || led!=LOW) {
        std::cerr << Serial.out.substr(Serial.out.size()>550?Serial.out.size()-550:0) << std::endl;
        assert(false);
    }
    assert(last(gas)==1500 && !last_status.reverse);
}
void level(int a,int b,unsigned expected) {
    throttle=a; brake=b; wait_us(100000);
    if(last(gas)!=expected) {
        std::cerr << "D7 à " << millis() << " ms, attendu " << expected
                  << ", obtenu " << last(gas) << "\n"
                  << Serial.out.substr(Serial.out.size()>550?Serial.out.size()-550:0) << std::endl;
    }
    assert(last(gas)==expected && last_status.local==rc::contracts::State::Armed);
    assert(last_status.radio.telemetry && last_status.radio.telemetry->esc_pwm_us==expected);
}
void shift(unsigned request) {
    buttons=0; throttle=brake=255;
    wait_us(700000);
    assert(last(gas)==1500 && last_status.radio.telemetry && last_status.radio.telemetry->esc_pwm_us==1500);
    buttons=request; wait_us(80000); buttons=0; wait_us(200000);
    assert(last(gas)==1500 && last_status.local==rc::contracts::State::Armed);
}
void blink_check(bool reverse) {
    // Deux périodes complètes, en évitant de dépendre de la phase de l’horloge.
    unsigned changes=0,previous=0;
    auto old=led;
    for(unsigned i=1;i<=110;++i) {
        wait_us(5000);
        assert(last_status.local==rc::contracts::State::Armed && last_status.reverse==reverse);
        if(led==old) continue;
        if(changes) assert(i-previous>=24 && i-previous<=26);
        ++changes; previous=i; old=led;
    }
    if(reverse) assert(changes==4 || changes==5);
    else assert(changes==0 && led==LOW);
}
#include "frein.inc"
void sport_scenario() {
    arm(); blink_check(false);
    check_short_brake(station_us,20);
    // À l’arrêt, le frein ne doit pas servir de commande de marche arrière.
    level(255,0,1500); level(255,255,1500);
    level(200,255,1595); level(255,0,1500); level(255,255,1500);
    // Un passage fugace à 1 600 µs ne qualifie pas encore un freinage.
    throttle=198;
    for(unsigned i=0;i<500 && last(gas)!=1600;++i) wait_us(100);
    assert(last(gas)==1600);
    level(255,0,1500); level(255,255,1500);
    level(198,255,1600); level(255,124,1250); level(255,0,1000);
    level(255,124,1250); level(255,255,1500);
    // Une seconde pression sans reprise de marche avant reste au neutre.
    const auto first=gas.size()/2;
    level(255,124,1500); level(255,0,1500); level(255,255,1500);
    for(auto i=first*2;i+1<gas.size();i+=2) assert(gas[i+1].us-gas[i].us==1500);
    // Retour dans la zone morte du XL-5. Un réappui ne doit pas enclencher l’AR.
    level(198,255,1600);
    for(size_t i=gas.size()/2-3;i<gas.size()/2;++i)
        assert(gas[2*i+1].us-gas[2*i].us==1600);
    level(255,0,1000); level(255,245,1500); level(255,0,1500); level(255,255,1500);
    // Le droit de commencer un freinage expire après cinq secondes au neutre.
    level(198,255,1600); throttle=255; wait_us(5200000);
    level(255,0,1500); level(255,255,1500);
    level(124,255,1750); level(0,255,2000);
    level(0,124,1250); level(0,255,1500); level(255,255,1500);
    // Ni les deux palettes ni un bouton maintenu sous charge ne changent le sens.
    shift(left_paddle|right_paddle); level(0,255,2000);
    buttons=left_paddle; wait_us(100000);
    throttle=255; wait_us(850000); buttons=0; wait_us(200000);
    level(124,255,1750);
    throttle=255; wait_us(300000); buttons=left_paddle; wait_us(700000);
    buttons=0; wait_us(200000); level(124,255,1750);
    // Même un frein maintenu à l’arrêt interdit de présélectionner le recul.
    level(255,0,1000); wait_us(700000); buttons=left_paddle; wait_us(80000);
    brake=255; wait_us(700000); buttons=0; wait_us(200000); level(124,255,1750);
    // Un nouveau front est accepté au repos, même si le volant est braqué.
    axis=23221; shift(left_paddle); blink_check(true); assert(last(pulses)==1100);
    axis=33007; level(124,255,1400); level(0,255,1300);
    // Aucune impulsion de frein supplémentaire ni aucune séquence automatique.
    const auto stable=gas.size()/2;
    wait_us(650000);
    for(auto i=stable*2;i+1<gas.size();i+=2) assert(gas[i+1].us-gas[i].us==1300);
    level(0,0,1500); level(0,255,1500); level(0,255,1500);
    level(255,0,1500); level(255,255,1500); level(0,255,1300);
    shift(left_paddle); level(0,255,1300);
    shift(left_paddle|right_paddle); level(0,255,1300);
    // Relâcher seulement une des deux palettes ne valide pas non plus un choix.
    throttle=255; wait_us(700000); buttons=left_paddle|right_paddle; wait_us(80000);
    buttons=right_paddle; wait_us(700000); buttons=0; wait_us(200000); level(0,255,1300);
    shift(right_paddle); blink_check(false); level(124,255,1750);
    // Un seul rapport USB avec la palette suffit, même entre deux envois radio.
    unsigned simultaneous=0;
    for(unsigned i=0;i<2;++i) {
        throttle=255; wait_us(700000);
        const auto tx=peer.sent;
        buttons=left_paddle; wait_us(station_us); buttons=0;
        if(peer.sent!=tx) ++simultaneous;
        throttle=0; wait_us(120000);
        assert(last_status.reverse && last_status.local==rc::contracts::State::Armed);
        assert(last(gas)==1300 && last_status.radio.telemetry && last_status.radio.telemetry->esc_pwm_us==1300);
        shift(right_paddle); level(124,255,1750);
    }
    assert(simultaneous==(station_us==5000?1u:2u)); // à 5 ms, un essai entre deux envois
    // Chaque nouvel armement doit repartir en marche avant.
    shift(left_paddle); level(0,255,1300);
    buttons=share; wait_us(150000); idle(); buttons=0; wait_us(800000); idle();
    arm(); level(124,255,1750);
    shift(left_paddle); level(0,255,1300);
    peer.muted=true; wait_us(250000); idle();
    peer.muted=false; wait_us(1500000); idle();
    arm(); level(124,255,1750);
    shift(left_paddle); level(0,255,1300);
    usb=false; wait_us(180000); idle(); usb=true; wait_us(1300000); idle();
    arm(); level(124,255,1750);
    shift(left_paddle); level(0,255,1300);
    buttons=psbutton; wait_us(150000); idle();
    arm(); level(124,255,1750);
    shift(left_paddle); level(0,255,1300);
    edge(nc,true); dispatch(); wait_us(5000); quiet();
    edge(nc,false); dispatch(); throttle=255; wait_us(1300000);
    buttons=options; wait_us(1300000); buttons=0; quiet();
    assert(last_status.local!=rc::contracts::State::Armed && !Serial.reads);
}
void verify_panel() {
    using namespace rc::contracts;
    const auto s=rc::steer::panel_snapshot(last_status,true);
    assert(bool(s.flags&4u)==last_status.imu_ok);
    assert(bool(s.flags&8u)==last_status.ffb_active);
    assert(s.ffb_preference==last_status.ffb_requested);
    assert(s.ffb_permille==last_status.force);
    rc::wire::Codec codec;
    std::array<uint8_t,256> data{};
    UartFrame frame{{UartType::Snapshot,1,2,4},s};
    assert(codec.encode_uart(frame,Direction::StationToCyd,{data.data(),data.size()}).value);
}
void ask_feedback() {
    axis=33007; throttle=brake=255; buttons=0; wait_us(600000);
    batch=true; buttons=r3; wait_us(1120000);
    buttons=0; wait_us(150000); batch=false;
}
int check_spring() {
    rc::usb::proto::Lease l{};
    rc::usb::proto::mailbox.read(l);
    assert(l.current(1) && l.valid(millis()));
    const auto pkt=rc::usb::proto::packet(l,axis,false);
    assert(pkt[0]==0x11 && pkt[1]==0x0b && pkt[4]%17==0 && pkt[6]>0 && pkt[6]<=last_status.spring.gain_pct*255/100);
    verify_panel();
    return int(pkt[6]);
}
void passive() {
    rc::usb::proto::Lease l{};
    rc::usb::proto::mailbox.read(l);
    assert(!l.current(1));
    assert(!last_status.ffb_active && !last_status.ffb_requested && !last_status.force);
    verify_panel();
}
void zero_lease(bool paused,unsigned token) {
    using namespace rc::usb::proto;
    Lease l{};
    mailbox.read(l);
    assert(l.token==token && l.current(1) && l.valid(millis()));
    assert(l.sent_ms==last_status.now && l.rx_ms==last_status.radio.link_health.last_valid_ms);
    assert(!l.command && packet(l,axis,true)[0]==0x13 && packet(l,axis,false)[0]==0x13);
    assert(last_status.ffb_requested && !last_status.force && !feedback.log.cut.why);
    assert(last_status.imu_ok==!paused && last_status.ffb_active==!paused);
    assert(last_status.local==rc::contracts::State::Armed && last(gas)==1500);
    verify_panel();
}
void pause_scenario(const std::string& mode) {
    const unsigned token=rc::usb::proto::generation.load();
    simulate_hold=p3=true;
    const bool centered=mode=="imu_pause_center";
    if(centered) {
        // Reproduire les valeurs du diagnostic au centre avec une excitation
        // synthétique. Le gain et la force restent deux grandeurs distinctes.
        tuning={100,20,0,100,100,0};
        axis=33072;
        sim_imu::raw[1]=1000;
        sim_imu::raw[5]=1286;
        wait_us(600000);
        assert(feedback.log.dynamic==100 && !feedback.log.peak);
        zero_lease(false,token);
    } else {
        tuning={30,20,0,0,100,0};
        for(int i=1;i<=150;i++) { axis=33007-i*20; wait_us(10000); }
        wait_us(400000);
        assert(last_status.force==-6 && check_spring()==15);
    }
    for(unsigned age=5;age<=55;age+=10) {
        simulated_rx_age=age; wait_us(10000);
        assert(last_status.ffb_active && !feedback.log.cut.why);
    }
    assert(last_status.ffb_active && last_status.force==(centered ? 0 : -6));
    simulated_rx_age=65; wait_us(10000);
    zero_lease(true,token);
    assert(last_status.now-last_status.radio.link_health.last_valid_ms==65);
    assert(feedback.pauses==1 && feedback.max_gap==65 && feedback.motion_age(last_status.now)==65535);
    assert(!feedback.current_effect());
    if(mode=="imu_pause_center" || mode=="imu_pause_turn") {
        if(!centered) {
            // Les mouvements pendant le silence, y compris au retour de la
            // première observation fraîche, n'autorisent aucune reprise.
            for(unsigned age:{75u,85u,95u}) {
                simulated_rx_age=age; axis-=35; wait_us(10000); zero_lease(true,token);
            }
            axis-=35;
        }
        // Réception après 69 ms au centre ou 99 ms en braquage, vue 6 ms après son arrivée.
        simulated_rx_age=6; wait_us(10000); zero_lease(false,token);
        assert(feedback.pauses==1 && feedback.max_gap==(centered?69u:99u));
        assert(feedback.motion_age(last_status.now)==65535);
        simulated_rx_age=0;
        for(unsigned i=0;i<100;i++) { wait_us(10000); zero_lease(false,token); }
        sim_imu::raw[1]=sim_imu::raw[5]=0;
        for(int i=0;i<30;i++) { axis-=30; wait_us(10000); }
        assert(last_status.force<0 && check_spring()>0 && !feedback.log.cut.why);
        std::cout << "65 ms, pause sans ressort, retour à zéro puis mouvement G29 OK\n";
        return;
    }
    simulated_rx_age=75;
    const char* reason=nullptr;
    if(mode=="imu_pause_share") { buttons=share; reason="SHARE"; }
    if(mode=="imu_pause_square") { buttons=square; reason="SQUARE"; }
    if(mode=="imu_pause_hid") { inject=Inject::stale_hid; reason="HID_AGE"; }
    if(mode=="imu_pause_missing") { inject=Inject::missing_imu; reason="IMU"; }
    if(mode=="imu_pause_age") { inject=Inject::stale_imu; reason="IMU_AGE"; }
    if(mode=="imu_pause_limit") {
        for(unsigned age:{75u,85u,95u}) {
            simulated_rx_age=age; wait_us(10000); zero_lease(true,token);
        }
        // Une nouvelle observation arrive juste avant le prochain tick,
        // après exactement 100 ms entre deux horodatages radio.
        simulated_rx_age=5; reason="RADIO";
    }
    assert(reason);
    wait_us(10000); passive();
    assert(feedback.log.cut.why && std::string(feedback.log.cut.why)==reason);
    if(mode=="imu_pause_limit") assert(feedback.log.cut.rx==100 && feedback.log.cut.on);
    simulated_rx_age=0;
    buttons=0; inject=Inject::none;
    axis=36000; wait_us(300000); passive();
    assert(std::string(feedback.log.cut.why)==reason);
}
#include "dashboard.inc"
void menu_scenario() {
    auto tap=[](unsigned button, unsigned dpad=8) {
        buttons=button; hat=dpad; wait_us(40000);
        buttons=0; hat=8; wait_us(40000);
        verify_panel();
    };
    auto move=[](unsigned n) {
        while(n--) { axis=30000+(n%2)*12; wait_us(10000); }
    };
    wait_us(4200000); idle();
    assert(last_status.imu_ok && last_status.profile==0 && last_status.spring.gain_pct==5);
    ask_feedback(); arm(); move(75);
    assert(check_spring()==1);
    using rc::contracts::Screen;
    constexpr unsigned l3=1u<<11, plus=1u<<19, dial=1u<<21;
    tap(psbutton); wait_us(1300000); idle(); passive();
    tap(l3);
    assert(last_status.profile==1 && last_status.spring.center_pct==100);
    assert(last_status.menu_event==Screen::Profile);
    tap(0,2); tap(1);
    assert(last_status.page==3 && last_status.edit==1);
    for(int k=0;k<10;k++) tap(dial);
    assert(last_status.candidate==55 && last_status.spring.gain_pct==5);
    tap(1); wait_us(600000);
    assert(last_status.menu_event==Screen::Saved);
    assert(store.data.active==1 && store.data.profiles[1].gain_pct==55);
    tap(8);
    const auto writes=store.writes;
    ask_feedback(); arm(); move(350);
    assert(check_spring()==140);
    tap(0,2); tap(dial);
    assert(last_status.page==1 && !last_status.edit && last_status.spring.gain_pct==55);
    tap(plus); move(150);
    assert(check_spring()==153 && last_status.spring.gain_pct==60 && store.writes==writes);
    assert(last(gas)==1500);
    brake=200; tap(l3); brake=255;
    assert(last_status.menu_event==Screen::ProfilePedals && last_status.profile==1);
    move(150);
    assert(last_status.profile==1);
    // Chaque étape du fondu est acceptée par le modèle, sans perdre le FFB.
    for(const auto goal:{2u,0u,1u}) {
        tap(l3);
        assert(last_status.profile==goal && last_status.menu_event==Screen::Profile);
        for(unsigned n=0;n<55;++n) {
            move(1);
            assert(last_status.ffb_active && last_status.ffb_requested);
            assert(last_status.local==rc::contracts::State::Armed && store.writes==writes);
        }
        assert(last_status.spring.gain_pct==last_status.target.gain_pct);
    }
    tap(psbutton); wait_us(1800000); idle(); passive();
    assert(store.writes==writes+1 && store.data.profiles[1].gain_pct==60);
    assert(store.data.profiles[0].gain_pct==5 && !menu.dirty());
    std::cout << "V11 G29 L3 +/−, P1 -> P2 -> P3, CLIP 1 -> 140 -> 153, FFB et NVS OK\n";
}
#include "holds.inc"
void imu_scenario(const std::string& mode) {
    // Une demande déjà maintenue au démarrage ou pendant la calibration reste sans effet.
    buttons=r3; wait_us(4100000); buttons=0; wait_us(600000);
    idle(); passive();
    if(mode=="imu_recover") {
        assert(Serial.out.find("why=STILL n=")!=std::string::npos);
        assert(Serial.out.find(" mg=0,0,999")!=std::string::npos);
        assert(Serial.out.find("why=OK n=458")!=std::string::npos);
        assert(last_status.imu_ok);
        sim_imu::present=false;
        wait_us(160000);
        assert(!last_status.imu_ok && !last_status.ffb_available);
        buttons=r3;
        sim_imu::present=true;
        wait_us(2600000);
        assert(!last_status.imu_ok);
        wait_us(2200000);
        buttons=0; wait_us(600000);
        assert(last_status.imu_ok && last_status.ffb_available && !last_status.ffb_requested);
        ask_feedback();
        assert(last_status.ffb_requested && !last_status.ffb_active); verify_panel();
        arm(); assert(last_status.ffb_active);
        sim_imu::frozen=true;
        wait_us(90000); passive();
        sim_imu::frozen=false;
        wait_us(4500000);
        assert(!last_status.imu_ok && !last_status.ffb_requested); passive();
        buttons=share; wait_us(200000); buttons=0; wait_us(5000000);
        assert(last_status.imu_ok && last_status.ffb_available && !last_status.ffb_requested);
        idle(); passive();
        return;
    }
    if(mode=="imu_off") {
        assert(!last_status.imu_ok);
        ask_feedback(); arm(); axis=39899; level(124,255,1750); passive(); return;
    }
    assert(last_status.imu_ok && sim_imu::reads>200);
    if(mode=="imu_progress" || mode=="imu_progress_wrap") { hold_scenario(); return; }
    buttons=r3; wait_us(680000); buttons=0; wait_us(600000); passive();
    ask_feedback();
    assert(last_status.ffb_requested && !last_status.ffb_active); verify_panel();
    if(mode=="imu_before_arm") {
        for(unsigned age=5;age<=55;age+=10) {
            simulated_rx_age=age; wait_us(10000);
            assert(last_status.ffb_requested && !last_status.ffb_active);
        }
        simulated_rx_age=65; wait_us(10000); passive();
        assert(!feedback.log.cut.on && feedback.log.cut.why && std::string(feedback.log.cut.why)=="RADIO");
        simulated_rx_age=0; wait_us(200000); passive();
        return;
    }
    arm();
    assert(last_status.ffb_active && !last_status.force);
    if(mode=="imu_cadence") {
        wait_us(500000);
        auto rx=peer.arrivals,tx=peer.sent,dup=peer.repeated;
        auto d6=pulses.size(),d7=gas.size();
        wait_us(60000000);
        assert(last_status.ffb_active && !last_status.force && !feedback.log.cut.why);
        std::cout << "60 s RX " << peer.arrivals-rx << " TX " << peer.sent-tx
        << " ACK repeated " << peer.repeated-dup << " D6 " << (pulses.size()-d6)/2
        << " D7 " << (gas.size()-d7)/2 << std::endl;
        assert(peer.arrivals-rx==6000 && peer.sent-tx==6000);
        assert(peer.repeated-dup==0);
        assert((pulses.size()-d6)==6000 && (gas.size()-d7)==6000);
        return;
    }
    if(mode.rfind("imu_pause_",0)==0) { pause_scenario(mode); return; }
    if (mode=="imu_gap" || mode=="imu_missing" || mode=="imu_age15" || mode=="imu_hid40") {
        wait_us(1500000);
        assert(last_status.ffb_active && !last_status.force && !feedback.log.cut.why);
        const char* expected=nullptr;
        if(mode=="imu_gap") {
            expected="RADIO";
            peer.mute_telemetry=true;
            for(unsigned i=0;i<12 && !feedback.log.cut.why;i++) {
                wait_us(10000);
                const auto age=last_status.now-last_status.radio.link_health.last_valid_ms;
                if(age<60) assert(last_status.ffb_active);
                else if(age<100) zero_lease(true,rc::usb::proto::generation.load());
            }
            peer.mute_telemetry=false;
            assert(feedback.log.cut.rx>=100 && feedback.log.cut.rx<110);
        } else {
            if(mode=="imu_missing") { expected="IMU"; inject=Inject::missing_imu; }
            if(mode=="imu_age15") { expected="IMU_AGE"; inject=Inject::stale_imu; }
            if(mode=="imu_hid40") { expected="HID_AGE"; inject=Inject::stale_hid; }
            wait_us(10000);
            inject=Inject::none;
        }
        assert(feedback.log.cut.on && feedback.log.cut.why && std::string(feedback.log.cut.why)==expected);
        assert(last_status.imu_ok==(mode=="imu_hid40"));
        wait_us(1100000); passive();
        assert(last_status.imu_ok && last_status.local==rc::contracts::State::Armed);
        assert(last_status.radio.remote_state==rc::contracts::State::Armed && last(gas)==1500);
        buttons=share; wait_us(200000); buttons=0; wait_us(200000); idle();
        const auto& c=feedback.log.cut;
        assert(std::string(c.why)==expected && c.raw==33007 && !c.delta && !c.cmd);
        std::cout << "Immobilité, FFB coupé, retour IMU OK en restant armé, puis SHARE. ";
        std::cout << "V9.1 CUT why=" << c.why << " from=ON arm=0 rx=" << c.rx << " imu=" << c.imu
            << " hid=" << c.hid << " dt=" << c.dt << " usb=" << c.usb << " raw=" << c.raw
            << " delta=" << c.delta << " cmd=" << c.cmd << " age=" << (millis()-c.stamp)/1000 << " pk=0 dyn=0\n";
        return;
    }
    if (mode=="imu_v9_mix" || mode=="imu_mix_p1" || mode=="imu_mix_p2") {
        namespace g=rc::g29range;
        simulate_hold=true; p3=mode=="imu_v9_mix"; test_profile=mode=="imu_mix_p2"?1:0;
        tuning={30,20,0,0,100,0};
        auto prime=[]() {
            for(int i=1;i<=50;i++) { axis=33007-i*25; wait_us(10000); }
            axis=33007; wait_us(450000); assert(!last_status.force);
        };
        prime();
        for(int sign : {1,-1}) {
            sim_imu::raw[5]=1286*sign; wait_us(700000);
            assert(-last_status.force*sign==30 && feedback.offset10()*sign>250);
            sim_imu::raw[5]=0; wait_us(600000);
            assert(!last_status.force);
        }
        tuning={30,20,0,100,0,0};
        prime();
        for(int sign : {-1,1}) {
            sim_imu::raw[1]=420*sign; wait_us(650000);
            assert(-last_status.force*sign==30 && feedback.offset10()*sign>250);
            sim_imu::raw[1]=0; wait_us(600000);
            assert(!last_status.force);
        }
        tuning={30,20,0,0,0,100};
        prime();
        sim_imu::raw[2]+=1300;
        int maximum=0;
        for(int n=0;n<30;n++) { wait_us(10000); maximum=std::max(maximum,int(last_status.force)); }
        assert(maximum>=3 && maximum<=30);
        sim_imu::raw[2]-=1300; wait_us(500000);
        assert(!last_status.force && axis==g::center && !feedback.offset10());
        buttons=share; wait_us(180000); passive();
        std::cout << "P" << (p3?3:test_profile+1) << " après mouvement, centre, lacet +/-, latéral +/-, bosse verticale seule OK\n";
        return;
    }
    // 100°/s, sommet de 10°, validation des seuils numériques avant USB.
    if (mode=="imu_latency") {
        namespace g=rc::g29range;
        namespace p=rc::usb::proto;
        simulate_hold=p3=true;
        tuning={30,20,0,100,0,0};
        for(int i=1;i<=65;++i) { axis=g::center-20*i; wait_us(10000); }
        axis=g::center; wait_us(300000+test_phase*1100);
        const auto start=sim::time;
        sim_imu::bank_at=start;
        assert(last_status.ffb_active && !last_status.force && feedback.drive_state(last_status)==1);
        uint64_t first=0,half=0,full=0,angle=0,arrive=0;
        for(int i=0;i<2000;++i){
            wait_us(100);
            const auto t=sim::time-start;
            assert(last_status.ffb_active && feedback.drive_state(last_status)==1);
            if(!arrive && last_status.radio.telemetry->roll_ddeg>0) arrive=t;
            p::Lease l{}; p::mailbox.read(l);
            const auto packet=p::packet(l,axis,false);
            if(!first && packet[6]>0) first=t;
            if(!half && packet[6]>=38) half=t;
            if(!full && packet[6]>=76) full=t;
            if(!angle && feedback.offset10()<=-299) angle=t;
        }
        assert(first && half && full && angle);
        std::cout<<"roll "<<test_phase<<" "<<arrive<<" "<<first<<" "<<half<<" "<<full<<" "<<angle<<"\n";
        return;
    }
    if (mode=="imu_bank_left" || mode=="imu_bank_right" || mode=="imu_bank_wall") {
        namespace g=rc::g29range;
        namespace p=rc::usb::proto;
        simulate_hold=p3=true;
        const int right=mode=="imu_bank_left"?-1:1;
        tuning={30,20,0,100,0,0};
        auto usb_now=[]() {
            p::Lease l{}; p::mailbox.read(l);
            const auto packet=p::packet(l,axis,false);
            if(l.command) assert(packet[0]==0x11 && packet[1]==0x0b);
            else assert(packet[0]==0x13);
            return l;
        };
        auto tilt=[](int start,int finish) {
            for(int i=1;i<=50;++i) {
                const double r=(start+(finish-start)*i/50.)*3.14159265359/180.;
                sim_imu::raw[1]=std::lround(2049*sin(r));
                sim_imu::raw[2]=std::lround(2049*cos(r));
                sim_imu::raw[3]=std::lround(2.*(finish-start)/.07);
                wait_us(10000);
            }
            sim_imu::raw[3]=0; wait_us(400000);
            const int bank=last_status.radio.telemetry->roll_ddeg;
            assert(last_status.imu_ok && std::abs(bank-10*finish)<=6);
        };
        for(int i=1;i<=65;++i) { axis=g::center-20*i; wait_us(10000); }
        axis=g::center; wait_us(300000);
        assert(!last_status.force && !usb_now().command);
        tilt(0,20*right);
        assert(last_status.force*right==30 && feedback.offset10()*right < -265);
        assert(usb_now().extra_k==15 && check_spring()==76);
        std::cout << "Roulis " << last_status.radio.telemetry->roll_ddeg
                  << "/10, centre " << int(last_status.force) << "%, cible "
                  << feedback.offset10() << "/10. ";
        if(mode=="imu_bank_wall") {
            tuning.gain_pct=100;
            for(int i=0;i<100;i++) { axis=g::center-(i%2)*18; wait_us(10000); }
            axis=g::left(130); wait_us(200000);
            assert(usb_now().wall && last_status.force<=-34 && last_status.force>=-38);
            axis=g::left(135); wait_us(100000);
            assert(usb_now().wall && last_status.force==-100 && last(pulses)==1100);
            buttons=square; wait_us(50000); passive();
            std::cout << "Priorité butée avec roulis opposé, puis Carré OK\n";
            return;
        }
        for(int degrees : {-10,0,10}) {
            axis=degrees<0?g::left(-degrees):g::right(degrees);
            wait_us(500000);
            const auto l=usb_now();
            assert(l.command*right>=235 && l.command*right<=300 && !l.wall);
            const auto pkt=p::packet(l,axis,false);
            const int encoded=(pkt[2]*8+((pkt[5]>>1)&7))*32;
            assert(l.center-encoded>=0 && l.center-encoded<=31);
            assert(pkt[2]==pkt[3] && ((pkt[5]>>1)&7)==(pkt[5]>>5));
            assert((encoded-g::center)*right<0 && (axis-encoded)*right>0);
        }
        axis=g::center;
        tilt(right*20,0);
        assert(!last_status.force && !usb_now().command && !feedback.offset10());
        tuning.lateral_pct=0;
        tilt(0,right*20);
        assert(!feedback.offset10() && !usb_now().command && last(gas)==1500);
        std::cout << "sens à -10/0/+10, retour à plat et latéral nul OK\n";
        return;
    }
    if (mode=="imu_wall_hold" || mode=="imu_wall_fault") {
        namespace g=rc::g29range;
        namespace p=rc::usb::proto;
        simulate_hold=p3=true;
        tuning={30,20,0,50,50,10};
        const auto token=p::generation.load();
        auto check=[&](int side,int low,int high) {
            assert(last_status.ffb_active && last_status.ffb_requested && last_status.imu_ok);
            assert(!feedback.log.cut.why && last_status.local==rc::contracts::State::Armed);
            assert(p::generation.load()==token && last(gas)==1500);
            p::Lease l{}; p::mailbox.read(l);
            const auto pkt=p::packet(l,axis,true);
            assert(l.current(1) && l.valid(millis()) && l.wall && side*l.command>0);
            assert(pkt[0]==0x1c && pkt[1]==0x0b && pkt[4]==0xff && pkt[6]>0);
            assert(feedback.requested_k()==15);
            assert(last_status.force*side>=low && last_status.force*side<=high);
            verify_panel();
        };
        for(int side : {1,-1}) {
            auto pos=[&](int ddeg) {
                axis=side==1 ? g::center+(g::right90-g::center)*ddeg/900 :
                               g::center-(g::center-g::left90)*ddeg/900;
                wait_us(10000);
            };
            for(int i=1;i<=128;i++) pos(10*i);
            check(side,9,13);
            pos(1305); check(side,39,45);
            pos(1273); check(side,26,31);
            pos(1303);
            // Exact last two HID positions in the right-hand capture.
            if(side>0) {axis=42985; wait_us(10000); axis=42891; wait_us(10000);}
            else pos(1291);
            check(side,38,44);
            if(mode=="imu_wall_fault") {
                p::note_trip(token,"USB_OUT");
                p::revoke();
                wait_us(20000);
                passive(); assert(feedback.log.cut.why && std::string(feedback.log.cut.why)=="USB_OUT");
                pos(1300); wait_us(500000); passive();
                std::cout << "Révocation USB, diagnostic mémorisé et aucune reprise en butée OK\n";
                return;
            }
            for(int cycle=0;cycle<1000;cycle++) {
                for(int d : {1305,1291,1273,1266,1295,1300}) {
                    pos(d);
                    check(side,19,45);
                }
            }
            pos(1350); wait_us(8000000);
            check(side,100,100);
            assert(last(pulses)==(side<0 ? 1100:1900));
            pos(1400);
            for (int n=0;n<3000;n++) {
                wait_us(10000);
                check(side,100,100);
                assert(last(pulses)==(side<0 ? 1100:1900));
            }
            for(int d=139;d>=124;--d) pos(d*10);
            assert(feedback.wall_pct()==0 && last_status.ffb_active);
            axis=g::center; wait_us(500000);
            assert(!last_status.force && !feedback.offset10());
        }
        buttons=square; wait_us(30000); passive();
        std::cout << "60 s oscillations, 8 s à 135 et 30 s à 140 degrés par côté, sortie sans coupure, Carré OK\n";
        return;
    }
    if (mode=="imu_wall") {
        namespace g=rc::g29range;
        namespace p=rc::usb::proto;
        simulate_hold=true; tuning={5,5,0,0,0,0};
        for(int side : {-1,1}) {
            int previous=0;
            for(int deg : {100,125,127,128,130,133,135,150,180,132,126,124,0}) {
                axis=side<0 ? g::left(deg) : g::right(deg);
                wait_us(100000);
                p::Lease l{}; p::mailbox.read(l);
                auto pkt=p::packet(l,axis,true);
                previous=g::contact(axis,previous);
                if(!previous) {
                    assert(!l.wall && std::abs(last_status.force)<=5);
                } else {
                    assert(l.wall && l.command==previous && l.command*side>0);
                    assert(pkt[0]==0x1c && pkt[1]==0x0b && pkt[4]==0xff);
                    assert(pkt[2]<pkt[3] && !(pkt[5]&17));
                    const int rawclip=std::abs(previous)*255/1000;
                    assert(pkt[6]<=rawclip && pkt[6]>rawclip-8);
                    assert(p::packet(l,g::center,true)[0]==0x13);
                    assert(p::packet(l,side>0?g::left(135):g::right(135),true)[0]==0x13);
                    if(deg>=135) assert(pkt[6]==255 && last(pulses)==(side<0?1100:1900));
                }
                assert(last(gas)==1500);
                verify_panel();
            }
        }
        axis=g::right(136); wait_us(150000);
        assert(feedback.wall_pct()==100);
        for(unsigned age=5;age<=55;age+=10) {
            simulated_rx_age=age; wait_us(10000);
            assert(feedback.wall_pct()==100);
        }
        simulated_rx_age=65; wait_us(10000);
        zero_lease(true,rc::usb::proto::generation.load());
        assert(!feedback.wall_pct());
        std::cout << "Butées G29 signées 127..135, CLIP 255, D6 1100/1900, pause OK\n";
        return;
    }
    if (mode=="imu_lacet" || mode=="imu_lacet_inverse") {
        simulate_hold=p3=true;
        const int side=mode=="imu_lacet"?1:-1;
        tuning={30,20,0,0,100,0};
        sim_imu::raw[5]=side*1286;
        wait_us(600000);
        assert(feedback.log.dynamic>=15 && !feedback.log.peak && !last_status.force);
        sim_imu::raw[5]=0;
        wait_us(800000);
        for(int i=1;i<=150;i++) { axis=33007-side*20*i; wait_us(10000); }
        wait_us(650000);
        auto read=[&](int yaw) {
            sim_imu::raw[5]=side*yaw;
            wait_us(500000);
            assert(last_status.ffb_active && !feedback.log.cut.why && last(gas)==1500);
            const int amplitude=-side*last_status.force;
            assert(amplitude>=-30 && amplitude<=30);
            std::cout << " " << amplitude << "% (" << (amplitude?check_spring():0) << "/255)";
            return amplitude;
        };
        std::cout << "P3 fixe" << side;
        const int base=read(0);
        const int high=read(1286);
        const int low=read(-1286);
        const int again=read(1286);
        const int back=read(0);
        std::cout << "\n";
        assert(base==6 && high==30 && low==-24 && again==high && back==base);
        assert(feedback.log.dynamic>=15 && feedback.log.peak>=10);
        wait_us(2900000);
        assert(read(1286)==base);
        std::cout << " fin de fenêtre à 5 s OK\n";
        buttons=share; wait_us(160000); passive();
        assert(feedback.log.cut.on && std::string(feedback.log.cut.why)=="SHARE");
        assert(feedback.log.dynamic>=15 && feedback.log.peak>=10);
        return;
    }
    if (mode=="imu_hold" || mode=="imu_hold_p3") {
        p3=mode=="imu_hold_p3";
        if(p3) tuning={100,5,100,100,100,100};
        simulate_hold=true;
        const auto token=rc::usb::proto::generation.load();
        unsigned checks=0;
        auto move=[&](int pos) {
            axis=pos; wait_us(10000); ++checks;
            assert(last_status.ffb_active && last_status.ffb_requested && last_status.imu_ok);
            assert(rc::usb::proto::generation.load()==token);
            assert(last(gas)==1500);
            verify_panel();
        };
        for(unsigned cycle=0;cycle<30;cycle++) {
            // Alternance de grands écarts, maintien plus long que 250 ms, retour et petites corrections.
            for(auto pos:{33007,26483,39899,26483,39899,33007,31007,32007,30007}) move(pos);
            for(unsigned i=0;i<100;i++) move(30007);
            for(unsigned i=0;i<100;i++) move(30007+(i%2?25:-25));
        }
        std::cout << checks << " pas, intervalle de commande de 10 ms, repositionnements et opposition sans révocation du FFB.\n";
        buttons=square;wait_us(20000);
        assert(!last_status.ffb_requested && !last_status.ffb_active && last_status.local==rc::contracts::State::Armed);
        assert(feedback.log.cut.on && std::string(feedback.log.cut.why)=="SQUARE");
        const auto first=feedback.log.cut.stamp;
        buttons=share; wait_us(300000); buttons=0; wait_us(1000000); idle(); passive();
        assert(std::string(feedback.log.cut.why)=="SQUARE" && feedback.log.cut.stamp==first);
        ask_feedback(); assert(last_status.ffb_requested && !feedback.log.cut.why);
        assert(!feedback.log.peak && !feedback.log.dynamic);
        std::cout << "Carré 20 ms coupe le FFB en restant armé.\n";
        return;
    }
    if(mode=="imu_fifo") {
        // Retarder le service du D1 entre deux impulsions, sans changer
        // l'horloge de la station ni la cadence de production des mesures.
        for(unsigned i=0;i<1000 && !resume_d1;i++) {
            wait_us(100);
            if(sim_imu::last_burst!=sim::time || sim::timer_due || sim::latch) continue;
            const auto next=sim_imu::origin+((sim_imu::words/2+3ull)*1000000+207)/208;
            if(next-gas[gas.size()-2].us<16800 && next-sim::time<14800) resume_d1=next;
        }
        assert(resume_d1>sim::time);
        sim_imu::status_bits=0x80;
        sim_imu::raw[5]=1286;
        wait_us(500000);
        assert(last_status.imu_ok && last_status.ffb_active && !last_status.force);
        assert(last_status.radio.telemetry->gz>850);
        assert(sim_imu::peak_read>=6 && Serial.out.find("peak=6")!=std::string::npos);
        for(int i=0;i<100;++i) {
            axis=(i%2)?30012:30000;
            wait_us(10000);
        }
        assert(check_spring()>31 && last_status.force<0);
        // Le même état avec un véritable OVR doit couper le FFB.
        sim_imu::status_bits=0xc0;
        wait_us(360000); passive();
        assert(!last_status.imu_ok && last_status.local==rc::contracts::State::Armed);
        assert(Serial.out.find("why=FIFO n=0 fifo=")!=std::string::npos);
        assert(Serial.out.find(" flags=192 dt=")!=std::string::npos);
        sim_imu::status_bits=0;
        sim_imu::raw[5]=0; axis=33007;
        wait_us(3200000); passive(); assert(!last_status.imu_ok);
        buttons=share; wait_us(200000); buttons=0; wait_us(4600000);
        idle(); passive();
        assert(last_status.imu_ok && last_status.ffb_available && !last_status.ffb_requested);
        assert(Serial.out.find(" prev=FIFO,")!=std::string::npos);
        assert(last(gas)==1500 && last(pulses)==1500);
        verify_panel();
        std::cout << "Rattrapage FIFO et lacet, coupure OVR, SHARE, historique et absence de reprise OK\n";
        return;
    }
    // Stabiliser la rampe et le filtre avant toute excitation du capteur.
    for(int i=0;i<285;i++) { axis=(i%2)?30012:30000; wait_us(10000); }
    wait_us(160000);
    const int still=check_spring();
    assert(last_status.force<0 && still==31);
    if(mode=="imu_demo") {
        // Démonstration du guide : même angle, châssis pivoté sans mouvement latéral.
        sim_imu::raw[5]=1286; // env. 90 degrés/s, lacet vers la gauche
        for(int i=0;i<42;i++) { axis=(i%2)?30000:30012; wait_us(10000); }
        const int yaw=check_spring();
        assert(yaw>still && last_status.force<0);
        // Même plafond que P3. À 90°/s, le profil de mesure sature déjà.
        assert(yaw==127 && last_status.force==-50);
        // Une bosse reste perceptible sous le plafond à angle comparable.
        simulate_hold=true; tuning={50,25,10,75,10,65};
        sim_imu::raw[5]=240;
        for(int i=0;i<50;i++) { axis=(i%2)?30000:30012; wait_us(10000); }
        const int soft=check_spring();
        assert(soft>still && soft<yaw);

        sim_imu::raw[2]+=1300;
        bool changed=false;
        for(int i=0;i<14;i++) {
            axis=(i%2)?30000:30012;
            wait_us(10000);
            if(last_status.force!=0 && check_spring()!=soft) changed=true;
        }
        assert(changed);
        std::cout << "Démonstration lacet seul : " << still << " -> " << yaw << "/255, bosse OK\n";
        buttons=square; wait_us(80000); passive();
        return;
    }
    // Virage à gauche, volant à gauche. Le rappel doit être renforcé.
    sim_imu::raw[1]=750; sim_imu::raw[5]=950;
    for(int i=0;i<42;i++) { axis=(i%2)?30000:30012; wait_us(10000); }
    const int corner=check_spring();
    assert(corner>still && last_status.force<0);
    assert(last_status.radio.telemetry->ay>300 && last_status.radio.telemetry->gz>580);
    std::cout << "IMU " << mode << " clip repos " << still << " virage " << corner << " /255\n";
    // Comme en P3, après activation par le mouvement, les effets IMU
    // persistent au centre tant que le virage mesuré reste soutenu.
    axis=33007; wait_us(60000);
    assert(last_status.force<0 && check_spring()>still && feedback.offset10()>0);
    sim_imu::raw[1]=-750; sim_imu::raw[5]=-950;
    for(int i=0;i<36;i++) { axis=(i%2)?36000:36012; wait_us(10000); }
    assert(check_spring()>still && last_status.force>0);
    if(mode=="imu_radio") {
        peer.muted=true; wait_us(110000); passive(); wait_us(200000); idle();
        assert(feedback.log.cut.on && std::string(feedback.log.cut.why)=="RADIO");
        peer.muted=false; wait_us(750000); idle(); passive(); return;
    }
    if(mode=="imu_usb") {
        usb=false; wait_us(120000); passive(); idle();
        usb=true; wait_us(1300000); passive(); idle(); return;
    }
    if(mode=="imu_estop") {
        edge(nc,true); dispatch(); wait_us(200000); passive(); quiet(); return;
    }
    if(mode=="imu_gone") sim_imu::present=false;
    else if(mode=="imu_sleep") sim_imu::frozen=true;
    else if(mode=="imu_square") buttons=square;
    else {
        buttons=share; wait_us(180000); idle(); passive(); buttons=0;
        arm(); axis=28500; wait_us(120000); passive();
        return;
    }
    wait_us(85000); passive();
    assert(last_status.local==rc::contracts::State::Armed);
    buttons=0; sim_imu::present=true; sim_imu::frozen=false;
    level(124,255,1750); passive(); level(255,255,1500);
    wait_us(1300000); passive();
    if(mode=="imu_square") {
        assert(last_status.imu_ok);
        buttons=share; wait_us(150000); idle();
        ask_feedback(); arm(); axis=37000; wait_us(110000); check_spring();
    }
}
void fixture(bool sport) {
    // Identifiants fictifs. Même format que secteur_paire() sous Python.
    testPair={{2,0,0,0,0,1},{2,0,0,0,0,2},6,{1},{2},true};
    std::memcpy(testSlot,"RC6PAIR1",8);
    std::memcpy(testSlot+8,testPair.station.data(),6);
    std::memcpy(testSlot+14,testPair.car.data(),6);
    testSlot[20]=6;testSlot[21]=1;testSlot[37]=2;
    testSlot[53]=sport?1:0;
    // Vecteurs indépendants du décodeur, calculés par zlib.crc32 sur les 60 octets.
    const uint32_t crc=sport?1681450995u:3260017735u;
    for(unsigned i=0;i<4;i++) testSlot[60+i]=uint8_t(crc>>(8*i));
    local_pair::Record rec;
    std::memcpy(rec.bytes,testSlot,64);
    local_pair::Data in;
    assert(rec.decode(in) && in.station==testPair.station && in.car==testPair.car &&
           in.pmk==testPair.pmk && in.lmk==testPair.lmk && in.channel==6 && in.sport==sport);
    for(auto& byte:rec.bytes) {
        byte^=1; assert(!rec.decode(in)); byte^=1;
    }
}
}
int main(int argc,char** argv) {
    using namespace sim;
    const std::string mode=argc>1?argv[1]:"d7";
    peer.verify_ack=mode=="imu_cadence";
    if(argc>2 && std::string(argv[2])=="slow") station_us=10000;
    if(mode=="imu_latency" || mode=="lat") {
        assert(argc==3);
        delayed_start=true;
        test_phase=unsigned(std::atoi(argv[2]));
        assert(test_phase<200u);
    }
    const bool imu_test=mode.rfind("imu",0)==0;
    sim_imu::present=imu_test && mode!="imu_off";
    const bool sport=mode=="imu_dashboard" || mode=="imu_dashboard_wrap" || mode=="lat" || mode=="sport" || mode=="sport_wrap" || mode=="imu_square";
    fixture(sport || mode=="sport_d1");
    if(sport || mode=="sport_s3") bridge.set_sport(true);
    if(mode=="mac") testPair.car[5]=40;
    if(mode=="corrupt") testSlot[63]^=1;
    if(mode=="empty") std::fill_n(testSlot,64,255);
    if(mode=="d5boot") edge(nc,true);
    if(mode=="imu_dashboard_wrap") sim::time=uint64_t(0xffffe100u)*1000;
    if(mode=="imu_progress_wrap") sim::time=uint64_t(0xffffeb10u)*1000;
    if(mode=="imu_wrap") sim::time=uint64_t(0xffffdf00u)*1000;
    if(mode=="wrap" || mode=="sport_wrap") sim::time=uint64_t(0xfffff448u)*1000;
    if (mode=="lat") {
        sim::time=100000+test_phase*100;
    }
    resetting=true;
    resetPins();
    resetting=false;
    setup();
    tick();
    if(mode=="mac" || mode=="corrupt" || mode=="empty") {
        assert(!initialized && !peerAdded);
        send("NEUTRAL\nDRIVE\n"); quiet();
        assert(gas.empty() && pulses.empty());
        std::cout << "Appairage absent, incomplet ou non conforme OK " << mode << "\n";
        return 0;
    }
    assert(initialized && peerAdded && Serial.out.find("RC7 D1 PAIRED")!=std::string::npos);
    // Un changement de phase de 100 us par transition pour couvrir
    // les 20 ms de chacune des deux sorties PWM.
    if(mode=="lat") {
        arm();wait_us(150000);
        for(int i=0;i<200;++i) {
            assert(last_status.local==rc::contracts::State::Armed);
            const auto time0=sim::time;
            const size_t d6=pulses.size(), d7=gas.size();
            const bool step=i%2==0;
            axis=step?39899:33007; throttle=step?124:255;
            wait_us(60100);
            auto first=[&](const std::vector<Edge>& ch,size_t ix){
                for (size_t j=ix;j+1<ch.size();++j) {
                   if(!ch[j].high) continue;
                   const bool pos=ch[j+1].us-ch[j].us>1500;
                   if(step==pos){
                        std::cout<<ch[j].us-time0<<" "<<ch[j+1].us-time0<<" ";
                        return;
                   }
                }
                std::cerr<<i<<" not found ";std::abort();
            };
            std::cout<<"drive "<<test_phase<<" "<<i<<" ";
            first(pulses,d6);first(gas,d7);std::cout<<"\n";
        }
        return 0;
    }
    if(mode=="imu_idle") {
        namespace p=rc::usb::proto;
        auto_test=simulate_hold=p3=true;
        tuning={30,20,5,20,20,10};
        axis=9987; wait_us(4400000);
        assert(startup.phase()==rc::steer::StartupCenter::Phase::Seek && startup.command()<0);
        for(int i=1;i<=200;i++) {axis=9987+(33007-9987)*i/200; wait_us(10000);}
        wait_us(1000000); idle();
        assert(startup.phase()==rc::steer::StartupCenter::Phase::Ok && standby.owns());
        for(bool with_ffb : {true,false,true}) {
            for(int raw:{0,65535,9987,36000,33007}) {
                axis=raw; wait_us(600000);
                p::Lease l{}; p::mailbox.read(l);
                assert(l.current(1) && l.valid(millis()) && standby.owns() && l.center==33007);
                assert(!l.launch && !l.wall && std::abs(l.command)<=140 && l.extra_k==15);
                assert((raw==33007?!l.command:l.command*(raw-33007)>0));
                assert(!last_status.ffb_active && !last_status.ffb_requested);
                idle();
            }
            if(with_ffb) ask_feedback();
            assert(last_status.ffb_requested==with_ffb && standby.owns());
            const unsigned token=p::generation.load();
            arm();
            assert(last_status.ffb_active==with_ffb && !standby.owns());
            assert(!with_ffb || token==p::generation.load());
            axis=36300;wait_us(650000);
            if(with_ffb) assert(check_spring()>0 && last_status.force>0);
            else passive();
            buttons=share;wait_us(200000);buttons=0;
            wait_us(300000);assert(!standby.owns());
            wait_us(1500000);
            assert(standby.owns() && standby.command()>0 && !last_status.ffb_requested);
            idle();
        }
        peer.mute_telemetry=true;wait_us(250000);peer.mute_telemetry=false;
        wait_us(2300000);assert(!standby.owns() && !last_status.ffb_active);passive();
        std::cout << "V9.6 SEEK, HOLD, R3 + OPTIONS, OPTIONS alone, SHARE x3, loss OK\n";
        return 0;
    }
    if(mode=="imu_dashboard" || mode=="imu_dashboard_wrap") {
        use_menu=true;
        dashboard_scenario();
        std::cout << mode << " OK\n";
        return 0;
    }
    if(mode=="imu_menu") { use_menu=true; menu_scenario(); return 0; }
    if(imu_test) {
        imu_scenario(mode);
        std::cout << mode << " OK\n";
        return 0;
    }
    if(mode=="sport_s3" || mode=="sport_d1") {
        wait_us(1800000); idle(); assert(!last_status.armable);
        buttons=options; wait_us(1300000); buttons=0; wait_us(250000);
        throttle=0; wait_us(250000); idle(); assert(!last_status.armable);
        for(size_t i=0;i+1<gas.size();i+=2) assert(gas[i+1].us-gas[i].us==1500);
        std::cout << "Incompatibilité de profil sans armement OK " << mode << "\n";
        return 0;
    }
    if(sport) {
        sport_scenario();
        std::cout << "Palettes, frein et coupures Sport OK " << mode << "\n";
        return 0;
    }
    if(mode=="d5boot") {
        quiet(); edge(nc,false); dispatch();
        buttons=options; wait_us(1400000); buttons=0; quiet();
        assert(gas.empty() && pulses.empty());
        assert(last_status.linked() && last_status.radio.remote_fault==2);
        assert(rc::steer::panel_snapshot(last_status,true).car_fault==2);
        std::cout << "D5 ouvert au démarrage OK\n";
        return 0;
    }
    // Sans câble série ni G29, le XL-5 reçoit déjà son neutre.
    usb=false; wait_us(550000);
    assert(last(gas)==1500 && last(pulses)==1500 && led==HIGH);
    usb=true; buttons=options; wait_us(2300000); buttons=0; wait_us(350000); idle();
    send("DRIVE\nPING\nNEUTRAL\nCAP 1750\n");
    throttle=0; wait_us(220000); idle(); assert(!Serial.reads);
    throttle=255; wait_us(900000);
    buttons=options; wait_us(800000); buttons=0; wait_us(400000); idle();
    // L'appui doit être recommencé après la moindre interruption de repos.
    wait_us(600000);
    buttons=options; wait_us(750000); brake=0; wait_us(100000);
    brake=255; wait_us(800000); buttons=0; wait_us(200000); idle();
    arm();
    if(mode=="d7") {
        shift(left_paddle); blink_check(false); level(124,255,1750);
        shift(right_paddle); blink_check(false); level(255,0,1000);
        level(255,255,1500);
    }
    axis=23221; level(124,255,1750); assert(last(pulses)==1100);
    axis=43345; level(0,255,2000); assert(last(pulses)==1900);
    axis=33007; level(255,255,1500); assert(last(pulses)==1500);
    level(255,124,1250);
    level(255,0,1000);
    level(0,124,1250); level(0,0,1000);
    level(0,255,1500); level(0,255,1500);
    level(255,255,1500); level(0,255,2000);
    // Tous les octets HID et toutes les positions normalisées, dans le sens réel.
    if(mode=="d7") {
        for(int raw=255;raw>=0;--raw) {
            unsigned pct=std::lround(std::lround(1000.*std::max(0,247-raw)/247.)/10.);
            level(raw,255,1500+5*pct);
        }
        level(255,255,1500);
        for(int raw=255;raw>=0;--raw) {
            unsigned pct=std::lround(std::lround(1000.*std::max(0,247-raw)/247.)/10.);
            level(255,raw,1500-5*pct);
        }
        level(255,255,1500); level(0,255,2000);
    }
    peer.muted=true; wait_us(220000); idle();
    buttons=options; peer.muted=false; wait_us(2300000); buttons=0; wait_us(240000); idle();
    arm(); level(0,255,2000); usb=false; wait_us(140000); idle();
    usb=true; wait_us(1300000); idle();
    arm(); level(0,255,2000); buttons=share; wait_us(100000); idle();
    buttons=0; wait_us(1300000); idle();
    arm(); level(255,0,1000); buttons=psbutton; wait_us(100000); idle();
    buttons=0; wait_us(1300000); idle();
    arm(); level(0,255,2000);
    const auto target=mode=="d6"?pwm:echo;
    for(unsigned i=0;i<230 && latch!=target;++i) wait_us(100);
    assert(latch==target);
    if(mode=="missing" || mode=="late") {
        if(mode=="missing") {timer_due=0; wait_us(2400);}
        else {
            sim::time=timer_due+200;
            timer_due=0; inside=true; timer(); inside=false; tick();
        }
        assert(!latch);
        throttle=255; quiet();
        assert(Serial.out.find("RC7 D1 STOP")!=std::string::npos);
        wait_us(1300000);
        assert(last_status.linked() && last_status.radio.remote_fault==1024);
        edge(nc,true); dispatch(); edge(nc,false); dispatch(); quiet();
        assert(last_status.radio.remote_fault==1026);
        std::cout << "Arrêt sur problème timer " << mode << " OK\n";
        return 0;
    }
    wait_us(500);
    edge(nc,true); dispatch();
    if(target==pwm) assert(!latch);
    wait_us(2600); assert(!latch);
    if(target==echo) assert(last(gas)==2000);
    edge(nc,false); dispatch(); quiet();
    throttle=255; wait_us(1300000); buttons=options; wait_us(1300000); buttons=0; quiet();
    assert(Serial.out.find("RC7 D1 STOP")!=std::string::npos);
    assert(last_status.local!=rc::contracts::State::Armed);
    for(size_t i=0;i<gas.size();i+=2) {
        assert(gas[i].high && !gas.at(i+1).high);
        auto width=gas[i+1].us-gas[i].us;
        assert(width>=1000 && width<=2000 && !(width%5));
        if(i) assert(gas[i].us-gas[i-2].us>=20000 && gas[i].us-gas[i-2].us<=22200);
    }
    std::cout << "V7 autonome " << mode << " OK, " << gas.size()/2 << " impulsions D7, " << pulses.size()/2
              << " D6, arrêt sur D" << (target==pwm?6:7) << "\n";
}

// Exécute le firmware D1 et la classe Bridge S3. Horloge, SDK et GPIO simulés.
#include "feedback.hpp"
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
struct Peer final:rc::radio::Backend {
    bool muted=false;
    uint64_t nonce=20;
    unsigned sent=0;
    bool encrypted_peer_ready() const override { return true; }
    bool fresh_nonce(std::uint64_t& n) override { n=++nonce; return true; }
    bool tx_available() const { return true; }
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
            txCallback(testPair.station.data(),muted?1:0);
            if(!muted) station.receive({outbound.bytes.data(),outbound.size},now);
            outbound.size=0;
        }
        return now;
    }
} peer;
rc::steer::Bridge<Peer> bridge(peer);
rc::steer::Feedback feedback;
rc::steer::TuningMenu menu;
struct TestStore {
    unsigned writes{};
    rc::steer::Tuning data{};
    bool save(const rc::steer::Tuning& t) { data=t; ++writes; return true; }
} store;
bool use_menu=false;
unsigned hat=8;
constexpr unsigned r3=1u<<10, square=1u<<1;
unsigned previous_buttons=0;
bool batch=false;
int axis=33007;
uint8_t throttle=255,brake=255;
unsigned buttons=0;
bool usb=true;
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
        if(sim::time%10000==0 && peerAdded) {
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
            last_status=bridge.step(u,millis(),menu.drive_page());
            // Profil de mesure distinct du P1 de départ. Le signal est
            // assez fort pour distinguer chaque effet de la quantification.
            if(use_menu) menu.step(u,last_status,true);
            else last_status.spring={50,25,10,75,60,65};
            feedback.step(u,last_status);
            if(use_menu) menu.persist(store,last_status,u);
            if(last_status.ffb_active) {
                assert(last_status.ffb_requested && last_status.imu_ok &&
                       last_status.local==rc::contracts::State::Armed);
                assert(last_status.wheel.steering*last_status.force<=0);
                assert(std::abs(last_status.force)<=last_status.spring.gain_pct);
            }
        }
        tick();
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
void sport_scenario() {
    arm(); blink_check(false);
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
    axis=26483; shift(left_paddle); blink_check(true); assert(last(pulses)==1100);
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
        buttons=left_paddle; wait_us(10000); buttons=0;
        if(peer.sent!=tx) ++simultaneous;
        throttle=0; wait_us(120000);
        assert(last_status.reverse && last_status.local==rc::contracts::State::Armed);
        assert(last(gas)==1300 && last_status.radio.telemetry && last_status.radio.telemetry->esc_pwm_us==1300);
        shift(right_paddle); level(124,255,1750);
    }
    assert(simultaneous==1); // un essai à l’envoi, un essai entre deux envois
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
    tap(share); wait_us(1300000); idle(); passive();
    tap(0,2); tap(0,4); tap(1); tap(1u<<21); tap(1);
    assert(last_status.profile==1 && last_status.spring.center_pct==100);
    tap(0,0); tap(1);
    for(int k=0;k<10;k++) tap(1u<<21);
    tap(1); tap(8);
    wait_us(600000);
    assert(store.data.active==1 && store.data.profiles[1].gain_pct==55);
    const auto writes=store.writes;
    ask_feedback(); arm(); move(350);
    assert(check_spring()==140);
    tap(0,2); tap(1); tap(1u<<21); tap(1u<<21);
    assert(last_status.edit==1 && last_status.candidate==60 && last_status.spring.gain_pct==55);
    tap(1); move(150);
    assert(check_spring()==153 && last_status.spring.gain_pct==60 && store.writes==writes);
    assert(last(gas)==1500);
    tap(share); wait_us(1800000); idle(); passive();
    assert(store.writes==writes+1 && store.data.profiles[1].gain_pct==60);
    assert(store.data.profiles[0].gain_pct==5 && !menu.dirty());
    std::cout << "P1 -> P2, 55 -> 60 %, CLIP 1 -> 140 -> 153, sauvegarde désarmée OK\n";
}
void imu_scenario(const std::string& mode) {
    // Une demande déjà maintenue au démarrage ou pendant la calibration reste sans effet.
    buttons=r3; wait_us(4100000); buttons=0; wait_us(600000);
    idle(); passive();
    if(mode=="imu_off") {
        assert(!last_status.imu_ok);
        ask_feedback(); arm(); axis=39899; level(124,255,1750); passive(); return;
    }
    assert(last_status.imu_ok && sim_imu::reads>200);
    buttons=r3; wait_us(680000); buttons=0; wait_us(600000); passive();
    ask_feedback();
    assert(last_status.ffb_requested && !last_status.ffb_active); verify_panel();
    arm();
    assert(last_status.ffb_active && !last_status.force);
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
        // Une bosse en virage doit modifier la consigne à angle comparable.
        sim_imu::raw[2]+=1300;
        bool changed=false;
        for(int i=0;i<14;i++) {
            axis=(i%2)?30000:30012;
            wait_us(10000);
            if(last_status.force!=0 && check_spring()!=yaw) changed=true;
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
    axis=33007; wait_us(60000); assert(!last_status.force);
    sim_imu::raw[1]=-750; sim_imu::raw[5]=-950;
    for(int i=0;i<36;i++) { axis=(i%2)?36000:36012; wait_us(10000); }
    assert(check_spring()>still && last_status.force>0);
    if(mode=="imu_radio") {
        peer.muted=true; wait_us(80000); passive(); wait_us(200000); idle();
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
    const bool imu_test=mode.rfind("imu",0)==0;
    sim_imu::present=imu_test && mode!="imu_off";
    const bool sport=mode=="sport" || mode=="sport_wrap" || mode=="imu_square";
    fixture(sport || mode=="sport_d1");
    if(sport || mode=="sport_s3") bridge.set_sport(true);
    if(mode=="mac") testPair.car[5]=40;
    if(mode=="corrupt") testSlot[63]^=1;
    if(mode=="empty") std::fill_n(testSlot,64,255);
    if(mode=="d5boot") edge(nc,true);
    if(mode=="imu_wrap") sim::time=uint64_t(0xffffdf00u)*1000;
    if(mode=="wrap" || mode=="sport_wrap") sim::time=uint64_t(0xfffff448u)*1000;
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
    axis=26483; level(124,255,1750); assert(last(pulses)==1100);
    axis=39899; level(0,255,2000); assert(last(pulses)==1900);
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
            sim::time=timer_due+180;
            timer_due=0; inside=true; timer(); inside=false; tick();
        }
        assert(!latch);
        throttle=255; quiet();
        assert(Serial.out.find("RC7 D1 STOP")!=std::string::npos);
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

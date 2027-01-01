// Exécute le pilote du D1 avec le bus simulé et de vrais registres de télémétrie.
#include "imu.hpp"
#include <iostream>
#include <string>
using namespace sim_imu;
using rc::contracts::Telemetry;
namespace {
imu::Driver driver;
uint64_t t0;
void run(unsigned us,bool disarmed=true) {
    for(unsigned t=0;t<us;t+=100) {
        const auto period=(sim::time-t0)%20000;
        // Marges des deux créneaux, avec D7 2 ms et D6 1,9 ms.
        if(period>=4000 && period<18000) driver.poll(micros(),disarmed);
        sim::time+=100;
    }
}
Telemetry get() {
    Telemetry t{};
    t.esc_pwm_us=1750; t.steering_pwm_us=1100; t.validity=12;
    driver.append(t,micros());
    assert(t.esc_pwm_us==1750 && t.steering_pwm_us==1100);
    return t;
}
void absent() {
    const auto t=get();
    assert(t.validity==12 && t.imu_age_ms==0xffff);
    assert(!(t.ax||t.ay||t.az||t.gx||t.gy||t.gz));
}
void start() {
    present=true; frozen=incorrect_tag=overrun=false; identity=0x6c;
    raw={0,0,2049,10,-10,5};
    status_bits=0; forced_depth=-1; wrong_slot=bad_second=false;
    driver=imu::Driver{};
    t0=sim::time;
}
void ready() {
    driver.begin();
    run(2100000); absent();
    run(300000);
    const auto t=get();
    assert(t.validity==45 && t.imu_age_ms<15);
    assert(driver.calibrated() && driver.progress()==458 && std::string(driver.reason())=="OK");
    assert(!(t.ax||t.ay||t.az||t.gx||t.gy||t.gz));
    assert(registers[0x12]==0x44 && registers[0x10]==0x54 && registers[0x11]==0x5c);
    assert(registers[9]==0x55 && registers[10]==6);
}
}
int main() {
    start(); present=false; driver.begin(); run(3000000); absent();
    start(); identity=0x6b; driver.begin(); run(3000000); absent();
    start(); sim::time=0xffe00000u; t0=sim::time; ready(); // repli micros()
    // Seuil d'alerte FIFO ou compteur de cadence seuls : aucune coupure,
    // y compris si plusieurs paires attendent lors d'une impulsion PWM.
    for(unsigned flags:{0x00,0x10,0x80,0x90}) {
        status_bits=flags;
        for(unsigned n=0;n<5000;++n) { run(1000,false); assert(get().validity==45); }
    }
    assert(driver.peak_words()>=4 && driver.peak_words()<=8 && double_reads);
    status_bits=0;
    // 0,25 g à gauche, vitesse de lacet +70 °/s, capteur horizontal.
    raw[1]=512; raw[5]+=1000; run(500000,false);
    auto t=get(); assert(t.validity==45);
    assert(t.ay>=243 && t.ay<=247 && t.gz>=698 && t.gz<=702);
    raw[1]=-512; raw[5]-=2000; run(500000,false);
    t=get(); assert(t.validity==45);
    assert(t.ay<=-243 && t.ay>=-247 && t.gz<=-698 && t.gz>=-702);
    // Gel, saturation, retrait, mauvais tag ou FIFO en dépassement.
    sim::time+=15000; absent(); run(100000); absent();
    for(unsigned error=0;error<5;++error) {
        start(); ready();
        if(error==0) frozen=true;
        if(error==1) raw[4]=32113;
        if(error==2) present=false;
        if(error==3) incorrect_tag=true;
        if(error==4) overrun=true;
        run(30000,false); absent();
        assert(std::string(driver.status(micros()))=="OFF");
        present=true; frozen=incorrect_tag=overrun=false;
        run(300000); absent();
    }
    // Vérifier les causes mémorisées, y compris le compteur FIFO sur dix bits.
    for(unsigned flags:{0x08,0x20,0x40,0x01}) {
        start(); ready();
        status_bits=flags;
        run(30000,false); absent();
        assert(driver.event_current() && driver.last_event().flags==flags);
        assert(std::string(driver.reason())==(flags==1?"LAG":"FIFO"));
        if(flags==1) assert(driver.last_event().words>=256);
        status_bits=0;
        const auto initial=resets;
        run(1200000,false); absent(); assert(resets==initial);
        run(2700000); assert(resets==initial+1 && get().validity==45);
        assert(!driver.event_current() && driver.last_event().flags==flags);
    }
    for(unsigned fault:{0,1}) {
        start(); ready();
        wrong_slot=fault==0;
        bad_second=fault==1;
        if(bad_second) forced_depth=4;
        run(30000,false); absent();
        assert(driver.event_current() && std::string(driver.reason())=="TAG");
    }
    start(); driver.begin();
    raw[2]=-2049; run(2800000); absent();
    raw[2]=2049; raw[4]=400; run(2800000); absent();
    raw[4]=0; run(2800000,false); absent();
    run(2400000); assert(get().validity==45);
    std::cout << "D1 LSM6DSOX, calibration, signes, perte de mesures et repli horloge OK\n";
}

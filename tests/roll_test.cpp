// Depuis la racine du dépôt avec le double I²C de la carte.
// g++ -std=c++17 -I tests/host -I d1/include tests/roll_test.cpp -o /tmp/roll && /tmp/roll
#include "imu.hpp"
#include <cassert>
#include <cmath>

using Vec=std::array<double,3>;
constexpr double rad=3.141592653589793/180.;
constexpr double mount_bank=-8.*rad,mount_pitch=1.5*rad;
const Vec forward{cos(mount_pitch),-sin(mount_pitch)*sin(mount_bank),-sin(mount_pitch)*cos(mount_bank)};
const Vec left{0,cos(mount_bank),-sin(mount_bank)};
const Vec upright{sin(mount_pitch),cos(mount_pitch)*sin(mount_bank),cos(mount_pitch)*cos(mount_bank)};
imu::Driver driver;
bool disarmed=true;

// Accélérations en g, vitesse en degrés/s et biais gyro sur les trois axes.
void sample(const Vec& axis,double rate,const Vec& tilt,double angle,double side=0) {
    for(int i=0;i<3;i++) {
        const double g=cos(angle*rad)*upright[i]+sin(angle*rad)*tilt[i]+side*left[i];
        sim_imu::raw[i]=std::lround(2049*g);
        sim_imu::raw[i+3]=std::lround(rate*axis[i]/.07)+(i+1)*3;
    }
    const auto words=sim_imu::words;
    while(sim_imu::words==words) {
        sim::time+=500;
        driver.poll(micros(),disarmed);
        assert(sim::time-sim_imu::last_burst<500000);
    }
    assert(sim_imu::words==words+2);
}
void expect(double angle) {
    rc::contracts::Telemetry t{};
    driver.append(t,micros());
    assert(t.validity==33);
    assert(std::abs(t.roll_ddeg-angle*10)<=2);
}
void roll(double a,double b) {
    for(int i=1;i<=208;i++) {
        const double angle=a+(b-a)*i/208;
        sample(forward,b-a,left,angle);
        expect(angle);
    }
}
int main() {
    sim_imu::present=true;
    driver.begin();
    for(int i=0;i<500;i++) sample(forward,0,left,0);
    expect(0);
    disarmed=false;
    roll(0,20);
    for(int i=0;i<208*10;i++) { sample(forward,0,left,20); expect(20); }
    roll(20,-60);
    roll(-60,0);
    // Virage à plat avec une force latérale de 0,35 g.
    for(int i=0;i<208;i++) { sample(upright,125,left,0,.35); expect(0); }
    for(int i=0;i<208;i++) { sample(upright,0,left,0,-.35); expect(0); }
    // Tangage pur autour de Y. La composante sur X change de signe.
    for(int i=1;i<=208;i++) { sample(left,30,forward,-30.*i/208); expect(0); }
    for(int i=1;i<=208;i++) { sample(left,-30,forward,-30.*(208-i)/208); expect(0); }
    roll(0,15);
    rc::contracts::Telemetry t{};
    t.roll_ddeg=150;
    driver.append(t,micros()+15000);
    assert(t.roll_ddeg==0 && t.validity==0);
    puts("Roulis D1 OK");
}

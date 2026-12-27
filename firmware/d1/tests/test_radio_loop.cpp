// Real radio sketch, NONOS adapter, session, safety and codec. No RF or hardware.
#define RC_D1_BENCH 1
#define ARDUINO_ESP8266_WEMOS_D1MINIPRO 1
#include "../src/main.cpp"
#include <cstdio>

namespace {
using namespace rc::contracts;
struct StationIo final : rc::radio::Backend {
    uint64_t nonce=1000;
    d1::Packet last;
    bool encrypted_peer_ready() const override { return true; }
    bool fresh_nonce(uint64_t& v) override { v=++nonce; return true; }
    bool try_send(Bytes b) override {
        assert(rxCallback && b.size<=d1::Buffer{}.size());
        std::copy_n(b.data,b.size,last.bytes.begin());
        last.size=b.size;
        replay();
        return true;
    }
    void replay() { rxCallback(testPair.station.data(),last.bytes.data(),uint8_t(last.size)); }
};
StationIo io;
rc::radio::Session station(rc::radio::Role::Station,io);

void unqualified(const Telemetry& t) {
    const auto required=rc::safety::bit(Fault::ImuInvalid)|rc::safety::bit(Fault::ConfigInvalid)|
                        rc::safety::bit(Fault::PwmUnsafe);
    assert(t.state==State::Failsafe && (t.fault_mask&required)==required);
    assert(!t.validity && !t.local_accel_cap_pct && t.imu_age_ms==0xffff);
    assert(!t.ax && !t.ay && !t.az && !t.gx && !t.gy && !t.gz);
    assert(t.steering_pwm_us==0xffff && t.esc_pwm_us==0xffff);
}

void oneLoop() {
    const auto before=yields;
    loop();
    const auto& out=controller.output();
    assert(yields==before+1 && d6Input && d7Input && pullup && risingEdge);
    assert(!out.pwm && !out.run && !out.center_allowed && !out.can_begin && !out.service_allowed);
    assert(!out.steer_us && !out.esc_us);
    unqualified(out.telemetry);
    if (outbound.size) {
        txCallback(testPair.station.data(),0);
        station.receive({outbound.bytes.data(),outbound.size},clock_ms);
        outbound.size=0;
    }
}

void hello() {
    assert(station.begin(clock_ms));
    station.tick(clock_ms);
}

void traffic(bool present) {
    unsigned raw=0,status=0;
    if (!present) Wire.regs[0x0f]=0;
    for (clock_ms=0; clock_ms<=4500; ++clock_ms) {
        Serial.drain(1);
        Serial.lines.clear();
        if (clock_ms==499) hello();
        if (clock_ms>500 && clock_ms%20==1) assert(station.send_command({},clock_ms));
        oneLoop();
        if (clock_ms<=500) continue;
        assert(controller.healthy());
        const auto obs=station.observation(clock_ms);
        assert(obs.session.valid && obs.telemetry);
        unqualified(*obs.telemetry);
        for (const auto& line : Serial.lines) {
            if (line.find("RAW ")==0) {
                ++raw;
                assert(imu.fresh(clock_ms));
                assert(line=="RAW seq="+std::to_string(imu.sample().seq)+" age=0ms A=0,0,0 G=0,0,0\r\n");
            } else {
                ++status;
                assert(line.find("D1 BANC PWM=OFF NC=CLOSED edges=0 IMU=")==0);
                assert(line.find(present ? "IMU=ok@6A RF=ACK " : "@00 RF=ACK ")!=std::string::npos);
                assert(line.find("state=3 faults=")!=std::string::npos);
            }
        }
    }
    std::fprintf(stderr,"Radio 4s IMU=%s: TX=%u RAW=%u status=%u\n",present ? "on" : "off",transmissions,raw,status);
    // OFFER, initial telemetry, then every 20 ms after the first command at 501.
    assert(transmissions==2+(4500-501)/20);
    assert(raw==(present ? 200u : 0u) && status==4);
}

void faultsUnderLoad() {
    unsigned before=transmissions;
    std::vector<std::string> statuses;
    for (clock_ms=4501; clock_ms<=8050; ++clock_ms) {
        const auto t=clock_ms;
        const bool blocked=t<=4531 || (t>=6200 && t<=6500) || (t>=7001 && t<=7020);
        Serial.drain(1);
        if (blocked) Serial.space=1;
        Serial.lines.clear();
        Serial.writes=0;
        if (t==4501) {
            assert(station.send_command({},t)); // pending RX, edge between two D5 reads
            risingEdge();
        }
        if (t==5999 || t==6200 || t==7100) hello();
        if (t==6001 || t==6121 || (t>=6202 && t<7000 && t%20==2) || t==7102)
            assert(station.send_command({},t));
        if (t==6075) io.replay(); // duplicate must not extend 6001 + 120
        if (t==6200) before=transmissions;
        if (t==7000) {
            for (unsigned i=0; i<6; ++i) {
                Wire.regs[0x22+2*i]=uint8_t(-32112);
                Wire.regs[0x23+2*i]=uint8_t(uint16_t(-32112)>>8);
            }
        }
        if (t==7001) { ncLevel=1; risingEdge(); }
        if (t==7021) {
            std::fill_n(Wire.regs+0x22,12,0);
            Serial.space=128;
        }
        if (t==7050) ncLevel=LOW;
        if (t==7103) { before=transmissions; encryptedCount=0; }
        if (t==7104) encryptedCount=1; // no implicit recovery, no fallback
        oneLoop();
        if (blocked) assert(!Serial.writes);
        if (t<=4531) {
            assert(!controller.linked() && transmissions==before && edges==1);
            assert(stop.closed()==(t==4531));
            assert(controller.output().telemetry.fault_mask&rc::safety::bit(Fault::StopNc));
        }
        if (t==6000) assert(controller.linked() && !controller.healthy());
        if (t==6120 || (t>=6202 && t<=7000) || t==7102) assert(controller.healthy());
        if (t==6121) assert(active && !controller.linked()); // expiry precedes fresh RX
        if (t==6500) assert(transmissions==before+2+(6500-6202)/20);
        if (t==7000) assert(Serial.lines.size()==1 && !Serial.fragment.empty());
        if (t>=7001 && t<7080) assert(!stop.closed() && !controller.linked());
        if (t==7021) assert(Serial.lines.size()==1 && Serial.fragment.empty());
        if (t>=7103) {
            assert(!controller.linked() && !active && !peerAdded && WiFi.current==WIFI_OFF);
            assert(!rxCallback && !txCallback && transmissions==before);
        }
        for (const auto& line : Serial.lines) if (line.find("D1 BANC ")==0) statuses.push_back(line);
    }
    assert(statuses.size()==4);
    assert(statuses[0].find("RF=WAIT ")!=std::string::npos);
    assert(statuses[1].find("RF=SYNC ")!=std::string::npos);
    assert(statuses[2].find("NC=CLOSED edges=1 IMU=ok@6A RF=ACK ")!=std::string::npos);
    assert(statuses[3].find("NC=CLOSED edges=2 IMU=ok@6A RF=FAULT ")!=std::string::npos);
    std::puts("Radio loop: WAIT/SYNC/ACK/FAULT, blocked UART, NC, expiry at 120 ms, Failsafe OK");
}
} // namespace

int main(int argc,char** argv) {
    assert(argc==1 || (argc==2 && std::string(argv[1])=="--no-imu"));
    testPair=local_pair;
    ncLevel=LOW;
    setup();
    assert(active && peerAdded && txCallback && rxCallback);
    traffic(argc==1);
    if (argc==1) faultsUnderLoad();
}

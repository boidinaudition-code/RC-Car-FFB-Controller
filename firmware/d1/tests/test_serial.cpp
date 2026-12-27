// Exercise the actual sketch twice (banc, radio), including the IMU freshness gate.
#define RC_D1_BENCH 1
#define ARDUINO_ESP8266_WEMOS_D1MINIPRO 1
#include "../src/main.cpp"
#include <cstdio>

#ifdef RC_D1_RADIO
static const char* expectedRf="WAIT";
#else
static const char* expectedRf="OFF";
#endif
static std::string expectedStatus();

static void freshnessAndWrap() {
    Wire.regs[0x22]=0xff; Wire.regs[0x23]=0xff;
    Wire.regs[0x28]=42;
    unsigned raw=0,status=0;
    for (clock_ms=0; clock_ms<=2100; ++clock_ms) {
        Serial.drain(1);
        Wire.regs[0x1e]=clock_ms%5==0 ? 3 : 0;
        loop();
        if (clock_ms==100) { Serial.lines.clear(); continue; }
        if (clock_ms<100) continue;
        for (const auto& line : Serial.lines) {
            if (line.find("RAW ")==0) {
                ++raw;
                assert(clock_ms==100+20*raw);
                assert(line=="RAW seq="+std::to_string(imu.sample().seq)+" age=0ms A=42,0,0 G=-1,0,0\r\n");
            } else {
                ++status;
                assert(line==expectedStatus());
                assert(line.find("D1 BANC PWM=OFF NC=STOP edges=0 IMU=ok@6A RF=")==0);
            }
        }
        Serial.lines.clear();
    }
    assert(raw==100 && status==2);
    // The sample from 2100 is still fresh, but was already sent.
    Wire.regs[0x1e]=0;
    Serial.space=127;
    clock_ms=2120; loop();
    assert(Serial.lines.empty());
    Wire.regs[0x1e]=3;
    clock_ms=2140; Serial.space=1; loop();
    clock_ms=2141; Serial.space=127; loop();
    assert(Serial.lines.empty()); // no retry between slots
    clock_ms=2160; loop();
    assert(Serial.lines.size()==1);
    Serial.lines.clear();
    Wire.regs[0x1e]=0;
    clock_ms=2210; loop(); // exact expiry, IMU restarts
    assert(Serial.lines.empty());
    for (clock_ms=2211; clock_ms<2400; ++clock_ms) loop();
    Wire.regs[0x1e]=3;
    clock_ms=2417; Serial.space=127; loop(); // late slot
    assert(Serial.lines.size()==1);
    Serial.lines.clear();
    clock_ms=2436; Serial.space=127; loop();
    assert(Serial.lines.empty());
    clock_ms=2437; loop();
    assert(Serial.lines.size()==1);
    Serial.lines.clear();
    // Restart IMU across a long pause; both deadlines are overdue.
    for (clock_ms=UINT32_MAX-212; clock_ms<UINT32_MAX-12; ++clock_ms) {
        Serial.space=127;
        loop();
    }
    Serial.lines.clear();
    Serial.space=127;
    loop(); // UINT32_MAX-12: regular slot
    assert(Serial.lines.size()==1 && Serial.lines[0].find("RAW ")==0);
    Serial.lines.clear();
    Serial.space=127;
    clock_ms=6; loop(); // only 19 ms since last slot
    assert(Serial.lines.empty());
    clock_ms=7; loop();
    assert(Serial.lines.size()==1 && Serial.lines[0].find("RAW ")==0);
    Serial.lines.clear();
    Wire.regs[0x1e]=0;
    for (clock_ms=8; clock_ms<=2007; ++clock_ms) {
        Serial.space=127;
        loop();
    }
    assert(Serial.lines.size()==2);
    for (const auto& line : Serial.lines) assert(line.find("D1 BANC ")==0);
}

static void setLongAxes(unsigned count) {
    const uint16_t word=uint16_t(-32112); // just below the saturation threshold
    for (unsigned i=0; i<count; ++i) {
        Wire.regs[0x22+2*i]=uint8_t(word);
        Wire.regs[0x23+2*i]=uint8_t(word>>8);
    }
}

// Re-probe the real IMU driver after a long gap. Both timers are overdue at t=0.
static uint32_t startTrace(bool present=true,bool longLines=false) {
    imu=d1::Imu{};
    Wire=TestWire{};
    Wire.begin(D2,D1);
    if (!present) Wire.regs[0x0f]=0;
    if (longLines) setLongAxes(6);
    edges=longLines ? UINT32_MAX : 0;
    Serial.space=TestSerial::capacity;
    return clock_ms+10000u;
}

static void stepAt(uint32_t now,int freeBytes) {
    clock_ms=now;
    Serial.lines.clear();
    Serial.writes=0;
    Serial.space=freeBytes;
    loop();
    assert(Serial.lines.size()<=2 && Serial.writes<=2);
    const auto& out=controller.output();
    assert(!out.pwm && !out.run && !out.steer_us && !out.esc_us);
}

static void fifoBoundary() {
    const uint32_t base=startTrace();
    for (unsigned t=0; t<=200; ++t) stepAt(base+t,128);
    assert(Serial.lines.size()==1 && Serial.lines[0].find("RAW ")==0);
    const int n=int(Serial.lines[0].size());
    // Same sequence width in each of these slots.
    stepAt(base+220,n);
    assert(Serial.lines.empty());
    stepAt(base+240,n+1);
    assert(Serial.lines.size()==1 && int(Serial.lines[0].size())==n && Serial.space==1);
    std::printf("FIFO RAW: n=%d refused, n+1 accepted\n",n);
}

static std::string expectedStatus() {
    const auto& t=controller.output().telemetry;
    char expected[128];
    std::snprintf(expected,sizeof expected,"D1 BANC PWM=OFF NC=STOP edges=%lu IMU=%s@%02X RF=%s state=%u faults=%lX\r\n",
                  (unsigned long)edges,imu.status(),unsigned(imu.address()),expectedRf,unsigned(t.state),(unsigned long)t.fault_mask);
    return expected;
}

static bool cadence(unsigned step,bool present,bool longLines=false,bool transient=false,bool shifted=false) {
    const uint32_t base=transient ? 0 : startTrace(present,longLines);
    unsigned raw=0,status=0,together=0,rawBytes=0,statusBytes=0;
    uint32_t rawAt=0,statusAt=0,seq=0;
    for (unsigned t=0; t<=4500; t+=step) {
        if (shifted && t==400) continue; // next slot at 401: status due 1 ms BEFORE RAW
        const bool wide=longLines || (transient && (t==1000 || t==1020));
        if (transient && wide) setLongAxes(6);
        if (transient && t==1040) std::fill_n(Wire.regs+0x22,12,0);
        Serial.drain(step);
        stepAt(base+t,Serial.space);
        if (t<=500) continue; // measure four seconds after settling
        if (transient && t==1000) {
            assert(Serial.lines.size()==1 && Serial.lines[0].find("RAW ")==0);
            assert(Serial.space==1 && !Serial.fragment.empty() && expectedStatus().find(Serial.fragment)==0);
        }
        if (transient && t==1020) {
            assert(Serial.lines.size()==2 && Serial.lines[0]==expectedStatus());
            assert(Serial.lines[1].find("RAW ")==0 && Serial.fragment.empty());
        }
        if (Serial.lines.size()==2) ++together;
        for (const auto& line : Serial.lines) {
            if (line.find("RAW ")==0) {
                assert(present && imu.fresh(clock_ms));
                assert(!raw || (t-rawAt>=20 && seq!=imu.sample().seq));
                seq=imu.sample().seq;
                const std::string axes=wide ? "-32112,-32112,-32112" : "0,0,0";
                assert(line=="RAW seq="+std::to_string(seq)+" age=0ms A="+axes+" G="+axes+"\r\n");
                rawAt=t;
                rawBytes=line.size();
                ++raw;
            } else {
                assert(line==expectedStatus());
                assert(line.find(present ? "IMU=ok@6A RF=" : "@00 RF=")!=std::string::npos);
                assert(!status || (Serial.statusStart-statusAt>=1000 && Serial.statusStart-statusAt<=1020));
                statusAt=Serial.statusStart;
                statusBytes=line.size();
                ++status;
            }
        }
    }
    std::fprintf(stderr,"4s RF=%s step=%u IMU=%s axes=%s: RAW=%u status=%u together=%u\n",
                 expectedRf,step,present ? "on" : "off",transient ? "1000+1020" : shifted ? "shifted" : longLines ? "long" : "short",raw,status,together);
    const unsigned period=((20+step-1)/step)*step;
    const unsigned slots=present ? 4500/period-500/period : 0;
    if (status!=4) return false;
    if (present) assert((rawBytes+statusBytes>127)==longLines);
    if (present && step==20 && together!=4) return false;
    return raw==slots && Serial.fragment.empty();
}

static void collisionAndWrap() {
    startTrace();
    const uint32_t base=UINT32_MAX-990;
    for (unsigned t=0; t<=999; ++t) stepAt(base+t,128);
    assert(Serial.lines.empty()); // both deadlines one millisecond away across wrap
    stepAt(base+1000,128);
    assert(Serial.lines.size()==2 && Serial.lines[0].find("RAW ")==0);
    const auto status=Serial.lines[1];
    assert(status.find("D1 BANC ")==0);
    const int n=int(status.size());
    for (unsigned t=1001; t<=1980; ++t) stepAt(base+t,128);
    Wire.regs[0x1e]=0; // duplicate sample: RAW must not suppress the status
    stepAt(base+2000,n);
    assert(Serial.lines.empty() && Serial.writes==0);
    stepAt(base+2001,n+1);
    assert(Serial.lines.size()==1 && Serial.lines[0]==status && Serial.space==1);
    std::printf("FIFO status: n=%d refused, n+1 accepted\n",n);
    Wire.regs[0x1e]=3;
    for (unsigned t=2002; t<=2980; ++t) stepAt(base+t,128);
    assert(Serial.lines.size()==1);
    const int pair=int(Serial.lines[0].size())+n;
    stepAt(base+3001,pair); // short pair under pressure: no status prefix
    assert(Serial.lines.size()==1 && Serial.lines[0].find("RAW ")==0 && Serial.space==n);
    for (unsigned t=3021; t<=5021; t+=20) {
        stepAt(base+t,1); // prolonged blockage: no writes, no queued measurements
        assert(Serial.lines.empty());
    }
    onOpen(); // the pending status must reflect the current STOP counter
    stepAt(base+5041,128);
    assert(Serial.lines.size()==2 && Serial.lines[0].find("RAW ")==0 && Serial.lines[1]==expectedStatus());
    stepAt(base+5042,128);
    assert(Serial.lines.empty());
    stepAt(base+5061,128);
    assert(Serial.lines.size()==1 && Serial.lines[0].find("RAW seq="+std::to_string(imu.sample().seq)+" ")==0);

    // Four wide axes and a four-digit sequence fill exactly 127 bytes with status.
    setLongAxes(4);
#ifdef RC_D1_RADIO
    // WAIT is one byte wider than OFF: shorten one signed axis by one digit.
    Wire.regs[0x22]=uint8_t(-3211);
    Wire.regs[0x23]=uint8_t(uint16_t(-3211)>>8);
#endif
    for (unsigned t=5062; t<=6041; ++t) stepAt(base+t,128);
    assert(Serial.lines.size()==2 && Serial.space==1);
    assert(Serial.lines[0].size()+Serial.lines[1].size()==127);
    edges=10; // 128-byte pair: send 127 bytes now, just the final LF later
    for (unsigned t=6042; t<=7041; ++t) stepAt(base+t,128);
    assert(Serial.lines.size()==1 && Serial.lines[0].find("RAW ")==0 && Serial.space==1);
    assert(Serial.fragment==expectedStatus().substr(0,n));
    stepAt(base+7042,1);
    assert(Serial.writes==0);
    stepAt(base+7043,2);
    assert(Serial.lines.size()==1 && Serial.lines[0]==expectedStatus() && Serial.space==1);
    std::puts("FIFO pair: 127 accepted, 128 split at CR/LF, strict guard on suffix");
}

static void blockedSuffix() {
    startTrace(true,true);
    const uint32_t base=UINT32_MAX-1010; // partial status straddles rollover
    for (unsigned t=0; t<=1000; t+=20) stepAt(base+t,128);
    const auto snapshot=expectedStatus();
    assert(Serial.lines.size()==1 && Serial.lines[0].find("RAW ")==0 && Serial.space==1);
    assert(!Serial.fragment.empty() && snapshot.find(Serial.fragment)==0);
    assert(snapshot.size()-Serial.fragment.size()<=maxRaw+maxStatus-fifo);
    onOpen(); // counter changes while the frozen status is on the wire
    for (unsigned t=1020; t<=3060; t+=20) {
        stepAt(base+t,1);
        assert(!Serial.writes && Serial.lines.empty());
    }
    stepAt(base+3061,4);
    assert(Serial.space==1 && Serial.lines.empty());
    stepAt(base+3062,128);
    assert(Serial.lines.size()==1 && Serial.lines[0]==snapshot && Serial.fragment.empty());
    stepAt(base+3079,128);
    assert(!Serial.writes); // no replay at relief
    stepAt(base+3080,128);
    assert(Serial.lines.size()==1 && Serial.lines[0].find("RAW seq="+std::to_string(imu.sample().seq)+" ")==0);
    Wire.regs[0x1e]=0; // lose the IMU: no stale RAW, status must continue
    unsigned statuses=0;
    for (unsigned t=3100; t<=5200; t+=20) {
        stepAt(base+t,128);
        for (const auto& line : Serial.lines) {
            assert(line==expectedStatus() && t>=4062);
            ++statuses;
        }
    }
    assert(statuses==2 && Serial.fragment.empty());
    std::puts("Partial status: wrap, STOP edge, stalled FIFO, resume, IMU loss OK");
}

static void suffixBoundary() {
    constexpr int longestRaw=sizeof("RAW seq=4294967295 age=49ms A=-32112,-32112,-32112 G=-32112,-32112,-32112\r\n")-1;
    static_assert(maxRaw==longestRaw && fifo==127);
#ifdef RC_D1_RADIO
    constexpr int longest=sizeof("D1 BANC PWM=OFF NC=CLOSED edges=4294967295 IMU=absent@00 RF=FAULT state=255 faults=FFFFFFFF\r\n")-1;
    static_assert(maxStatus==longest);
#else
    static_assert(maxStatus==92);
#endif
    constexpr int bound=maxRaw+maxStatus-fifo;
    const uint32_t base=startTrace(true,true);
    for (unsigned t=0; t<=980; t+=20) stepAt(base+t,128);
    assert(Serial.lines.size()==1 && Serial.lines[0].find("RAW ")==0);
    const int n=int(Serial.lines[0].size()+expectedStatus().size())-bound;
    stepAt(base+1000,n); // the suffix would be one byte too long
    assert(Serial.lines.size()==1 && Serial.fragment.empty());
    stepAt(base+1020,n+1);
    const auto status=expectedStatus();
    assert(Serial.lines.size()==1 && Serial.space==1 && status.size()-Serial.fragment.size()==bound);
    stepAt(base+1040,128);
    assert(Serial.lines.size()==2 && Serial.lines[0]==status && Serial.lines[1].find("RAW ")==0);
    assert(Serial.fragment.empty());
    std::printf("RF=%s: suffix %d accepted, %d refused; next RAW OK\n",expectedRf,bound,bound+1);
}

int main() {
#ifdef RC_D1_RADIO
    testPair=local_pair;
#endif
    setup();
    assert(d6Input && d7Input && pullup && risingEdge);
    bool ok=cadence(20,true,false,true); // exact 0,20,...,4500 ms review trace, edges=0
    startTrace();
    freshnessAndWrap();
    for (unsigned step : {1u,11u,20u}) {
        ok &= cadence(step,true);
        ok &= cadence(step,false);
        ok &= cadence(step,true,true);
    }
    ok &= cadence(1,true,true,false,true);
    assert(ok);
    fifoBoundary();
    collisionAndWrap();
    blockedSuffix();
#ifdef RC_D1_RADIO
    encryptedCount=0; // terminal failure, never send cleartext
    expectedRf="FAULT";
    assert(cadence(20,true,true) && cadence(11,false));
    assert(!active && !peerAdded && WiFi.current==WIFI_OFF);
#endif
    suffixBoundary();
}

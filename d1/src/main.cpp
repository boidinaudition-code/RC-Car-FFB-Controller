// Rustler V7. D1 autonome, lecture de la paire en flash, aucun ordre reçu sur USB.
#if !defined(RC_D1_G29_TEST) || !defined(ARDUINO_ESP8266_WEMOS_D1MINIPRO) || defined(DEBUG_ESP_PORT)
#error Dedicated D1 mini Pro steering image required
#endif
#include "d1_radio.hpp"
#include "follow.hpp"
#include "local_pair.hpp"
#include <Arduino.h>
#include "d1_nonos.hpp"
#include "imu.hpp"
#include <core_version.h>
#include <cstdio>
extern "C" {
#include <ets_sys.h>
}
#ifndef ARDUINO_ESP8266_RELEASE_3_1_2
#error Requires ESP8266 Arduino 3.1.2
#endif
static_assert(D5==14 && D6==12 && D7==13 && F_CPU==80000000L);
static_assert(RX==3 && NUM_DIGITAL_PINS==17);
extern "C" void resetPins() {
    // Conserver la fonction RX de GPIO3 pendant le démarrage.
    for(uint8_t p=0;p<NUM_DIGITAL_PINS;++p)
        if(!isFlashInterfacePin(p) && p!=RX) pinMode(p,INPUT);
}

namespace {
constexpr unsigned nc=1u<<D5, out=1u<<D6, esc=1u<<D7;
volatile bool d5stop=false, high=false, timer_fault=false;
volatile unsigned sending=0, nominal=0;
volatile uint32_t rise_tick=0;
volatile uint32_t last_esc_nominal=0, last_esc_cycles=0;
uint32_t last_rise=0, last_esc=0;
bool esc_output=false;
struct Lock {
    uint32_t old;
    Lock() { old=xt_rsil(15); }
    ~Lock() { xt_wsr_ps(old); }
};
inline __attribute__((always_inline)) void low() {
    GPOC=out|esc;
    high=false;
    sending=0;
}
inline __attribute__((always_inline)) void trip() {
    d5stop=true;
    // D6 tombe immédiatement. Ne pas tronquer une impulsion D7 vers la zone
    // de marche arrière. Timer1 termine celle en cours, aucune ne redémarre.
    if(sending!=esc) low();
}
void IRAM_ATTR contact(void*,void*) {
    const uint32_t saved=xt_rsil(15);
    if((GPIE|GPI)&nc) {
        trip();
        GPIEC=nc;
    }
    xt_wsr_ps(saved);
}
void IRAM_ATTR fall() {
    const uint32_t saved=xt_rsil(15);
    const bool running=high;
    const bool was_esc=sending==esc;
    low();
    const uint32_t elapsed=ESP.getCycleCount()-rise_tick;
    if(running && was_esc) { last_esc_nominal=nominal; last_esc_cycles=elapsed; }
    if(running && elapsed>(nominal+120u)*80) timer_fault=true;
    if((GPIE|GPI)&nc) trip();
    xt_wsr_ps(saved);
}
// Impulsions décalées, un seul front de fin en attente à la fois.
// Timer1 du banc V4, diviseur 16, armé une fois par impulsion.
void IRAM_ATTR __attribute__((noinline)) rise(unsigned mask,unsigned width) {
    const Lock lock;
    if((GPIE|GPI)&nc) trip();
    if(d5stop || timer_fault || high) return;
    if(mask==esc) {
        if(width<follow::min_esc || width>follow::max_esc || !esc_output) return;
    } else if(mask!=out || width<follow::min_left || width>follow::max_right) return;
    high=true;
    sending=mask;
    nominal=width;
    rise_tick=ESP.getCycleCount();
    GPOS=mask;
    timer1_write(width*5);
    if(mask==esc) last_esc=micros();
    else last_rise=micros();
    if((GPIE|GPI)&nc) trip();
}

d1::NonOs sdk;
d1::Radio<d1::NonOs> radio(sdk);
rc::radio::Session session(rc::radio::Role::Car, radio);
follow::Control pilot;
imu::Driver motion;
d1::Mac mac{};
bool paired=false;
// Deux télémétries par période nominale de commande. L'ACK de commande
// peut se répéter. Aucun rattrapage en rafale si l'émetteur est occupé.
constexpr uint32_t telemetry_period_ms=10;
uint32_t last_state=0,last_poll=0,last_tx=0;

bool pair_local() {
    local_pair::Record rec{};
    local_pair::Data in{};
    const bool ok=ESP.flashRead(0x48000u,rec.bytes,sizeof rec.bytes) &&
        rec.decode(in) && in.car==mac;
    bool started=false;
    if(ok) {
        d1::Pair cfg{in.station,in.car,in.channel,in.pmk,in.lmk,true};
        pilot.set_sport(in.sport);
        started=radio.begin(cfg);
        local_pair::clear(&cfg,sizeof cfg);
    }
    local_pair::clear(&in,sizeof in);
    return started;
}
void telemetry() {
    auto t=pilot.telemetry();
    if(!pilot.locked()) motion.append(t,micros());
    session.set_local_telemetry(t);
}
bool imu_window(uint32_t now,uint32_t until) {
    return !high && !d5stop && !timer_fault && now-last_esc<until && now-last_rise<until;
}
void poll_radio() {
    session.set_outputs_safe(!pilot.active && !high);
    telemetry();
    static d1::Packet p;
    for(unsigned i=0;i<d1::RxQueue::capacity && radio.pop(p);++i) {
        session.receive_at({p.bytes.data(),p.size},p.ms,millis());
        pilot.consume(session,millis());
        session.set_outputs_safe(!pilot.active && !high);
        telemetry();
    }
    const uint32_t now=millis();
    pilot.consume(session,now);
    if(radio.fault()) pilot.radio_fault();
    if(pilot.link && now-last_tx>=telemetry_period_ms && radio.canSend()) {
        // Si un retard coïncide avec l'envoi, lire avant de publier, après
        // les commandes radio et seulement si les deux fronts sont loin.
        // append() revérifie l'âge réel après la lecture, même en rattrapage.
        const uint32_t us=micros();
        if(imu_window(us,17000) && motion.refresh_due(us))
            motion.poll(us,!pilot.active);
        if(timer_fault) pilot.missed_fall();
        if(d5stop) pilot.stop_d5();
        telemetry();
        const auto tx=millis();
        if(session.send_telemetry(tx)) last_tx=tx;
        else pilot.radio_fault();
    }
}
// La LED intégrée (GPIO2, active à zéro) ne commande aucune sortie du véhicule.
void state(uint32_t now) {
    const bool on=paired && !d5stop && !timer_fault && pilot.link &&
        (pilot.running() ? (!pilot.reverse() || (now%250u)<125u) : (now%1000u)<250u);
    digitalWrite(LED_BUILTIN,on?LOW:HIGH);
    if(now-last_state<250 || Serial.availableForWrite()<96) return;
    last_state=now;
    char buf[126];
    const uint32_t sample_time=micros();
    int len=std::snprintf(buf,sizeof buf,"RC7 D1 %s link=%u D6=%u D7=%u pulse=%u/%u imu=%s D5=%u fault=%u why=%s n=%u",
        !paired?"PAIR_ERROR":pilot.locked()?"STOP":pilot.running()?(pilot.reverse()?"RUN_AR":"RUN_AV"):pilot.active?"ARM":"IDLE",
        unsigned(pilot.link),paired?pilot.steering_us():0u,paired?pilot.throttle_us():0u,
        unsigned(last_esc_nominal),unsigned((last_esc_cycles+40u)/80u),motion.status(sample_time),
        unsigned((GPI&nc)!=0),unsigned(pilot.fault_mask()),motion.reason(),motion.progress());
    if(len<=0 || unsigned(len)>=sizeof buf-1) return;
    auto add=[&](const char* format,auto... args) {
        const auto room=sizeof buf-unsigned(len);
        const int n=std::snprintf(buf+len,room,format,args...);
        if(n>0 && unsigned(n)<room) len+=n;
    };
    const auto& e=motion.last_event();
    if(motion.event_current()) {
        add(" fifo=%u flags=%u dt=%u",e.words,e.flags,unsigned(e.dt));
    } else if(motion.measuring() && !pilot.locked() && !pilot.active) {
        add(" mg=%d,%d,%d",motion.rest_mg(0),motion.rest_mg(1),motion.rest_mg(2));
    } else if(motion.calibrated() && !pilot.locked()) {
        add(" peak=%u",motion.peak_words());
        if(e.reason) add(" prev=%s,%u,%u,%u",e.reason,e.words,e.flags,unsigned(e.dt));
    }
    buf[len++]='\n';
    if(Serial.availableForWrite()>len) Serial.write((const uint8_t*)buf,len);
}
void pulse_or_report() {
    // Après lecture valide de la paire, émettre le neutre dès le démarrage,
    // avant tout dialogue avec le G29 et après une perte de liaison.
    const unsigned gas=pilot.throttle_us();
    if(gas && !esc_output && !d5stop) {
        const Lock lock;
        GPOC=esc;
        pinMode(D7,OUTPUT);
        esc_output=true;
    }
    const auto now=micros();
    if(gas && now-last_esc>=20000) {
        rise(esc,gas);
        if(high && sending==esc) pilot.pulse_started(gas,millis());
    }
    else if(pilot.steering_us() && now-last_rise>=20000) rise(out,pilot.steering_us());
    else {
        // Lire le capteur entre les impulsions, en laissant une marge avant chaque voie.
        if(imu_window(now,18000))
            motion.poll(now,!pilot.active);
        state(millis());
    }
}
} // namespace

void setup() {
    low();
    pinMode(D5,INPUT_PULLUP);
    pinMode(D7,INPUT);
    {
        const Lock lock;
        ETS_GPIO_INTR_DISABLE();
        GPC(D7)&=~(15u<<GPCI);
        GPIEC=nc;
        ETS_GPIO_INTR_ATTACH(contact,nullptr);
        GPC(D5)=(GPC(D5)&~(15u<<GPCI))|(CHANGE<<GPCI);
        ETS_GPIO_INTR_ENABLE();
        const uint32_t initial=GPI&nc;
        pinMode(D6,OUTPUT);
        if(initial || ((GPI|GPIE)&nc)) trip();
    }
    timer1_disable();
    timer1_isr_init();
    timer1_attachInterrupt(fall);
    timer1_enable(TIM_DIV16,TIM_EDGE,TIM_SINGLE);
    Serial.begin(115200,SERIAL_8N1);
    Serial.setDebugOutput(false);
    pinMode(LED_BUILTIN,OUTPUT);
    digitalWrite(LED_BUILTIN,HIGH);
    WiFi.persistent(false);
    if(WiFi.mode(WIFI_STA) && wifi_get_macaddr(STATION_IF,mac.data())) {
        wifi_station_disconnect();
        paired=pair_local();
    }
    if(paired) motion.begin();
    Serial.println(paired?"RC7 D1 PAIRED":"RC7 D1 ERROR PAIR/RADIO");
    telemetry();
}
void loop() {
    if(high) {
        // Secours si l'interruption de fin ne survient pas.
        if(ESP.getCycleCount()-rise_tick>(nominal+120u)*80) {
            const Lock lock;
            if(high) { low(); timer_fault=true; }
        }
        return;
    }
    if(!d5stop && ((GPI|GPIE)&nc)) trip();
    if(timer_fault) pilot.missed_fall();
    if(d5stop) pilot.stop_d5();
    const uint32_t now=millis();
    if(paired && now!=last_poll) {
        last_poll=now;
        poll_radio();
    }
    if(!paired) { state(now); return; }
    if(timer_fault) pilot.missed_fall();
    if(d5stop) pilot.stop_d5();
    pulse_or_report();
}

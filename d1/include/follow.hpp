#pragma once
#include "radio/session.hpp"

namespace follow {
constexpr unsigned min_left=1100, max_right=1900;
constexpr unsigned neutral=1500, min_esc=1000, max_esc=2000;
constexpr unsigned width(int steer) {
    return steer>0 ? neutral-unsigned(steer*400+500)/1000 :
                     neutral+unsigned((-steer)*400+500)/1000;
}
// Un pour cent de pédale donne exactement 5 µs. Le frein est prioritaire.
constexpr unsigned pedal_width(unsigned pct, unsigned brake_pct) {
    return brake_pct ? neutral-5*brake_pct : neutral+5*pct;
}
static_assert(width(1000)==1100 && width(0)==1500 && width(-1000)==1900);
static_assert(pedal_width(0,0)==1500 && pedal_width(50,0)==1750 &&
              pedal_width(100,0)==2000 && pedal_width(0,50)==1250 &&
              pedal_width(0,100)==1000 && pedal_width(100,50)==1250);

class Control {
    // Deux causes de verrouillage local, conservées jusqu’au redémarrage.
    std::uint32_t latched_{};
    bool resting_{}, running_{}, release_{};
    std::uint32_t rest_at_{}, arm_at_{};
    unsigned accel_{}, brake_{};
    bool sport_{}, reverse_{}, can_brake_{}, braking_{}, at_zero_{};
    unsigned forward_frames_{};
    std::uint32_t zero_since_{}, forward_ms_{};
    void clear_brake() {
        forward_frames_=0;
        braking_=can_brake_=false;
    }
    void disarm() {
        reverse_=at_zero_=false;
        clear_brake();
        active=running_=resting_=release_=false;
        steer=0; accel_=brake_=0;
    }
    void reject(rc::radio::Session& s) {
        disarm(); link=false; s.invalidate();
    }
public:
    bool link{}, active{};
    void set_sport(bool enabled) { sport_=enabled; }
    bool reverse() const { return reverse_; }
    // Seules des impulsions D7 réellement lancées comptent. Le D1 ne connaît
    // ni la vitesse des roues ni l'état interne du XL-5.
    void pulse_started(unsigned us, std::uint32_t now) {
        if(!sport_ || !running_ || reverse_) return;
        if(us>=1600) {
            if(forward_frames_<3) ++forward_frames_;
            if(forward_frames_>=3) { can_brake_=true; forward_ms_=now; }
        } else forward_frames_=0;
    }
    int steer{};
    bool running() const { return running_; }
    bool locked() const { return latched_; }
    std::uint32_t fault_mask() const { return latched_; }
    unsigned steering_us() const { return latched_?0:running_?width(steer):neutral; }
    unsigned throttle_us() const {
        return latched_?0:running_?pedal_width(accel_,brake_):neutral;
    }
    void missed_fall() { latched_|=unsigned(rc::contracts::Fault::PwmUnsafe); disarm(); }
    void stop_d5() { latched_|=unsigned(rc::contracts::Fault::StopNc); disarm(); }
    void radio_fault() { link=false; disarm(); }
    rc::contracts::Telemetry telemetry() const {
        using namespace rc::contracts;
        Telemetry t{};
        t.firmware_version=sport_?0x90001u:0x90000u;
        t.fault_mask=latched_;
        t.state=latched_?State::Failsafe:active?State::Armed:State::Disarmed;
        if(!latched_) {
            t.steering_pwm_us=steering_us();
            t.esc_pwm_us=throttle_us();
            t.validity=12;
        }
        return t;
    }
    void consume(rc::radio::Session& s,std::uint32_t now) {
        using namespace rc::contracts;
        s.tick(now);
        const bool remote_stop=s.take_received_stop();
        const bool loss=s.take_stop();
        const bool disarm_cmd=s.take_disarm();
        const auto service=s.take_service();
        const auto cmd=s.take_command();
        const auto obs=s.observation(now);
        if(service) { reject(s); return; }
        if(remote_stop || loss || disarm_cmd || !obs.session.valid || !obs.command_health.valid) {
            link=false; disarm(); return;
        }
        link=true;
        if(latched_) { disarm(); return; }
        if(active && !running_ && now-arm_at_>=rc::radio::kTelemetryTimeoutMs) { reject(s); return; }
        if(!cmd) return;
        const bool zero=!cmd->steering && !cmd->accelerator && !cmd->brake;
        if(!cmd->flags && zero && !running_) {
            if(!resting_) { resting_=true; rest_at_=now; }
            return;
        }
        if(cmd->flags==kCommandArm && zero && !active && resting_ && now-rest_at_>=500) {
            active=true; arm_at_=now;
            return;
        }
        // L'accusé ARM doit précéder RUN. La première commande RUN est neutre.
        const auto b=cmd->brake;
        // Le suffixe 2 est réservé au sélecteur AR, 3 à la coupure des gaz en AR.
        const bool rev=sport_ && (b==3 || (b%10==2 && b<=402));
        if(!active || cmd->flags!=kCommandRun || (!running_ && !zero) ||
           cmd->accelerator>100 || b>1000 || (b && cmd->accelerator) ||
           (!rev && b!=1 && b%10) || cmd->steering < -1000 || cmd->steering > 1000) {
            reject(s); return;
        }
        const bool resting=!cmd->accelerator && (b==0 || b==2);
        // Un changement de sens doit commencer par une commande sans couple.
        // Si les trames de transition ont disparu, ne jamais appliquer l'autre signe.
        if(rev!=reverse_) {
            if(!resting || !at_zero_ || now-zero_since_<300) { reject(s); return; }
            reverse_=rev;
            clear_brake();
            at_zero_=false;
        }
        if(resting && !at_zero_) zero_since_=now;
        at_zero_=resting;
        running_=true;
        steer=cmd->steering;
        if(resting) release_=false;
        else if(b==3 || (!rev && b)) release_=true;
        if(reverse_) {
            accel_=0;
            brake_=release_?0u:b/10;
            return;
        }
        accel_=release_?0u:cmd->accelerator;
        brake_=b/10;
        if(!sport_) return;
        // Sport partage frein et AR. Autoriser une seule pression continue
        // par passage en avant. Une fois au neutre, ne pas générer le second appui.
        // Fenêtre propre au banc. La zone exacte du neutre en frein reste à mesurer.
        // Un retour sous 20 % termine le freinage, même sans remonter à 0 %.
        if(can_brake_ && now-forward_ms_>=5000) can_brake_=false;
        if(brake_<20) brake_=0;
        if(brake_) {
            if(!braking_ && can_brake_) {
                braking_=true;
                can_brake_=false;
                forward_frames_=0;
            }
            if(!braking_) brake_=0;
        } else braking_=false;
    }
};
}

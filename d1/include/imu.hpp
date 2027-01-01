#pragma once
#include <twi.h>
#include <cmath>
#include "radio/session.hpp"

namespace imu {
struct FifoEvent {
    const char* reason=nullptr;
    unsigned words=0, flags=0;
    uint32_t dt=0;
};
// Adafruit #4438 à plat, X avant, Y gauche, Z haut. Échantillonnage commun
// accéléromètre et gyroscope à 208 Hz. Toutes les mesures restent en RAM.
class Driver {
    static constexpr uint8_t address=0x6a;
    static constexpr unsigned settle=416,warm=42;
    enum Stage : uint8_t { Off, Reset, Start, Run };
    Stage stage=Off;
    const char* cause="INIT";
    static constexpr uint32_t retry_us=1000000;
    uint8_t config_step=0;
    bool fail(const char* reason) {
        cause=reason;
        stage=Off;
        count=0;
        poll_at=micros()+retry_us;
        return false;
    }
    uint32_t last=0,poll_at=0,sample_at=0,empty_at=0;
    FifoEvent event{};
    unsigned peak=0;
    unsigned count=0;
    uint8_t counter=4;
    int32_t sums[6]{};
    int16_t accel_mg[3]{};
    int16_t values[6]{};
    float up[3]{},bias[3]{};
    // Repère du châssis à plat. L'axe avant est la projection de X sur le
    // plan horizontal. La verticale de référence compense la pente du PCB.
    float z0[3]{},left_y=0,left_z=0;
    int16_t roll_ddeg=0;
    void zero_roll() {
        const float yz2=up[1]*up[1]+up[2]*up[2];
        const float inv=1.f/std::sqrt(up[0]*up[0]+yz2);
        for(unsigned i=0;i<3;++i) z0[i]=up[i]*inv;
        const float inv_yz=1.f/std::sqrt(yz2); // Z positif et montage à moins de 12°
        left_y= up[2]*inv_yz;
        left_z=-up[1]*inv_yz;
    }
    int16_t bank() const {
        // Angle de la verticale filtrée dans le plan transversal. Un roulis
        // à droite soulève le côté gauche, donc donne une valeur positive.
        const float y=left_y*up[1]+left_z*up[2];
        const float z=z0[0]*up[0]+z0[1]*up[1]+z0[2]*up[2];
        // Roulis non exploitable sur le toit ou en tangage quasi vertical.
        if(z<=0 || y*y+z*z<250.f*250.f) return 0;
        const float a=y<0?-y:y;
        // atan sur [0,1] en dixièmes de degré, puis symétrie autour de 45°.
        // Calcul à l'arrivée d'une paire FIFO, jamais dans le poll radio.
        const float r=a>z?z/a:a/z, q=r*r;
        const float small=r*(572.8810f+q*(-189.2477f+q*(103.2132f+q*(-48.7776f+q*11.9376f))));
        const int angle=int((a>z?900.f-small:small)+.5f);
        return int16_t(y<0?-angle:angle);
    }
    // Butterworth d'ordre 4 à 24 Hz, entrée 208 Hz, télémétrie nominale 100 Hz.
    // H(z) = b(1+z^-1)^2 / (1-a z^-1+c z^-2). Pour m=1,3 dans cet ordre,
    // K=tan(pi*24/208), u=2*K*cos(m*pi/8), (b,a,c)=(K²,2-2K²,1-u+K²)/(1+u+K²).
    // Retard de groupe à basse fréquence 16,56 ms et gain à 50 Hz -31,59 dB.
    // L'angle de roulis est calculé séparément, sans ces deux étages.
    struct Filter {
        float s{},t{};
        float next(float x,float b,float a,float c) {
            const float bx=b*x, y=bx+s;
            s=2*bx+a*y+t;
            t=bx-c*y;
            return y;
        }
    } filters[6][2]{};
    static bool read(uint8_t reg,uint8_t* out,unsigned n) {
        return !twi_writeTo(address,&reg,1,0) && !twi_readFrom(address,out,n,1);
    }
    static bool write(uint8_t reg,uint8_t value) {
        uint8_t d[]={reg,value};
        return !twi_writeTo(address,d,2,1);
    }
    void reset_sensor() {
        // AN5272 p. 56, arrêt des deux ODR avant SW_RESET, y compris si le D1
        // a redémarré alors que le capteur est resté alimenté.
        uint8_t id;
        if(!read(0x0f,&id,1)) { fail("BUS"); return; }
        if(id!=0x6c) { fail("ID"); return; }
        if(!write(0x10,0) || !write(0x11,0) || !write(0x12,1)) { fail("RESET"); return; }
        // Toute reconnexion impose une nouvelle calibration et une chauffe complète.
        const auto saved=event;
        *this=Driver{};
        event=saved;
        stage=Reset;
        poll_at=micros()+3000;
    }
    void configure() {
        // Au plus une écriture et sa relecture par passage entre les PWM.
        constexpr uint8_t cfg[][2]={{0x12,0x44},{0x10,0x54},{0x11,0x5c},{0x09,0x55}};
        uint8_t v;
        if(!config_step && (!read(0x12,&v,1) || (v&1))) { fail("RESET"); return; }
        const auto& c=cfg[config_step];
        if(!write(c[0],c[1]) || !read(c[0],&v,1) || v!=c[1]) { fail("CFG"); return; }
        if(++config_step==sizeof(cfg)/sizeof(cfg[0])) {
            stage=Start;
            poll_at=micros()+100000;
        }
    }
    bool frame(uint32_t now,bool disarmed) {
        uint8_t fifo[2];
        if(!read(0x3a,fifo,2)) return fail("BUS");
        // DS12814 §9.43. Les bits 1:0 font partie du nombre de mots.
        // WTM et COUNTER_BDR n'indiquent pas un écrasement de données.
        const unsigned queued=fifo[0] | ((fifo[1]&3u)<<8);
        const uint32_t elapsed=now-last;
        auto stop=[&](const char* reason) {
            event={reason,queued,fifo[1],elapsed};
            return fail(reason);
        };
        if(fifo[1]&0x68) return stop("FIFO"); // OVR, FULL, OVR_LATCHED
        if(elapsed>=15000) return stop("TIME");
        if(queued>8) return stop("LAG");
        if(queued>peak) peak=queued;
        if(!queued) empty_at=now;
        if(queued<2) return true;
        // Deux paires au maximum par passage, sans boucle d'attente.
        // Le registre repasse de 0x7e à 0x78 (AN5272 §4.7.1).
        const unsigned pairs=queued>=4 ? 2 : 1;
        uint8_t data[28];
        if(!read(0x78,data,pairs*14)) return fail("BUS");
        for(unsigned i=0;i<pairs;++i) {
            if(!consume(now,disarmed,data+14*i,queued-2*i)) {
                event={cause,queued,fifo[1],elapsed};
                return false;
            }
        }
        // S'il reste une paire complète, relire dès le prochain créneau hors PWM.
        if(queued==pairs*2) empty_at=now;
        if(queued>=6) poll_at=now;
        return true;
    }
    bool consume(uint32_t now,bool disarmed,const uint8_t* data,unsigned remaining) {
        int raw[6]{};
        unsigned tags=0;
        uint8_t slot=0;
        for(unsigned n=0;n<2;++n) {
            const uint8_t* w=data+7*n;
            const unsigned tag=w[0]>>3;
            if(tag<1 || tag>2 || (tags&tag)) return fail("TAG");
            tags|=tag;
            const unsigned ctr=(w[0]>>1)&3;
            if(n && ctr!=slot) return fail("TAG");
            slot=ctr;
            for(unsigned j=0;j<3;++j) {
                const int v=int16_t(w[1+2*j]+256*w[2+2*j]);
                if(v< -32112 || v>32112) return fail("SAT");
                raw[(tag==1?3:0)+j]=v;
            }
        }
        if(counter<4 && slot!=((counter+1)&3)) return fail("TAG");
        // La FIFO ne date pas chaque paire. Estimer une borne de retard
        // sur la cadence nominale de 208 Hz, y compris les paires en attente.
        // Deux paires consécutives sont séparées d'environ 4,8 ms.
        uint32_t age=((remaining+1)/2)*5000u;
        // À la dernière observation sans mot restant, cette paire ne pouvait
        // pas encore être en attente. L'heure de début de lecture borne l'âge.
        // Un sondage à vide ne modifie jamais la date de la mesure précédente.
        if(now-empty_at<age) age=now-empty_at;
        uint32_t previous=now-sample_at;
        if(counter<4 && previous>=4500 && previous-4500<age) age=previous-4500;
        sample_at=now-age;
        counter=slot;
        last=now;
        if(count<settle) {
            // Le châssis doit rester immobile, roues en bas, pendant 2 s.
            // Une pente de montage modérée est compensée par la verticale mesurée.
            // Norme voisine de 1 g, Z positif, angle total maximal de 12 degrés.
            // Les carrés sont additionnés en flottant pour éviter un débordement.
            const float xx=float(raw[0])*raw[0], yy=float(raw[1])*raw[1], zz=float(raw[2])*raw[2];
            const float norm2=xx+yy+zz;
            const bool flat=raw[2]>0 && norm2>=1949.f*1949.f && norm2<=2149.f*2149.f &&
                            xx+yy<=0.04518f*zz;
            bool stable=true;
            for(unsigned i=0;i<6;++i) {
                if(i<3) accel_mg[i]=raw[i]*488/1000;
                else if(raw[i]>70 || raw[i]<-70) stable=false;
                const int drift=raw[i]*int(count)-sums[i];
                const int tolerance=(i>=3?14:50)*int(count);
                if(drift>tolerance || drift< -tolerance) stable=false;
                sums[i]+=raw[i];
            }
            if(!disarmed || !flat || !stable) {
                cause=!disarmed?"ARM":!flat?"FLAT":"MOVE";
                count=0;
                for(auto& s:sums) s=0;
                return true;
            }
            cause="STILL";
            if(++count==settle) {
                cause="WARM";
                for(unsigned i=0;i<3;++i) {
                    up[i]=sums[i]*(0.47856452f/settle); // cm/s²
                    bias[i]=sums[i+3]*(1.f/settle);
                }
                zero_roll();
            }
            return true;
        }
        float x[6],next[3];
        for(unsigned i=0;i<3;++i) {
            x[i]=raw[i]*0.47856452f;
            x[i+3]=(raw[i+3]-bias[i])*0.7f; // dixièmes de degré/s
        }
        // Projection de la verticale par le gyro, puis normalisation de Newton
        // et correction lente si la mesure reste proche de 1 g au repos.
        float norm=0,res=0,spin=0;
        for(unsigned i=0;i<3;++i) {
            const unsigned j=(i+1)%3,k=(i+2)%3;
            next[i]=up[i]-(x[3+j]*up[k]-x[3+k]*up[j])*(0.00174532925f/208);
            norm+=next[i]*next[i];
            float r=x[i]-next[i];
            res+=r*r;
            spin+=x[3+i]*x[3+i];
        }
        const float factor=1.5f-norm*(0.5f/(980.665f*980.665f));
        for(unsigned i=0;i<3;++i) {
            up[i]=next[i]*factor;
            if(res<3600 && spin<40000) up[i]+=(x[i]-up[i])*(1.f/416);
            x[i]-=up[i];
        }
        roll_ddeg=bank();
        for(unsigned i=0;i<6;++i) {
            float y=filters[i][0].next(x[i],.0779741299f,.9283016890f,.2401982086f);
            y=filters[i][1].next(y,.1002935320f,1.1940198017f,.5951939296f);
            if(!(y>-32767.f && y<32767.f)) return fail("SAT");
            values[i]=int16_t(y+(y<0?-.5f:.5f));
        }
        if(count<settle+warm) {
            ++count;
            if(count==settle+warm) cause="OK";
        }
        return true;
    }
    bool valid(uint32_t now) const { return stage==Run && count>=settle+warm && now-sample_at<15000; }
public:
    void begin() {
        twi_init(4,5); // D2 SDA, D1 SCL
        twi_setClock(400000);
        twi_setClockStretchLimit(2);
        reset_sensor();
    }
    void poll(uint32_t now,bool disarmed) {
        if(int32_t(now-poll_at)<0) return;
        if(stage==Off) {
            if(disarmed) reset_sensor();
            else poll_at=now+100000;
            return;
        }
        poll_at=now+1800;
        if(stage!=Run && !disarmed) { fail("ARM"); return; }
        if(stage==Reset) configure();
        else if(stage==Start) {
            if(!write(0x0a,6)) { fail("CFG"); return; }
            stage=Run;
            last=empty_at=now;
        } else frame(now,disarmed);
    }
    const char* reason() const { return cause; }
    const FifoEvent& last_event() const { return event; }
    bool event_current() const { return stage==Off && event.reason==cause; }
    unsigned peak_words() const { return peak; }
    bool refresh_due(uint32_t now) const {
        return stage==Run && count>=settle+warm && now-sample_at>=10000 && int32_t(now-poll_at)>=0;
    }
    unsigned progress() const { return count; }
    bool calibrated() const { return count==settle+warm; }
    bool measuring() const { return stage==Run && count<settle; }
    int rest_mg(unsigned i) const { return accel_mg[i]; }
    void append(rc::contracts::Telemetry& t,uint32_t now) const {
        t.roll_ddeg=0;
        if(!valid(now)) return;
        t.roll_ddeg=roll_ddeg;
        t.ax=values[0]; t.ay=values[1]; t.az=values[2];
        t.gx=values[3]; t.gy=values[4]; t.gz=values[5];
        t.imu_age_ms=(now-sample_at)/1000;
        t.validity|=33;
    }
    const char* status(uint32_t now) const { return valid(now)?"OK":stage==Off?"OFF":"CAL"; }
};
} // namespace imu

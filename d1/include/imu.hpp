#pragma once
#include <twi.h>
#include "radio/session.hpp"

namespace imu {
// Adafruit #4438 à plat, X avant, Y gauche, Z haut. Échantillonnage commun
// accéléromètre et gyroscope à 208 Hz. Toutes les mesures restent en RAM.
class Driver {
    static constexpr uint8_t address=0x6a;
    static constexpr unsigned settle=416,warm=42;
    enum Stage : uint8_t { Off, Reset, Start, Run };
    Stage stage=Off;
    uint32_t last=0,poll_at=0,sample_at=0;
    unsigned count=0;
    uint8_t counter=4;
    int32_t sums[6]{};
    int16_t values[6]{};
    float up[3]{},bias[3]{};
    // Deux biquads, Butterworth passe-bas 12 Hz à 208 Hz avant la radio.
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
    static bool configure() {
        // CTRL3_C (BDU et IF_INC), CTRL1_XL ±16 g, CTRL2_G ±2 000 °/s,
        // cadence de mise en FIFO des deux capteurs identique.
        constexpr uint8_t cfg[][2]={{0x12,0x44},{0x10,0x54},{0x11,0x5c},{0x09,0x55}};
        uint8_t v;
        for(auto& c:cfg) if(!write(c[0],c[1]) || !read(c[0],&v,1) || v!=c[1]) return false;
        return true;
    }
    bool frame(uint32_t now,bool disarmed) {
        uint8_t fifo[2];
        if(!read(0x3a,fifo,2) || (fifo[1]&0x6b) || fifo[0]>5) return false;
        if(fifo[0]<2) return now-last<15000;
        int raw[6];
        unsigned tags=0;
        uint8_t slot=0;
        for(unsigned n=0;n<2;++n) {
            uint8_t w[7];
            if(!read(0x78,w,7)) return false;
            const unsigned tag=w[0]>>3;
            if(tag<1 || tag>2 || (tags&tag)) return false;
            tags|=tag;
            const unsigned ctr=(w[0]>>1)&3;
            if(n && ctr!=slot) return false;
            slot=ctr;
            for(unsigned j=0;j<3;++j) {
                const int v=int16_t(w[1+2*j]+256*w[2+2*j]);
                if(v< -32112 || v>32112) return false;
                raw[(tag==1?3:0)+j]=v;
            }
        }
        if(counter<4 && (slot!=((counter+1)&3) || now-last>=15000)) return false;
        // La FIFO ne date pas chaque paire. Estimer une borne de retard
        // sur la cadence nominale de 208 Hz, y compris les paires en attente.
        // Deux paires consécutives sont séparées d'environ 4,8 ms.
        uint32_t age=((fifo[0]+1)/2)*5000u;
        uint32_t previous=now-sample_at;
        if(counter<4 && previous>=4500 && previous-4500<age) age=previous-4500;
        sample_at=now-age;
        counter=slot;
        last=now;
        if(count<settle) {
            // Le châssis doit rester immobile, roues en bas, pendant 2 s.
            bool flat=disarmed;
            for(unsigned i=0;i<6;++i) {
                const int delta=raw[i]-(i==2?2049:0);
                const int max=i>=3 ? 70 : i==2 ? 100 : 190;
                if(delta>max || delta< -max) flat=false;
                const int drift=raw[i]*int(count)-sums[i];
                const int tolerance=(i>=3?14:50)*int(count);
                if(drift>tolerance || drift< -tolerance) flat=false;
                sums[i]+=raw[i];
            }
            if(!flat) { count=0; for(auto& s:sums) s=0; return true; }
            if(++count==settle) {
                for(unsigned i=0;i<3;++i) {
                    up[i]=sums[i]*(0.47856452f/settle); // cm/s²
                    bias[i]=sums[i+3]*(1.f/settle);
                }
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
        for(unsigned i=0;i<6;++i) {
            float y=filters[i][0].next(x[i],.024473923f,1.40856832f,.50646401f);
            y=filters[i][1].next(y,.028609526f,1.64658814f,.76102625f);
            if(!(y>-32767.f && y<32767.f)) return false;
            values[i]=int16_t(y+(y<0?-.5f:.5f));
        }
        if(count<settle+warm) ++count;
        return true;
    }
    bool valid(uint32_t now) const { return stage==Run && count>=settle+warm && now-sample_at<15000; }
public:
    void begin() {
        twi_init(4,5); // D2 SDA, D1 SCL
        twi_setClock(400000);
        twi_setClockStretchLimit(2);
        uint8_t id;
        if(read(0x0f,&id,1) && id==0x6c && write(0x12,1)) stage=Reset;
        poll_at=micros()+3000;
    }
    void poll(uint32_t now,bool disarmed) {
        if(stage==Off || int32_t(now-poll_at)<0) return;
        poll_at=now+1800;
        if(stage==Reset) {
            stage=configure()?Start:Off;
            poll_at=now+100000;
        } else if(stage==Start) {
            stage=write(0x0a,6)?Run:Off;
            last=now;
        } else if(!frame(now,disarmed)) stage=Off;
    }
    void append(rc::contracts::Telemetry& t,uint32_t now) const {
        if(!valid(now)) return;
        t.ax=values[0]; t.ay=values[1]; t.az=values[2];
        t.gx=values[3]; t.gy=values[4]; t.gz=values[5];
        t.imu_age_ms=(now-sample_at)/1000;
        t.validity|=33;
    }
    const char* status(uint32_t now) const { return valid(now)?"OK":stage==Off?"OFF":"CAL"; }
};
} // namespace imu

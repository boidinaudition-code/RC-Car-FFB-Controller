// V10.1 P3. Reconstruct the wheel's encoded two-sided spring from the
// actual seven bytes passed to USB, not just the model's signed mix.
static void test_turns() {
  namespace g=rc::g29range;
  namespace p=rc::usb::proto;
  for (int side : {-1,1}) {
    prototype::Ffb f;
    contracts::FfbInput i{};
    i.now_ms=0xfffff900u;
    i.cap_permille=1000; i.settings={30,20,0,20,0,0};
    i.imu_age_ms=4; i.rx_age_ms=5;
    i.wheel.valid=i.imu.valid=i.rx_valid=i.imu_age_valid=true;
    i.wheel.input_epoch=1;
    auto angle=[&](int deg){return side<0?g::left(deg):g::right(deg);};
    auto tick=[&](int pos,int bank,bool arm=true,bool p3=true,bool pause=false) {
      auto u=native(i.now_ms+=5,pos);
      u.proto_generation=p::generation.load();
      i.wheel.received_ms=i.now_ms;
      i.wheel.steering_permille=normalize(pos);
      i.allowed=arm;
      const auto out=f.step(u,i,{true,1,1},arm,kCenter,p3,pause,bank);
      p::Lease l{};
      if(!arm) return l;
      p::mailbox.read(l);
      assert(out.valid && l.valid(i.now_ms) && l.current(1));
      const auto pkt=p::timed_packet(l,pos,false,i.now_ms);
      if(!l.command) {assert(pkt[0]==0x13 && !l.turn_origin && !l.turn_limit);return l;}
      assert(pkt[0]==0x11 && pkt[1]==0x0b && pkt[6]>0);
      if(l.wall) return l;
      assert(pkt[6]<=76 && pkt[2]==pkt[3] && ((pkt[5]>>1)&7)==(pkt[5]>>5));
      const int encoded=32*(pkt[2]*8+((pkt[5]>>1)&7));
      assert(l.target_raw()>=encoded && l.target_raw()-encoded<32);
      assert((pos-encoded)*l.command>0 && (pos-encoded)*out.command_permille>0);
      assert(std::abs(out.command_permille)==int(pkt[6]*1000/255));
      if(l.turn_origin) assert(l.turn_ok() && l.turn_limit==pkt[6] && p3);
      return l;
    };
    tick(kCenter,0,false);
    tick(kCenter,0);
    // 0 to 30% in six 5 ms samples for a full dynamic input. No
    // arm before a deliberate movement, even with a fully tilted car.
    for(int n=0;n<50;++n) assert(!tick(kCenter,90).command);
    for(int n=1;n<=140;++n) tick(kCenter+side*n*14,0);
    for(int n=0;n<75;++n) tick(kCenter,0);
    for(int n=1;n<=6;++n) assert(tick(kCenter,-side*90).command==-side*50*n);
    for(int n=0;n<20;++n) tick(kCenter,0);
    for(int deg:{37,60,90,105,110,115}) {
      // Exact left example -37.2 deg, +9 deg body roll from the V9.9 log.
      const int pos=deg==37 ? kCenter+side*(side<0?2697:2849) : angle(deg);
      for(int n=0;n<90;++n) tick(pos,0);
      p::Lease l{};
      for(int n=0;n<30;++n) l=tick(pos,-side*90);
      assert(l.turn_ok() && side*l.command<0 && side*(l.target_raw()-pos)>32);
      assert(l.target_raw()>=g::left(119) && l.target_raw()<=g::right(119));
      if(deg<105) assert(l.turn_limit==61);
      if(deg>105) assert(l.turn_limit<61);
      const auto tx=p::packet(l,pos,true);
      assert(tx[0]==0x1c && tx[6]==l.turn_limit);
      if(deg==37)
        std::printf("V10.1 corner: wheel %d roll %d target %d command %d clip %u/255\n",
                    g::angle10(pos),-side*90,f.offset10(),l.command,l.turn_limit);
      // A stale steering reading cannot invert a submitted effect.
      assert(p::packet(l,kCenter,true)[0]==0x13);
      assert(p::packet(l,angle(120),true)[0]==0x13);
      assert(p::packet(l,l.target_raw(),true)[0]==0x13);
      assert(p::timed_packet(l,pos,true,i.now_ms+40)[0]==0x13);
      for(int sample=0;sample<=65535;++sample) {
        const auto pkt=p::packet(l,sample,true);
        if(pkt[0]==0x13)continue;
        assert(pkt[6]<=l.turn_limit && (sample-l.target_raw())*l.command>0);
        assert(sample>g::left(119) && sample<g::right(119));
      }
      for(int invalid=0;invalid<7;++invalid) {
        auto wrong=l;
        if(!invalid) wrong.wall=true;
        if(invalid==1) wrong.local_start=true;
        if(invalid==2) wrong.launch=true;
        if(invalid==3) wrong.command=-wrong.command;
        if(invalid==4) wrong.turn_origin=kCenter;
        if(invalid==5) wrong.turn_limit=256;
        if(invalid==6) wrong.turn_origin=angle(125);
        assert(!wrong.valid(i.now_ms) && p::packet(wrong,pos,true)[0]==0x13);
      }
      // Keeping the same input must not advance the target as the wheel follows.
      const int fixed=l.target_raw();
      for(int n=1;n<=120;++n) {
        const int raw=pos+(fixed-pos)*n/120;
        const auto step=tick(raw,-side*90);
        if(step.turn_origin) assert(step.target_raw()==fixed);
      }
      for(int n=0;n<60;++n) assert(!tick(fixed,-side*90).command);
      for(int n=0;n<50;++n) l=tick(pos,side*90);
      assert(!l.turn_origin && l.command*side>0);
      for(int n=0;n<50;++n) l=tick(pos,-side*90,true,false);
      assert(!l.turn_origin && l.command*side>=0);
    }
    // Resample the recorded steering approach to -37.2 deg while already
    // banked, and its mirror. The times and angle come from the V9.9 log.
    // Other IMU inputs are held at zero to isolate roll in this test.
    struct Point {int ms,deg10;};
    const Point path[]={{0,17},{51,108},{99,190},{149,259},{204,315},
                        {253,349},{299,367},{351,372}};
    for(int n=0;n<60;++n) tick(kCenter,0);
    for(int ms=0;ms<351;ms+=5) {
      int n=1;
      while(ms>path[n].ms) ++n;
      const auto a=path[n-1],b=path[n];
      const int ang=a.deg10+(b.deg10-a.deg10)*(ms-a.ms)/(b.ms-a.ms);
      tick(kCenter+(angle(90)-kCenter)*ang/900,-side*91);
    }
    const int held=kCenter+(angle(90)-kCenter)*372/900;
    for(int n=0;n<600;++n) {
      const auto l=tick(held,-side*91);
      // With sustained roll from centre, even a long stay after an
      // overshoot cannot give a second outward push.
      assert(side*l.command>=0 && std::abs(f.offset10())<=301);
      assert(f.anchor10()==g::angle10(angle(18)));
    }
    // A *new* effect while held at the very same angle is immediate.
    for(int n=0;n<60;++n) tick(held,0);
    assert(!f.anchor10());
    for(int n=0;n<70;++n) {
      auto l=tick(held,-side*91);
      if (n>10) assert(l.turn_ok() && l.turn_limit==61 && side*l.command<0);
    }
    // A weaker effect cannot be restarted by any amount of overshoot.
    for(int n=0;n<60;++n) tick(held,0);
    p::Lease weak{};
    for(int n=0;n<70;++n) weak=tick(held,-side*37);
    assert(weak.turn_ok() && weak.turn_limit>0 && weak.turn_limit<61);
    const int edge=weak.target_raw();
    for(int n=0;n<50;++n) {
      auto stopped=tick(edge,-side*37);
      assert(n<20 ? side*stopped.command>=0 : !stopped.command);
    }
    const int pushed=edge+side*220;
    for(int n=0;n<50;++n) weak=tick(pushed,-side*37);
    assert(!weak.turn_origin && !weak.command && f.anchor10()==g::angle10(held));
    for (int n=0;n<60;++n) tick(pushed,0);
    assert(!f.anchor10());
    for(int n=0;n<50;++n) weak=tick(pushed,-side*37);
    assert(weak.turn_ok() && weak.turn_origin==pushed);
    for(int n=0;n<80;++n) assert(!tick(angle(120),-side*90).turn_origin);
    const auto wall=tick(angle(135),-side*90);
    assert(wall.wall && !wall.turn_origin && side*wall.command==1000);
    // A pass through 119 deg, a wall and its release must not re-arm.
    for(int n=0;n<100;++n) {
      const auto l=tick(angle(97),-side*90);
      assert(side*l.command>=0 && f.anchor10()==g::angle10(pushed));
    }
    // 32 measured samples from 00:57.961 through 00:59.519. Replay the
    // wheel and bank as inputs, not as the result of a mechanical model.
    // Isolate roll; also run a reflected path to exercise the other side.
    struct Pair {int t,angle,roll;};
    const Pair path10[]={
      {0,-308,-318},{50,-255,-483},{97,-171,-586},{157,-75,-651},
      {202,2,-677},{252,65,-698},{303,137,-703},{349,191,-699},
      {409,246,-694},{447,278,-695},{504,309,-700},{547,318,-705},
      {605,331,-711},{656,376,-718},{705,424,-722},{764,458,-721},
      {815,478,-715},{868,525,-707},{907,562,-701},{954,590,-697},
      {1008,608,-696},{1059,650,-698},{1110,690,-700},{1159,726,-701},
      {1213,736,-701},{1256,752,-700},{1320,806,-696},{1355,838,-694},
      {1412,866,-692},{1454,869,-691},{1507,868,-691},{1558,868,-692}
    };
    for(int n=0;n<60;++n) tick(kCenter,0);
    const auto to_raw=[&](int a) {
      const int span=a<0 ? kCenter-g::left90 : g::right90-kCenter;
      return kCenter+span*a/900;
    };
    int maximum=0, moving_force=0, stopped=0;
    for(int ms=0;ms<=1558;ms+=5) {
      int n=1;
      while (ms>path10[n].t) ++n;
      const auto a=path10[n-1],b=path10[n];
      auto lerp=[&](int x,int y){return x+(y-x)*(ms-a.t)/(b.t-a.t);};
      const int wheel=lerp(a.angle,b.angle);
      const auto l=tick(to_raw(side*wheel),side*lerp(a.roll,b.roll));
      maximum=std::max(maximum,side*f.offset10());
      if (wheel>0 && wheel<270 && l.command*side<0) ++moving_force;
      if (wheel>305) {
        ++stopped;
        assert(l.command*side>=0 && f.anchor10()==g::angle10(angle(18)));
      }
    }
    assert(maximum>=280 && maximum<=301 && moving_force>5 && stopped>200);
    std::printf("V10.1 replay side %d, peak target %d/10, %d ticks beyond 30.5 deg, no outward re-trigger\n",
                side,maximum,stopped);
    // Brief sign changes, a short dropout of the effect, a long hold,
    // a resumed movement, a 17 -> 46 step and a rapid reversal.
    for(int n=0;n<60;++n) tick(kCenter,0);
    for(int n=0;n<20;++n) tick(angle(17),-side*90);
    for(int n=0;n<1050;++n) {
      const auto l=tick(angle(46),-side*90);
      assert(side*l.command>=0 && f.anchor10()==g::angle10(angle(18)));
    }
    assert(f.drive_state(i.now_ms,true)==2);
    for(int duration : {1,5,20,39}) for (int roll : {0,90}) {
      for (int j=0;j<duration;++j) tick(angle(50),side*roll);
      for (int j=0;j<60;++j) {
        const auto l=tick(angle(50),-side*90);
        assert(side*l.command>=0 && f.anchor10()==g::angle10(angle(18)));
      }
    }
    // Even a long event gap cannot re-arm during continuous rim travel.
    for(int n=1;n<=60;++n) tick(angle(50)+side*n*25,0);
    for(int n=0;n<100;++n) {
      const auto l=tick(angle(72),-side*90);
      assert(side*l.command>=0 && f.anchor10()==g::angle10(angle(18)));
    }
    // Small sensor residual below the ordinary return must not mask
    // the next genuine outward effort when held in a corner.
    for(int n=0;n<80;++n) tick(angle(72),-side*9);
    assert(!f.anchor10());
    for(int n=0;n<80;++n) weak=tick(angle(72),-side*90);
    assert(weak.turn_ok() && weak.turn_origin==angle(72) && weak.turn_limit==61);
    for(int n=0;n<80;++n) tick(angle(37),-side*90);
    auto paused=tick(angle(37),-side*90,true,true,true);
    assert(!paused.command && !paused.turn_origin && f.offset10()==0 && f.anchor10()==0);
    tick(kCenter,0,false);
  }
  std::puts("V10.1 P3 outward and inward turns, fixed targets, 12 USB sweeps, pause and wall OK");
}

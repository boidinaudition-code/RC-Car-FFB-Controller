// Simulated G29. A native spring is the only permitted active effect.
{
  constexpr int center=31122;
  using Mode=DriveMode;
  constexpr center53::Axis axis{0,65535};
  // Left and right spans are unequal. The legal endpoints are rounded inward.
  constexpr int left=21786, right=41445;
  assert(axis.valid(center) && axis.angle10(center,center)==0);
  assert(axis.inside(center,left) && axis.inside(center,right));
  assert(!axis.inside(center,left-1) && !axis.inside(center,right+1));
  assert(axis.angle10(center,left)==-1349 && axis.angle10(center,right)==1349);
  const center53::Axis trimmed{1122,65122};
  assert(trimmed.angle10(center,22122)==-1350 && trimmed.angle10(center,41322)==1350);
  assert(trimmed.inside(center,22122) && trimmed.inside(center,41322));
  assert(!trimmed.inside(center,22121) && !trimmed.inside(center,41323));

  // No credit from a duplicate or an earlier time slice. An outward jump
  // requires a matching previous direction. The largest allowance is bounded.
  for (const int side:{-1,1}) {
    using Guard=center53::StepGuard;
    for (unsigned ms:{1u,3u,4u,9u,10u,11u,19u,20u,21u,29u}) {
      const int cap=std::max(300,std::min(1800,90*int(ms)));
      Guard g;
      assert(g.accept(side*4000,side*(4000-cap),ms,true));
      assert(!g.accept(side*(4000-cap),side*(3999-cap),0,true));
      assert(g.peak_raw==unsigned(cap+1) && g.peak_limit==unsigned(cap) && g.peak_ms==ms);
    }
    Guard g;
    assert(g.accept(0,side*300,10,false));
    assert(!g.accept(side*300,side*601,10,false));
    g={};
    assert(g.accept(0,side*31,10,true));
    assert(!g.accept(side*31,side*332,10,true));
    g={};
    assert(g.accept(0,side*32,10,true));
    assert(g.accept(side*32,side*932,10,true));
    assert(g.accept(side*932,side*932,10,true));
    assert(!g.accept(side*932,side*1233,10,true));
    g={};
    assert(g.accept(side*4000,side*3200,10,true));
    assert(!g.accept(side*3200,side*3301,0,true)); // total 901 despite net 699
    g={};
    assert(g.accept(side*100,0,10,true));
    assert(!g.accept(0,side*301,10,true)); // reversal, not continuation
  }

  const auto arm=[&](Fixture& f,unsigned gain) {
    drive5::cancel();
    drive5::checked_epoch=f.transport.epoch();
    qualify(f);
    Pulse4::Settings s;
    s.mode=Mode::Spring; s.cap=gain; s.first=f.t; s.axis=axis;
    center53::requested=gain;
    drive5::begin(s.first);
    return s;
  };
  // D1 = D2 = 31122 >> 5, both inversion bits clear.
  const auto spring=[](unsigned opcode,unsigned clip) {
    const Payload expected{std::uint8_t(opcode),0x0b,0x79,0x79,
      std::uint8_t((clip/17)*17),0x88,std::uint8_t(clip)};
    assert(out && packets.back()==expected);
  };
  const auto play=[&](Fixture& f,unsigned gain) {
    const auto s=arm(f,gain);
    assert(f.host.request4(1,f.transport.epoch(),center,s));
    assert(!out && !f.host.pulse.played);
    for (int i=1;i<=10;++i) {
      step(f,center);
      assert(bool(out)==(i==10));
    }
    spring(0x11,1);
    assert(!f.host.pulse.play_ack && !f.host.pulse.drive.native.acknowledged);
    finish_out();
    assert(f.host.pulse.play_ack && f.host.pulse.drive.native.acknowledged==1);
    return s.first;
  };
  const auto refresh=[&](Fixture& f,int value,unsigned clip) {
    drive5::last=f.t;
    step(f,value); assert(!out);
    step(f,value); spring(0x1c,clip);
    finish_out();
    assert(f.host.pulse.drive.native.acknowledged==clip);
  };
  const auto stop=[](Fixture& f) {
    const auto sequence=f.host.stop_sequence();
    if (!out) f.advance(1);
    assert(out); assert_packet(0x13); finish_out();
    assert(f.host.stop_sequence()==sequence && !f.host.pulse.stop_ack);
    f.advance(1); assert(out); assert_packet(0xf5); finish_out();
    f.advance(1);
    assert(!out && f.host.stop_sequence()==sequence+1 && f.host.pulse.stop_ack);
    assert(drive5::gate==drive5::Closed);
  };

  // Release before PLAY, even while the initial request is still queued.
  for (int delay:{-1,0,50}) {
    Fixture f;
    const auto s=arm(f,100);
    if (delay<0) drive5::release();
    assert(f.host.request4(1,f.transport.epoch(),center,s));
    for (int j=0;j<delay;j+=10) step(f,center);
    if (delay>=0) drive5::release();
    stop(f);
    assert(!f.host.pulse.complete() && f.host.pulse.stopped_before_play());
    assert(f.host.pulse.can_prepare() && !f.host.pulse.played);
    qualify(f);
  }

  // No raw level, constant force, offset spring, reversed polarity or bad calibration.
  {
    Fixture f;
    const auto s=arm(f,100);
    const auto epoch=f.transport.epoch();
    for (unsigned gain:{0u,1u,9u,11u,25u,999u,1001u,1010u,UINT32_MAX}) {
      auto bad=s; bad.cap=gain;
      assert(!f.host.request4(1,epoch,center,bad));
    }
    for (auto mode:{Mode::None,Mode::Check,Mode::SpringOffset,Mode::Positive,Mode::Negative}) {
      auto bad=s; bad.mode=mode;
      assert(!f.host.request4(1,epoch,center,bad));
    }
    for (auto a:{center53::Axis{},center53::Axis{30000,65000},center53::Axis{0,65536}}) {
      auto bad=s; bad.axis=a;
      assert(!f.host.request4(1,epoch,center,bad));
    }
    assert(!f.host.request4(-1,epoch,center,s));
    assert(!f.host.request4(1,epoch+1,center,s));
    assert(!out && packets.size()==7);
  }

  // A frozen sensor or two copies of the same HID sample never enable the ramp.
  {
    Fixture f(UINT32_MAX-900);
    play(f,1000);
    for (int i=0;i<100;++i) refresh(f,center,1);
    f.report(center+144); f.report(center+144);
    assert(!f.host.pulse.drive.native.live);
    f.report(center);
    for (int i=0;i<4;++i) refresh(f,center-143,1);
    assert(!f.host.pulse.drive.native.live);
    // Initial deflection can be in either direction. No need for a guided sweep.
    for (int i=0;i<20;++i) refresh(f,center-144,1);
    assert(!f.host.pulse.drive.native.live);
    step(f,center-144); step(f,center-152);
    assert(f.host.pulse.drive.native.live);
    spring(0x1c,1); finish_out();
    for (unsigned i=2;i<=255;++i) refresh(f,center-(i%2?152:164),i);
    refresh(f,center-144,255);
    assert(f.host.pulse.drive.peak==255);
    // Descend through all 100 levels. The very next refresh must respect each limit.
    for (unsigned pct=100;pct>0;--pct) {
      center53::requested=pct*10;
      refresh(f,center-144,pct*255/100);
    }
    center53::requested=1000;
    // Frozen during the descending ramp: reductions were honored, increases
    // require fresh motion.
    for (int j=0;j<20;++j) refresh(f,center-144,2);
    refresh(f,center-160,3);
    for (unsigned j=1;j<=11;++j) refresh(f,center-160,3+j);
    for (int j=0;j<20;++j) refresh(f,center-160,14);
    drive5::release();
    stop(f);
    for (int i=0;i<25;++i) step(f,center);
    assert(f.host.pulse.complete() && !out);
  }

  // Synthetic 59% spring trial. Wind slowly to ±5000, hold still, then let
  // the wheel return. The first large step has no recent velocity history.
  const auto wind=[&](Fixture& f,int side) {
    play(f,590);
    step(f,center+side*160); step(f,center+side*200);
    spring(0x1c,1); finish_out();
    for (int i=1;i<=150;++i)
      refresh(f,center+side*(200+i*32),std::min(150u,1u+unsigned(i)));
    for (int i=0;i<15;++i) refresh(f,center+side*5000,150);
    assert(f.host.pulse.drive.native.live && f.host.pulse.drive.peak==150);
  };
  for (const int side:{-1,1}) {
    Fixture f;
    wind(f,side);
    // At 900 counts per 10 ms, cross zero and continue past it by inertia.
    for (int offset:{4100,3200,2300,1400,500,-400,-1200,-1400}) {
      step(f,center+side*offset);
      assert(f.host.pulse.phase==Pulse4::Playing);
      if (out) { spring(0x1c,150); finish_out(); }
    }
    const auto& peak=f.host.pulse.drive.native.step;
    assert(peak.peak_raw==900 && peak.peak_ms==10 && peak.peak_limit==900);
    drive5::release();
    stop(f);
    for (int i=0;i<25;++i) step(f,center-side*1400);
    assert(f.host.pulse.complete() && !out);
  }
  for (const int side:{-1,1}) for (const bool grouped:{false,true}) {
    Fixture f;
    wind(f,side);
    // Same speed over 20 ms. A smaller offending step in the following
    // 10 ms interval must replace this larger, valid peak in the summary.
    f.advance(20);
    spring(0x1c,150); finish_out();
    f.report(center+side*3200);
    if (ctrl) finish_control();
    assert(f.host.pulse.phase==Pulse4::Playing);
    const auto& peak=f.host.pulse.drive.native.step;
    assert(peak.peak_raw==1800 && peak.peak_ms==20 && peak.peak_limit==1800);
    // Interrupt IN and GET_REPORT may share a service timestamp. They
    // must share the same 900-count budget, even if both deltas fit alone.
    if (grouped) {
      step(f,center+side*2600);
      assert(f.host.pulse.phase==Pulse4::Playing && !out);
      f.report(center+side*2299);
    } else step(f,center+side*2299);
    assert(f.host.pulse.phase==Pulse4::Stopping);
    f.report(center,249); // a later pedal input during STOP cannot mask the first fault
    stop(f);
    const auto& p=f.host.pulse;
    assert(p.phase==Pulse4::Abort && p.cancelled && !std::strcmp(p.reason(),"step_limit"));
    assert(peak.peak_raw==901 && peak.peak_ms==10 && peak.peak_limit==900);
  }

  // Exercise the calibrated endpoints via small movements. Exceeding either
  // endpoint by one count requests STOP while preserving the offending sample.
  for (const int side:{-1,1}) {
    Fixture f;
    play(f,100);
    const int bound=side<0?left:right;
    step(f,center+side*144); step(f,center+side*152);
    spring(0x1c,1); finish_out();
    int raw=center+side*152;
    unsigned clip=2;
    while (raw!=bound) {
      raw+=side*std::min(200,std::abs(raw-bound));
      refresh(f,raw,clip);
      clip=std::min(25u,clip+1);
    }
    assert(f.host.pulse.phase==Pulse4::Playing && f.host.pulse.drive.native.live);
    f.report(bound+side);
    stop(f);
    const auto& p=f.host.pulse;
    assert(p.cancelled && !std::strcmp(p.reason(),"off_center"));
    assert((side<0?p.low:p.high)==bound+side-center);
  }

  // An operator heartbeat can never extend the session past 30 s. Dropping
  // heartbeats must stop sooner, even if fresh input reports keep arriving.
  for (const unsigned deadline:{250u,30000u}) {
    Fixture f(UINT32_MAX-1500);
    const auto first=play(f,100);
    for (unsigned age=110;age<deadline;age+=10) {
      if (deadline==30000 && age%50==0) drive5::last=f.t;
      step(f,center);
      assert(f.host.pulse.phase==Pulse4::Playing);
      if (out) { spring(0x1c,1); finish_out(); }
    }
    f.advance(10);
    assert(f.t-first==deadline);
    stop(f);
    assert(!drive5::held(f.transport.epoch(),first,f.t));
  }

  for (int fault=0;fault<8;++fault) {
    Fixture f;
    play(f,100);
    step(f,center+160); step(f,center+200);
    spring(0x1c,1); finish_out();
    refresh(f,center+200,2);
    switch (fault) {
      case 0: drive5::checked_epoch=0; break;
      case 1: f.report(center+200,249); break;
      case 2: f.advance(30); break;
      case 3: rc::supervised::stalled=true; break;
      case 4: assert(f.host.ffb_request(0)); break;
      case 5: center53::requested=0; f.advance(20); break;
      case 6: center53::requested=1010; f.advance(20); break;
      case 7: f.report(center+501); break;
    }
    stop(f);
    rc::supervised::stalled=false;
    assert(!f.host.pulse.complete());
  }
  // The host may not count a mismatched reply or an interrupted transfer as
  // an acknowledged gain change. This also covers a STOP during refresh.
  for (int fault=0;fault<3;++fault) {
    Fixture f;
    play(f,1000);
    step(f,center-160); step(f,center-200);
    spring(0x1c,1); finish_out();
    step(f,center-200); step(f,center-200);
    spring(0x1c,2);
    drive5::release();
    f.advance(1);
    assert(out && f.host.pulse.drive.native.acknowledged==1);
    if (!fault) finish_out(USB_TRANSFER_STATUS_ERROR);
    else if (fault==1) finish_out(USB_TRANSFER_STATUS_COMPLETED,6);
    else { out->data_buffer[6]=255; finish_out(); }
    assert(f.host.ffb_errors() && f.host.ffb_state()==4);
    assert(f.host.pulse.drive.native.acknowledged==1 && !f.host.pulse.stop_ack);
  }
  drive5::cancel();
  center53::requested=0;
}

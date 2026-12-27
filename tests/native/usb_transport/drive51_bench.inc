// V5.1 USB fixture. All expectations below are independent of the encoder.
// The G29 is simulated and remains stationary unless a fault is injected.
{
  constexpr int center=31122;
  using Mode=DriveMode;
  constexpr Mode modes[]{Mode::Spring,Mode::SpringOffset,Mode::Positive,Mode::Negative};
  constexpr unsigned permille[]{25,50,75,100,125,150,175,200,225,250,275,300};
  constexpr unsigned constant[]{3,6,9,12,15,19,22,25,28,31,34,38};
  constexpr unsigned clips[]{6,12,19,25,31,38,44,51,57,63,70,76};
  constexpr unsigned slopes[]{8,8,9,10,12,13,14,15,15,15,15,15};
  const auto sign=[](Mode mode) { return mode==Mode::Negative?-1:1; };
  const auto arm=[&](Fixture& f,Mode mode,unsigned cap) {
    drive5::cancel();
    drive5::checked_epoch=f.transport.epoch();
    qualify(f);
    Pulse4::Settings s;
    s.mode=mode; s.cap=cap; s.first=f.t;
    drive5::begin(s.first);
    return s;
  };
  const auto play=[&](Fixture& f,Mode mode,unsigned cap) {
    const auto count=packets.size();
    const auto s=arm(f,mode,cap);
    assert(f.host.request4(sign(mode),f.transport.epoch(),center,s));
    assert(!out && !f.host.pulse.played);
    for (unsigned i=1;i<=10;++i) {
      step(f,center);
      assert(bool(out)==(i==10));
    }
    assert(f.host.pulse.played && !f.host.pulse.play_ack && packets.size()==count+1);
    assert(f.host.pulse.sent==s.first+100 && packets.back()[0]==0x11);
    finish_out();
    assert(f.host.pulse.play_ack && f.host.ffb_state()==3);
    return s;
  };
  const auto hold=[&](Fixture& f,unsigned duration) {
    for (unsigned i=10;i<=duration;i+=10) {
      if (i%50==0) drive5::last=f.t;
      step(f,center);
      assert(bool(out)==(i%20==0));
      if (out) {
        assert(packets.back()[0]==0x1c);
        finish_out();
      }
    }
  };
  const auto stop=[&](Fixture& f,bool latched=false) {
    const auto sequence=f.host.stop_sequence();
    const bool old_ack=f.host.pulse.stop_ack;
    if (!out) f.advance(1);
    assert(out); assert_packet(0x13);
    finish_out();
    assert(f.host.pulse.stop_ack==old_ack && f.host.stop_sequence()==sequence);
    f.advance(1);
    assert(out); assert_packet(0xf5);
    finish_out();
    f.advance(1);
    assert(!out && f.host.ffb_state()!=3 && drive5::gate==drive5::Closed);
    assert((f.host.ffb_state()==4)==latched);
    assert(f.host.stop_sequence()==sequence+(latched?0:1));
  };
  const auto observe=[&](Fixture& f) {
    const auto count=packets.size();
    for (int i=0;i<30;++i) step(f,center);
    assert(!out && packets.size()==count && !f.host.pulse.follow());
  };

  // Reject legacy raw levels, invalid percentages, skipped steps, signs, old
  // sessions and stale holds even if they reach the USB request path directly.
  for (const auto mode:modes) {
    Fixture f;
    const auto good=arm(f,mode,75);
    for (unsigned bad:{0u,1u,6u,24u,26u,49u,74u,76u,100u,150u,200u,201u,225u,300u,301u,325u,UINT32_MAX}) {
      auto s=good; s.cap=bad;
      assert(!f.host.request4(sign(mode),f.transport.epoch(),center,s));
    }
    assert(!f.host.request4(-sign(mode),f.transport.epoch(),center,good));
    assert(!f.host.request4(sign(mode),f.transport.epoch()+1,center,good));
    drive5::last=f.t-250;
    assert(!f.host.request4(sign(mode),f.transport.epoch(),center,good));
    assert(!out && packets.size()==7);
  }

  // Every mode must climb independently, with a new steering check between
  // consecutive runs. The first ramp crosses the 32-bit timestamp boundary.
  for (const auto mode:modes) {
    const bool spring=mode==Mode::Spring || mode==Mode::SpringOffset;
    Fixture f(UINT32_MAX-900);
    unsigned ceiling=75;
    for (unsigned k=0;k<12;++k) {
      const auto count=packets.size();
      const auto cap=permille[k];
      const auto peak=spring?clips[k]:constant[k];
      const auto& p=f.host.pulse;
      assert(p.limits.max_for(mode)==ceiling);
      auto s=play(f,mode,cap);
      unsigned previous=0;
      for (unsigned ms=0;ms<=2400;ms+=10) {
        if (ms) {
          if (ms%50==0) drive5::last=f.t;
          step(f,center);
          assert(bool(out)==(ms%20==0));
          if (!out) continue;
        }
        const auto& tx=packets.back();
        const unsigned level=spring?tx[6]:unsigned(sign(mode)*(int(tx[2])-128));
        assert(level>=previous && level<=previous+1 && level<=peak);
        const auto initial=spring?1u:0u;
        const unsigned increments=std::min(ms/20,100u);
        assert(level==initial+(peak-initial)*increments/100);
        previous=level;
        Payload expected{};
        expected[0]=ms?0x1c:0x11;
        if (spring) {
          const bool offset=mode==Mode::SpringOffset;
          expected[1]=0x0b;
          expected[2]=expected[3]=offset?0x7d:0x79;
          const auto slope=8+(slopes[k]-8)*std::min(ms,2000u)/2000;
          expected[4]=std::uint8_t(slope*17);
          expected[5]=offset?0x00:0x88;
          expected[6]=std::uint8_t(level);
        } else expected[2]=std::uint8_t(128+sign(mode)*int(level));
        assert(tx==expected);
        if (ms) finish_out();
        assert(p.limits.max_for(mode)==ceiling);
      }
      assert(p.drive.peak==peak && p.drive.updates==120);
      drive5::release(true);
      stop(f);
      assert(p.stop_ack && p.limits.max_for(mode)==ceiling);
      observe(f);
      assert(p.complete() && packets.size()==count+123);
      if (cap==ceiling && ceiling<300) ceiling+=25;
      for (auto other:modes) assert(p.limits.max_for(other)==(other==mode?ceiling:75));
      // Even a fresh hold at the new ceiling cannot reuse a sensor proof.
      s.first=f.t;
      s.cap=ceiling;
      drive5::begin(s.first);
      assert(!f.host.request4(sign(mode),f.transport.epoch(),center,s));
      assert(!out && packets.size()==count+123);
      drive5::cancel();
    }
    // A real disconnect must discard the earned ceiling on re-enumeration.
    const auto old=f.transport.epoch();
    event(false);
    if (ctrl) finish_control(USB_TRANSFER_STATUS_NO_DEVICE);
    if (in) finish_input(center,255,USB_TRANSFER_STATUS_NO_DEVICE);
    f.advance(1);
    assert(closed && !out && f.transport.epoch()!=old);
    event(true); f.advance(1);
    assert(!drive5::checked_epoch && f.host.pulse.limits.max_for(mode)==75);
  }

  // No increased ceiling from STOP, a short hold, travel outside the allowed
  // band, a post-stop fault, a stalled supervisor, or a failed STOP callback.
  for (unsigned fault=0;fault<16;++fault) {
    Fixture f;
    play(f,Mode::Positive,75);
    hold(f,fault==1?1200:2400);
    assert(f.host.pulse.limits.max_for(Mode::Positive)==75);
    switch (fault) {
      case 0: drive5::release(); break;
      case 1: drive5::release(true); break;
      case 2: f.report(center+181); break;
      case 3: f.report(center,249); break;
      case 4: rc::supervised::stalled=true; break;
      case 5: drive5::cancel(); break;
      case 6: case 7: case 13: drive5::release(true); break;
      case 8: drive5::last=f.t-250; break;
      case 9: drive5::last=f.t-250; drive5::release(true); break;
      case 10: assert(f.host.ffb_request(0)); drive5::release(true); break;
      case 11: drive5::release(true); f.advance(30); break; // gap before release is serviced
      case 12: drive5::release(true); f.advance(1); assert(f.host.ffb_request(0)); break;
      case 14: drive5::checked_epoch=0; drive5::release(true); break;
      case 15: ++drive5::first; drive5::release(true); break;
    }
    if (fault==7) {
      f.advance(1); assert(out); assert_packet(0x13);
      finish_out(USB_TRANSFER_STATUS_ERROR);
      assert(f.host.ffb_errors() && !f.host.pulse.stop_ack);
    } else {
      stop(f);
      rc::supervised::stalled=false;
      if (fault==6) {
        f.report(center,249);
        assert(f.host.pulse.cancelled);
        stop(f); // post-stop interlock reissues both STOP frames
      }
      if (fault==13) {
        assert(f.host.ffb_request(0));
        stop(f);
      }
      observe(f);
    }
    assert(f.host.pulse.limits.max_for(Mode::Positive)==75);
  }

  // The sample responsible for a travel or speed trip must be retained for
  // diagnosis, including the first reverse movement of an offset spring.
  for (const int delta:{-301,301}) {
    Fixture f;
    play(f,Mode::SpringOffset,75);
    hold(f,2000);
    f.report(center+delta);
    stop(f);
    const auto& p=f.host.pulse;
    assert(p.cancelled && p.low==std::min(delta,0) && p.high==std::max(delta,0));
    assert(p.limits.max_for(Mode::SpringOffset)==75);
  }
  // A changed calibration invalidates an earned step within the same epoch.
  {
    Fixture f;
    play(f,Mode::Spring,75);
    hold(f,2000);
    drive5::release(true);
    stop(f);
    observe(f);
    assert(f.host.pulse.limits.max_for(Mode::Spring)==100);
    assert(f.host.request4(0,f.transport.epoch(),center+1));
    assert(f.host.pulse.limits.max_for(Mode::Spring)==75);
  }

  // A refresh awaiting completion at the end of the ramp may not silently
  // count as delivered or be overwritten by the operator's release.
  for (unsigned fault=0;fault<3;++fault) {
    Fixture f;
    play(f,Mode::Negative,75);
    hold(f,1980);
    step(f,center); step(f,center);
    const Payload target{0x1c,0x00,0x77};
    assert(out && packets.back()==target && f.host.pulse.drive.peak==8);
    drive5::release(true);
    f.advance(1);
    assert(out && std::equal(target.begin(),target.end(),out->data_buffer));
    if (fault==0) finish_out(USB_TRANSFER_STATUS_ERROR);
    if (fault==1) finish_out(USB_TRANSFER_STATUS_COMPLETED,6);
    if (fault==2) { out->data_buffer[2]^=1; finish_out(); }
    assert(f.host.ffb_errors() && f.host.ffb_state()==4);
    f.advance(20);
    stop(f,true);
    assert(!f.host.pulse.stop_ack && f.host.pulse.drive.peak==8);
    assert(f.host.pulse.limits.max_for(Mode::Negative)==75);
  }
  drive5::cancel();
}

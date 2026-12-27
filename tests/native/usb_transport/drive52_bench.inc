{
  using Mode=DriveMode;
  for (auto mode:{Mode::Spring,Mode::SpringOffset}) {
    Fixture f;
    drive5::cancel();
    drive5::checked_epoch=f.transport.epoch();
    qualify(f);
    Pulse4::Settings s;
    s.mode=mode; s.cap=300; s.first=f.t;
    drive5::begin(s.first);
    assert(f.host.request4(1,f.transport.epoch(),31122,s));
    for (unsigned i=10;i<=3500;i+=10) {
      if (i%50==0) drive5::last=f.t;
      step(f,31122);
      if (out) {
        const auto tx=packets.back();
        assert(tx[1]==0 && tx[2]>=90 && tx[2]<=166);
        if (mode==Mode::Spring || i>=2700) assert(tx[2]==128);
        if (mode==Mode::SpringOffset && i==2100) assert(tx[2]==111);
        finish_out();
      }
    }
    assert(f.host.pulse.drive.updates>150);
    drive5::release(true);
    f.advance(1); assert(out); assert_packet(0x13); finish_out();
    f.advance(1); assert(out); assert_packet(0xf5); finish_out();
    for (int j=0;j<30;j++) step(f,31122);
    assert(f.host.pulse.complete());
  }
  for (int side:{-1,1}) {
    for (unsigned cap=25;cap<=300;cap+=25) {
      drive5::Run r;
      for (unsigned t=0;t<=3200;t+=20) {
        auto tx=r.dynamic(Mode::Spring,32000,32000+side*1000,cap,{9,9,9},t!=0,t,t);
        r.updated=t;
        assert(tx[0] && (int(tx[2])-128)*side>=0);
        assert(unsigned(std::abs(int(tx[2])-128))<=127*cap/1000);
      }
      assert(r.command==side*int(127*cap/1000));
      r.dynamic(Mode::Spring,32000,32000,cap,{9,0,9},true,3220,3220);
      assert(r.command==0);
    }
    drive5::Run r;
    r.dynamic(Mode::Spring,32000,32000,150,{0,9,0},false,0,0);
    r.dynamic(Mode::Spring,32000,32000+side*100,150,{0,9,0},true,2000,20);
    assert(r.command==side);
  }
  drive5::cancel();
}

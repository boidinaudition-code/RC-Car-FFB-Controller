// Même chemin que sur la station, avec un D1 simulé et de vrais octets UART.
void hold_scenario() {
    using namespace rc::contracts;
    namespace st=rc::steer;
    using A=HoldAction;
    assert(st::progress(A::Ffb,999).percent==99 && st::progress(A::Arm,1000).percent==100);
    assert(st::progress(A::Ffb,0xffffffffu).percent==100);
    const auto panel=[&](A action=A::None,unsigned pct=0) {
        const auto& status=last_status;
        const auto snap=st::panel_snapshot(status,true,true);
        assert(st::panel_snapshot(status,true,false).hold.action==A::None);
        assert(st::panel_snapshot(status,false,true).hold.action==A::None);
        assert(snap.hold.action==action && snap.hold.percent==pct);
        if (action!=A::None) {
            assert(!snap.calibration_step && !snap.calibration_total && snap.reason==Reason::None);
            assert(status.local==State::Disarmed && !status.ffb_active && !last_status.wheel.stop);
        }
        rc::wire::Codec codec;
        std::array<std::uint8_t,256> data{};
        auto encode=[&](Snapshot s) {
            return codec.encode_uart({{UartType::Snapshot,1,2,4},s},Direction::StationToCyd,
                                     {data.data(),data.size()}).value;
        };
        auto len=encode(snap);
        assert(len && *len>1 && data[*len-1]==0);
        auto copy=codec.decode_uart({data.data(),*len-1},Direction::StationToCyd);
        assert(copy.value);
        const auto d=std::get<Snapshot>(copy.value->payload).dashboard;
        const auto received=d.screen==Screen::HoldFfb ? A::Ffb : d.screen==Screen::HoldArm ? A::Arm:A::None;
        assert(received==action && d.progress==pct);
        if (action!=A::None) {
            assert(d.power==Power::Disarmed);
            auto bad=snap; bad.dashboard.progress=101; assert(!encode(bad));
            bad=snap; bad.dashboard.screen=Screen::Count; assert(!encode(bad));
            bad=snap; bad.dashboard.power=Power::Armed; assert(!encode(bad));
            bad=snap; bad.dashboard.profile=4; assert(!encode(bad));
            bad=snap; bad.dashboard.force=Force::On; assert(!encode(bad));
        }
    };
    auto begin=[&](unsigned key,A action) {
        buttons=key; wait_us(station_us); panel(action,0);
        wait_us(500000); panel(action,50);
    };
    auto finish=[&](A action) {
        wait_us(490000); panel(action,99);
        wait_us(10000); panel(action,100); idle();
        wait_us(300000); panel(action,100); idle();
        if(action==A::Ffb) assert(!last_status.ffb_requested);
        buttons=0; wait_us(station_us); panel();
    };
    panel(); idle();
    for(auto key:{r3,options}) {
        const auto action=key==r3?A::Ffb:A::Arm;
        begin(key,action); buttons=0; wait_us(680000); panel(); passive(); idle();
        begin(key,action); throttle=100; wait_us(50000); panel();
        throttle=255; wait_us(1150000); panel();
        buttons=0; wait_us(700000); panel(); passive(); idle();
    }
    buttons=options|r3; wait_us(1200000); panel(); idle(); passive();
    buttons=0; wait_us(600000);
    batch=true; begin(r3,A::Ffb); finish(A::Ffb); batch=false;
    assert(last_status.ffb_requested && !last_status.ffb_active);
    // OPTIONS trop tôt après R3 ne doit jamais afficher une validation.
    buttons=options; wait_us(1200000); panel(); idle();
    buttons=0; wait_us(700000); assert(last_status.armable);
    begin(options,A::Arm); finish(A::Arm);
    wait_us(250000); panel(); assert(last_status.ffb_active && last_status.local==State::Armed);
    buttons=share; wait_us(200000); buttons=0; wait_us(1400000); panel(); idle(); passive();
    begin(options,A::Arm); buttons=share; wait_us(40000); panel();
    buttons=0; wait_us(1500000); idle(); passive();
    begin(r3,A::Ffb); usb=false; wait_us(50000); panel();
    buttons=0; usb=true; wait_us(1500000); panel(); idle(); passive();
}

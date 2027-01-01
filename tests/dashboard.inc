// Exerce les palettes, les rapports USB et le vrai décodeur UART côté écran.
void dashboard_scenario() {
    using namespace rc::contracts;
    auto read=[]() {
        rc::wire::Codec codec;
        std::array<std::uint8_t,kMaxCobsBytes+1> bytes{};
        const auto s=rc::steer::panel_snapshot(last_status,true,true);
        const auto len=codec.encode_uart({{UartType::Snapshot,1,2,4},s},Direction::StationToCyd,
                                         {bytes.data(),bytes.size()}).value;
        assert(len && *len==62 && !bytes[*len-1]);
        auto frame=codec.decode_uart({bytes.data(),*len-1},Direction::StationToCyd);
        assert(frame.value);
        return std::get<Snapshot>(frame.value->payload).dashboard;
    };
    wait_us(4200000); idle();
    assert(read().screen==Screen::Ready);
    buttons=1u<<3;wait_us(610000);
    assert(read().screen==Screen::HoldDiag && read().progress==60);
    wait_us(500000);buttons=0;wait_us(35000);
    auto info=read();
    assert(info.screen==Screen::Diagnostic && info.age_ms<60 && info.steer_us==1500 &&
           info.esc_us==1500 && info.roll!=Dashboard::invalid && info.yaw_rate!=Dashboard::invalid);
    buttons=1u<<3;wait_us(40000);buttons=0;wait_us(620000);
    assert(read().screen==Screen::Ready);
    arm(); wait_us(700000);
    assert(read().screen==Screen::Drive && read().gear==Gear::Forward && read().force==Force::Off);
    throttle=180; buttons=left_paddle; wait_us(100000);
    assert(read().screen==Screen::GearPedals && read().requested==Gear::Reverse);
    buttons=0;throttle=255;wait_us(200000);
    buttons=left_paddle;wait_us(40000);
    assert(read().screen==Screen::GearNeutral && read().gear==Gear::Forward);
    wait_us(800000); buttons=0;wait_us(500000);
    assert(read().gear==Gear::Forward && read().screen==Screen::Drive);
    // Retarder l'acquittement en gardant la liaison en deçà de 150 ms.
    peer.mute_telemetry=true;
    buttons=left_paddle; wait_us(100000);
    assert(read().screen==Screen::GearPending && read().gear==Gear::Forward &&
           read().requested==Gear::Reverse && last(gas)==1500);
    buttons=0;peer.mute_telemetry=false;wait_us(60000);
    assert(read().screen==Screen::GearConfirmed && read().gear==Gear::Reverse);
    const auto ack=last_status.gear_since;
    while(last_status.now-ack<1200) {
        assert(read().screen==Screen::GearConfirmed);
        wait_us(station_us);
    }
    assert(read().screen==Screen::Drive && read().gear==Gear::Reverse);
    shift(right_paddle);
    assert(read().screen==Screen::GearConfirmed && read().gear==Gear::Forward);
    buttons=psbutton;wait_us(30000);
    assert(read().screen!=Screen::GearConfirmed && read().last_cut==Cut::PS && read().gear==Gear::Unknown);
    buttons=0;wait_us(1600000);idle();
    assert(read().screen==Screen::Ready && read().last_cut==Cut::PS);
    arm();shift(left_paddle);assert(read().screen==Screen::GearConfirmed);
    edge(nc,true);dispatch();wait_us(500000);
    assert(read().screen==Screen::Stop && read().last_cut==Cut::Stop &&
           read().power==Power::Stop && read().gear==Gear::Unknown);
    quiet();
}

// Sport, après armement en marche avant. Un coup de frein peut durer moins
// que la période PWM de 20 ms. Contrôler les fronts D7 réellement observés.
void check_short_brake(unsigned hold_us, unsigned phases) {
    assert(hold_us>=station_us && hold_us<=20000 && (phases==20 || phases==200));
    const auto stride=20000u/phases;
    unsigned lost=0, maximum=0;
    for(unsigned phase=0;phase<phases;++phase) {
        throttle=124; brake=255; wait_us(160000);
        assert(!last_status.reverse && last(gas)==1750);
        const auto first=(gas.size()+1)/2;
        throttle=255; brake=0; wait_us(hold_us);
        brake=255; wait_us(80000+stride-hold_us);
        unsigned hits=0;
        bool released=false;
        for(auto j=first;j<gas.size()/2;++j) {
            assert(gas[2*j].high && !gas[2*j+1].high);
            const auto width=gas[2*j+1].us-gas[2*j].us;
            if(width==1000) { assert(!released); ++hits; }
            else if(width==1500) released=true;
            else assert(width==1750 && !hits && !released);
        }
        if(!hits) ++lost;
        maximum=std::max(maximum,hits);
        assert(last_status.local==rc::contracts::State::Armed && !last_status.reverse);
        assert(released && last(gas)==1500);
    }
    std::cout << "Frein Sport " << hold_us/1000 << " ms, périodes station "
              << station_us/1000 << " ms, " << lost << "/" << phases
              << " sans frein sur D7, maximum " << maximum << " impulsion(s)" << std::endl;
    assert(lost==0 && maximum<=2);
}

// Inclus dans le banc USB simulé. Le contrôle des anciens ffb_request non nuls
// et des sept transferts d'initialisation reste commun avec les profils V1-V4.
{
  constexpr int center = 31122;
  const auto sign = [](DriveMode mode) { return mode == DriveMode::Negative ? -1 : 1; };
  const auto prepare = [&](Fixture& f, DriveMode mode) {
    drive5::cancel();
    drive5::checked_epoch = f.transport.epoch();
    qualify(f);
    Pulse4::Settings s;
    s.mode = mode;
    s.first = f.t;
    drive5::begin(s.first);
    drive5::last = f.t;
    return s;
  };
  const auto play = [&](Fixture& f, DriveMode mode, unsigned cap = 6) {
    auto s = prepare(f, mode);
    s.cap = cap;
    assert(f.host.request4(sign(mode), f.transport.epoch(), center, s));
    for (unsigned i = 1; i <= 10; ++i) {
      step(f, center);
      assert(bool(out) == (i == 10));
    }
    assert(f.host.pulse.played && !f.host.pulse.play_ack && packets.size() == 8);
    assert(f.host.pulse.sent == s.first + 100);
    finish_out();
    assert(f.host.pulse.play_ack && f.host.ffb_state() == 3);
    return s;
  };
  const auto stops = [](Fixture& f) {
    if (!out) f.advance(1);
    assert(out);
    assert_packet(0x13);
    finish_out();
    assert(!f.host.pulse.stop_ack);
    f.advance(1);
    assert(out);
    assert_packet(0xf5);
    finish_out();
    f.advance(1);
    assert(!out && f.host.ffb_state() != 3);
    assert(drive5::gate == drive5::Closed);
  };

  {
    Transport transport;
    IdfHost unconnected(transport);
    assert(!unconnected.arm_native(10));
    Fixture f;
    drive5::checked_epoch = f.transport.epoch();
    drive5::begin(f.t);
    Pulse4::Settings s;
    s.mode = DriveMode::Spring;
    s.first = f.t;
    assert(!f.host.request4(1, f.transport.epoch(), center, s));
    assert(!out && packets.size() == 7); // Pas de vérification du capteur.
  }

  // Même après la vérification dynamique, aucune commande ancienne, session
  // périmée ou discordance entre le sens et le mode ne peut produire un OUT.
  for (int bad = 0; bad < 18; ++bad) {
    Fixture f;
    auto s = prepare(f, DriveMode::Positive);
    auto epoch = f.transport.epoch();
    int direction = 1;
    switch (bad) {
      case 0: s = {}; break;
      case 1: s = {6, 150, false, true}; break;
      case 2: s = {0, 60, true, false, 0, true}; break;
      case 3: s.mode = DriveMode::Check; break;
      case 4: direction = -1; break;
      case 5: s.mode = DriveMode::Negative; break;
      case 6: s.mode = DriveMode::Spring; direction = -1; break;
      case 7: ++epoch; break;
      case 8: drive5::checked_epoch = epoch + 1; break;
      case 9: --s.first; break;
      case 10: drive5::cancel(); break;
      case 11: drive5::release(); break;
      case 12: drive5::last = f.t - 250; break;
      case 13: s.cap = 0; break;
      case 14: s.cap = 7; break;
      case 15: s.mode = static_cast<DriveMode>(77); break;
      case 16: drive5::prepared = f.t - 10000; break;
      case 17: drive5::last = f.t + 11; break;
    }
    assert(!f.host.request4(direction, epoch, center, s));
    assert(!f.host.pulse.played && !out && packets.size() == 7);
  }

  // Oracles des sept octets, indépendants du générateur de trames. Les deux
  // centres de ressort diffèrent à la fois sur les bits hauts et les bits fins.
  const struct { DriveMode mode; Payload initial; unsigned peak; } cases[] = {
    {DriveMode::Spring,       {0x11, 0x0b, 0x79, 0x79, 0x88, 0x88, 1}, 12},
    {DriveMode::SpringOffset, {0x11, 0x0b, 0x7d, 0x7d, 0x88, 0x00, 1}, 12},
    {DriveMode::Positive,     {0x11, 0x00, 0x80}, 6},
    {DriveMode::Negative,     {0x11, 0x00, 0x80}, 6},
  };
  for (const auto& test : cases) for (unsigned cap = 1; cap <= 6; ++cap) {
    Fixture f(UINT32_MAX - 900);
    play(f, test.mode, cap);
    assert(packets.back() == test.initial);
    const bool spring = test.initial[1] == 0x0b;
    const unsigned peak = test.peak * cap / 6;
    unsigned prev = spring ? 1 : 0;
    for (unsigned ms = 10; ms <= 1200; ms += 10) {
      if (ms % 50 == 0) drive5::last = f.t;
      step(f, center);
      assert(bool(out) == (ms % 20 == 0));
      if (!out) continue;
      const auto& packet = packets.back();
      const unsigned level = spring ? packet[6] : sign(test.mode) * (int(packet[2]) - 128);
      assert(prev <= level && level <= prev + 1 && level <= peak);
      if (ms == 500) assert(level == peak / 2);
      if (ms >= 1000) assert(level == peak);
      prev = level;
      Payload expected = test.initial;
      expected[0] = 0x1c;
      if (spring) expected[6] = std::uint8_t(level);
      else expected[2] = std::uint8_t(128 + sign(test.mode) * int(level));
      assert(packet == expected);
      finish_out();
    }
    assert(packets.size() == 68 && f.host.pulse.drive.peak == peak);
    assert(f.host.pulse.drive.updates == 60);
    drive5::release();
    stops(f);
    for (int j = 0; j < 30; ++j) step(f, center);
    assert(f.host.pulse.stop_ack && f.host.pulse.complete());
    assert(!f.host.pulse.follow() && !out && packets.size() == 70);
  }

  // La tâche USB doit appliquer les délais même si la console ne réagit plus.
  // Pour le cas à 400 ms, la préparation date déjà de 9600 ms au premier hold.
  for (const unsigned deadline : {250u, 400u, 5000u}) {
    Fixture f(UINT32_MAX - 800);
    const auto s = play(f, DriveMode::Positive);
    if (deadline == 400) drive5::prepared = s.first - 9600;
    for (unsigned elapsed = 110; elapsed < deadline; elapsed += 10) {
      if (deadline != 250 && elapsed % 50 == 0) drive5::last = f.t;
      step(f, center);
      if (out) {
        assert(packets.back()[0] == 0x1c);
        finish_out();
      }
    }
    f.advance(9);
    assert(!out && f.host.ffb_state() == 3 && f.t - s.first == deadline - 1);
    f.advance(1);
    assert(out && f.t - s.first == deadline);
    stops(f);
    assert(f.host.pulse.cancelled && f.host.pulse.phase == Pulse4::Abort);
  }
  // Invalidation entre acceptation et départ effectif. Aucun PLAY ne doit partir.
  for (int fault = 0; fault < 4; ++fault) {
    Fixture f;
    const auto s = prepare(f, DriveMode::Positive);
    assert(f.host.request4(1, f.transport.epoch(), center, s));
    for (int i = 0; i < 9; ++i) step(f, center);
    if (fault == 0) drive5::cancel();
    if (fault == 1) drive5::release();
    if (fault == 2) drive5::checked_epoch = 0;
    if (fault == 3) f.report(center + 33);
    step(f, center);
    assert(!f.host.pulse.played);
    stops(f);
    assert(packets.size() == 9);
  }
  for (const auto& test : cases) {
    for (int side : {-1, 1}) {
      Fixture f;
      play(f, test.mode);
      const int limit = test.initial[1] == 0x0b ? 1800 : 180;
      for (int d = 0; d < limit; d += 300) {
        step(f, center + side * std::min(d + 300, limit));
        if (out) {
          assert(packets.back()[0] == 0x1c);
          finish_out();
        }
      }
      assert(!out && f.host.ffb_state() == 3);
      const auto count = packets.size();
      f.report(center + side * (limit + 1));
      stops(f);
      assert(f.host.pulse.cancelled && packets.size() == count + 2);
    }
  }
  for (int fault = 0; fault < 8; ++fault) {
    Fixture f;
    play(f, DriveMode::Spring);
    switch (fault) {
      case 0: drive5::cancel(); break;
      case 1: f.report(center, 249); break;
      case 2: finish_input(center, 255, USB_TRANSFER_STATUS_COMPLETED, 0x18); break;
      case 3: f.advance(30); break;
      case 4: rc::supervised::stalled = true; break;
      case 5: rc::supervised::stop_needed = true; break;
      case 6: assert(f.host.ffb_request(0)); break;
      case 7: f.report(center + 301); break;
    }
    stops(f);
    rc::supervised::stalled = rc::supervised::stop_needed = false;
    assert(f.host.pulse.cancelled && packets.size() == 10);
  }

  // STOP pendant un OUT déjà soumis. Attendre son retour sans remplacer son
  // tampon. Si le transfert expire, conserver le verrou après récupération.
  for (const bool timeout : {false, true}) {
    Fixture f;
    play(f, DriveMode::Positive);
    step(f, center);
    step(f, center);
    assert(out && packets.back()[0] == 0x1c);
    const auto pending = packets.back();
    drive5::release();
    f.advance(1);
    assert(out && std::equal(pending.begin(), pending.end(), out->data_buffer));
    if (timeout) {
      f.advance(29);
      assert(f.host.ffb_state() == 4 && f.host.ffb_errors());
      f.advance(20);
      assert(halted && flushed && out && packets.size() == 9);
      finish_out(USB_TRANSFER_STATUS_CANCELED);
      f.advance(20);
      assert(clears == 1);
    } else {
      finish_out();
      assert(!f.host.pulse.stop_ack);
    }
    stops(f);
    assert(f.host.pulse.stop_ack == !timeout && packets.size() == 11);
    assert((f.host.ffb_state() == 4) == timeout);
  }
  // Le transfert de mise à jour est déjà parti au moment de la faute.
  // Son callback ne doit ni confirmer le STOP ni permettre un nouvel effet.
  for (int fault = 0; fault < 4; ++fault) {
    Fixture f;
    play(f, DriveMode::Negative);
    step(f, center);
    step(f, center);
    assert(out && packets.back()[0] == 0x1c);
    if (fault == 0) finish_out(USB_TRANSFER_STATUS_ERROR);
    if (fault == 1) finish_out(USB_TRANSFER_STATUS_COMPLETED, 6);
    if (fault == 2) { out->data_buffer[2] ^= 1; finish_out(); }
    if (fault == 3) {
      event(false);
      finish_out(USB_TRANSFER_STATUS_NO_DEVICE);
      finish_input(center, 255, USB_TRANSFER_STATUS_NO_DEVICE);
      f.advance(1);
      assert(closed && packets.size() == 9 && !f.host.pulse.stop_ack);
      continue;
    }
    assert(f.host.ffb_errors() && f.host.ffb_state() == 4);
    f.advance(20);
    stops(f);
    assert(!f.host.pulse.stop_ack && f.host.ffb_state() == 4 && packets.size() == 11);
  }
  drive5::cancel();
}

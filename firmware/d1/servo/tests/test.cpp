#include "qualified.hpp"
#include "console.hpp"
#include <cassert>
#include <cerrno>
#include <cstdio>
#include <string>
#include <sys/random.h>
#include <vector>
using namespace servo_bench;

struct Writer {
    std::vector<uint16_t> writes;
    unsigned stops = 0, attempts = 0;
    bool accept = true;
    bool apply(uint16_t us) {
        ++attempts;
        if (!accept) return false;
        writes.push_back(us);
        return true;
    }
    void inhibit() { ++stops; }
};
struct Entropy {
    unsigned n = 0;
    bool next(Token& t) { t.fill(0x5a); t[0] = static_cast<uint8_t>(++n); return true; }
};
constexpr Envelope synthetic{true, 910, 2090, 1390, 1640, {1511, 1422, 1603}, 20};

static void original_oracle() {
    Writer out;
    Entropy rng;
    Qualified bench(synthetic, out, rng);
    const Inputs released{{false, 0}, true, true, true, true, false};
    bench.observe(0, released);
    bench.observe(30, released);
    assert(bench.enter() == Code::Ok);
    assert(bench.prepare(31, Preset::Center).code == Code::Ok && "qualified simulated preparation must be admitted");
    assert(out.writes.empty());
}
struct OsEntropy {
    bool next(Token& t) {
        size_t used = 0;
        while (used < t.size()) {
            const auto n = getrandom(t.data() + used, t.size() - used, GRND_NONBLOCK);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return false;
            used += static_cast<size_t>(n);
        }
        return true;
    }
};
struct Tx {
    bool available = true, accepts = true;
    std::vector<std::string> lines;
    bool ready() const { return available; }
    bool try_send(const char* line, size_t n) {
        if (!available || !accepts) return false;
        assert(n < kJsonCapacity && line[n-1] == '\n');
        lines.emplace_back(line, n);
        return true;
    }
    void has(Text needle) const { assert(!lines.empty() && lines.back().find(needle) != std::string::npos); }
};
template<class C> void line(C& c, Ms t, Text s) {
    for (unsigned char ch : s) c.ingest(t, t, ch);
}
template<class C> void command(C& c, Ms t, Text s) {
    line(c, t, s);
    c.process(t);
}

static void passive_serial() {
    Passive p;
    Tx tx;
    Console c(p, tx);
    c.boot(); tx.has("RC_D1_SERVO_BENCH_V1");
    command(c, 0, "4294967295 version\r\n");
    tx.has("\"req_id\":4294967295"); tx.has("servo_bench");
    command(c, 0, "1 help\n"); tx.has("bench hold");
    c.observe(0, {{true, 0}, true});
    command(c, 0, "2 pwm status\n");
    tx.has("\"nc_open\":true"); tx.has("\"nc_open_seen\":true"); tx.has("\"nc_closed_stable\":false");
    command(c, 0, "3 service enter isolated\n"); tx.has("NOT_HEALTHY");
    c.observe(1, {{false, 0}, true});
    c.observe(30, {{false, 0}, true});
    assert(!p.nc().stable);
    c.observe(31, {{false, 0}, true});
    command(c, 31, "4 service enter isolated\n"); tx.has("\"code\":\"OK\"");
    assert(p.servicing());
    command(c, 31, "5 bench prepare servo center\n"); tx.has("NOT_QUALIFIED");
    command(c, 31, "6 bench confirm 11111111111111111111111111111111\n"); tx.has("NOT_QUALIFIED");
    command(c, 31, "7 bench hold 11111111111111111111111111111111 1\n"); tx.has("NOT_QUALIFIED");
    command(c, 31, "8 service exit\n"); tx.has("\"code\":\"OK\"");
    assert(!p.servicing());
    c.observe(32, {{false, 1}, true}); // pulse latched in the backend despite closed level
    command(c, 32, "9 pwm status\n");
    tx.has("\"nc_open\":false"); tx.has("\"nc_open_seen\":true"); tx.has("\"nc_generation\":1");
    tx.has("\"last_event\":\"NC_EVENT\""); tx.has("\"pwm_us\":null");
    c.observe(61, {{false, 1}, true}); assert(!p.nc().stable);
    c.observe(62, {{false, 1}, true}); assert(p.nc().stable);
    command(c, 62, "10 status\n"); tx.has("\"nc_closed_stable\":true"); tx.has("NOT_QUALIFIED");
    c.fault(); line(c, 63, "STOP\n"); tx.has("IO_ERROR"); assert(!p.stopped());
    command(c, 64, "11 health\n"); tx.has("\"uart_faults\":1");
    for (unsigned i = 0; i < 4; ++i) line(c, 65, "12 status\n");
    assert(c.pending() == 4);
    line(c, 65, "13 status\n"); tx.has("\"status\":\"BUSY\"");
    line(c, 65, "STOP\r\n"); tx.has("\"req_id\":null");
    assert(p.stopped() && c.pending() == 0);
    command(c, 66, "14 service enter isolated\n"); tx.has("NOT_HEALTHY");
    command(c, 66, "15 status\n"); tx.has("\"blocker\":\"STOP\"");
    for (const auto& record : tx.lines) {
        assert(record.find("11111111111111111111111111111111") == std::string::npos);
        fputs(record.c_str(), stdout); // Passif : aucune réponse de préparation ne peut porter de token.
    }
    Passive reboot;
    assert(!reboot.servicing() && !reboot.stopped() && !reboot.safe());
}

static void strict_framing() {
    Passive p;
    Tx tx;
    Console c(p, tx);
    const auto rejects = [&](Text msg, Text code) {
        const auto size = tx.lines.size();
        command(c, 1, msg);
        assert(tx.lines.size() == size + 1);
        tx.has(code);
        assert(!p.stopped());
    };
    rejects("0 status\n", "BAD_ARG");
    rejects("01 status\n", "BAD_ARG");
    rejects("4294967296 status\n", "BAD_ARG");
    rejects("+1 status\n", "BAD_ARG");
    rejects("1  status\n", "BAD_SYNTAX");
    rejects(" 1 status\n", "BAD_SYNTAX");
    rejects("1 status \n", "BAD_SYNTAX");
    rejects("1\tstatus\n", "BAD_SYNTAX");
    rejects("STOP\r\r\n", "BAD_SYNTAX");
    rejects("STOP extra\n", "BAD_ARG");
    rejects("1 stop\n", "UNKNOWN_CMD");
    rejects("1 status extra\n", "UNKNOWN_CMD");
    rejects("1 bench prepare servo 1500\n", "BAD_ARG");
    rejects("1 set_pwm 1500\n", "UNKNOWN_CMD");
    rejects("1 bench hold 11111111111111111111111111111111 00\n", "BAD_ARG");
    rejects("1 bench hold 11111111111111111111111111111111 4294967296\n", "BAD_ARG");
    rejects("1 bench confirm AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA\n", "BAD_ARG");
    rejects("1 bench confirm 00000000000000000000000000000000\n", "BAD_ARG");
    rejects("1 bench confirm bad\\\"secret\n", "BAD_ARG");
    assert(tx.lines.back().find("secret") == std::string::npos);
    rejects("1 service enter\n", "UNKNOWN_CMD");
    rejects("1 capture pwm 11\n", "BAD_ARG");
    rejects("1 capture pwm 10\n", "UNSUPPORTED");
    rejects("1 bench prepare esc neutral\n", "UNSUPPORTED");
    rejects("1 bench prepare ffb zero\n", "UNSUPPORTED");
    rejects("1 status\xff\n", "BAD_SYNTAX");
    rejects(Text("STOP\0\n", 6), "BAD_SYNTAX");
    rejects("1 " + std::string(125, 'x') + "\r\n", "UNKNOWN_CMD"); // 128, CR compris
    rejects("1 " + std::string(126, 'x') + "\r\n", "BAD_LENGTH");
    rejects("STOP" + std::string(125, 'x') + "\n", "BAD_LENGTH");
    line(c, UINT32_MAX-100, "17 sta");
    command(c, 148, "tus\n"); tx.has("\"req_id\":17"); tx.has("\"code\":\"OK\""); // 249 ms
    line(c, UINT32_MAX-100, "ST");
    line(c, 149, "OP\n"); tx.has("BAD_SYNTAX"); assert(!p.stopped()); // 250 ms
    command(c, 149, "18 status\n"); tx.has("\"req_id\":18");
    line(c, 149, "STOP\r\n"); assert(p.stopped());
}

template<class Rng = Entropy>
struct Rig {
    Writer out;
    Rng rng;
    Qualified<Writer, Rng> bench;
    Tx tx;
    Console<Qualified<Writer, Rng>, Tx> c;
    Inputs in{{false, 0}, true, true, true, true, false};
    explicit Rig(Ms t = 0, Envelope e = synthetic) : bench(e, out, rng), c(bench, tx) {
        c.observe(t-32, in);
        c.observe(t-2, in);
        assert(bench.enter() == Code::Ok);
    }
    Token prepare(Ms t, Preset preset = Preset::Center) {
        const auto r = bench.prepare(t, preset);
        assert(r.code == Code::Ok && r.token != Token{});
        return r.token;
    }
    Token active(Ms t) {
        const auto token = prepare(t-2);
        assert(bench.confirm(t-1, t-1, token) == Code::Ok);
        in.hold = true;
        c.observe(t, in);
        assert(bench.hold(t, t, token, 1) == Code::Ok);
        bench.opportunity(t, in);
        assert(out.writes.size() == 1);
        return token;
    }
};

static std::string token_reply(const Tx& tx) {
    const auto& s = tx.lines.back();
    const auto pos = s.find("\"token\":\"");
    assert(pos != std::string::npos);
    const auto token = s.substr(pos + 9, 32);
    assert(s[pos + 9 + 32] == '"');
    Token parsed{};
    assert(decode_token(token, parsed));
    return token;
}
static void positive_console() {
    Rig<OsEntropy> r;
    constexpr const char* names[] = {"center", "left", "right"};
    constexpr uint16_t expected[] = {1511, 1422, 1603};
    std::string previous;
    for (unsigned i = 0; i < 3; ++i) {
        const Ms t = 400*i + 10;
        r.in.hold = false;
        r.c.observe(t, r.in);
        const auto before = r.out.writes.size();
        const auto first_response = r.tx.lines.size();
        command(r.c, t, std::string("1 bench prepare servo ") + names[i] + "\n");
        const auto token = token_reply(r.tx);
        assert(token != previous);
        previous = token;
        r.bench.opportunity(t, r.in);
        command(r.c, t+1, "2 bench confirm " + token + "\n");
        r.tx.has("\"code\":\"OK\"");
        r.bench.opportunity(t+1, r.in);
        assert(r.out.writes.size() == before);
        r.in.hold = true;
        r.c.observe(t+2, r.in);
        command(r.c, t+2, "3 bench hold " + token + " 1\n");
        r.tx.has("\"code\":\"OK\"");
        assert(r.out.writes.size() == before); // Parse/admission cannot write.
        r.bench.opportunity(t+2, r.in);
        r.bench.opportunity(t+2, r.in);
        r.bench.opportunity(t+21, r.in);
        assert(r.out.writes.size() == before+1 && r.out.writes.back() == expected[i]);
        r.bench.opportunity(t+22, r.in);
        r.bench.opportunity(t+102, r.in); // several missed opportunities: only one output
        r.bench.opportunity(t+103, r.in);
        assert(r.out.writes.size() == before+3 && r.out.writes.back() == expected[i]);
        command(r.c, t+104, "4 bench hold " + token + " 2\n"); r.tx.has("\"code\":\"OK\"");
        command(r.c, t+105, "5 bench prepare servo left\n"); r.tx.has("BUSY");
        if (i == 0) {
            r.in.hold = false;
            r.bench.opportunity(t+106, r.in);
            assert(r.bench.last() == Reason::Released);
        } else if (i == 1) {
            command(r.c, t+106, "6 bench cancel\n");
            assert(r.bench.last() == Reason::Cancel);
        } else {
            command(r.c, t+106, "6 service exit\n");
            assert(!r.bench.servicing() && r.bench.last() == Reason::Exit);
        }
        r.bench.opportunity(t+126, r.in);
        assert(r.out.stops == i+1 && r.out.writes.size() == before+3);
        for (size_t j = first_response+1; j < r.tx.lines.size(); ++j) {
            assert(r.tx.lines[j].find(token) == std::string::npos);
            assert(r.tx.lines[j].find("\"token\"") == std::string::npos);
        }
    }
}

static void deadlines(Ms base) {
    for (const Ms delay : {9999u, 10000u}) {
        Rig r(base);
        const auto t = r.prepare(base);
        const auto code = r.bench.confirm(base+delay, base+delay-1, t);
        assert(code == (delay == 9999 ? Code::Ok : Code::Expired));
        assert(r.out.writes.empty());
    }
    for (const Ms delay : {249u, 250u}) {
        Rig r(base);
        const auto t = r.prepare(base);
        assert(r.bench.confirm(base+1, base+1, t) == Code::Ok);
        r.in.hold = true;
        r.c.observe(base+2, r.in);
        const auto code = r.bench.hold(base+1+delay, base+delay, t, 1);
        assert(code == (delay == 249 ? Code::Ok : Code::Expired));
        r.bench.opportunity(base+1+delay, r.in);
        assert(r.out.writes.size() == (delay == 249 ? 1u : 0u));
    }
    for (const Ms delay : {249u, 250u}) {
        Rig r(base);
        const auto t = r.active(base);
        const auto code = r.bench.hold(base+delay, base+delay-1, t, 2);
        assert(code == (delay == 249 ? Code::Ok : Code::Expired));
        r.bench.opportunity(base+delay, r.in);
        assert(r.out.writes.size() == (delay == 249 ? 2u : 1u));
    }
    Rig r(base);
    const auto t = r.active(base);
    uint32_t seq = 1;
    for (Ms dt = 100; dt < 5000; dt += 100)
        assert(r.bench.hold(base+dt, base+dt, t, ++seq) == Code::Ok);
    assert(r.bench.hold(base+4999, base+4998, t, ++seq) == Code::Ok);
    r.bench.opportunity(base+4999, r.in);
    assert(r.out.writes.size() == 2);
    assert(r.bench.hold(base+5000, base+4999, t, ++seq) == Code::Expired);
    r.bench.opportunity(base+5100, r.in);
    assert(r.out.writes.size() == 2 && r.out.stops == 1);
    assert(r.bench.prepare(base+5101, Preset::Right).code == Code::NotHealthy);
    r.in.hold = false;
    r.c.observe(base+5102, r.in);
    assert(r.prepare(base+5103) != t);
}

static void revocations() {
    for (unsigned fault = 0; fault < 10; ++fault) {
        Rig r;
        const auto t = r.active(0);
        switch (fault) {
        case 0: r.in.nc = {false, 1}; break; // brief NC opening between admission and writer
        case 1: r.in.healthy = false; break;
        case 2: r.in.isolated = false; break;
        case 3: r.in.cutoff = false; break;
        case 4: r.in.operator_present = false; break;
        case 5: r.c.fault(); break;
        case 6: r.out.accept = false; break;
        case 7:
            for (unsigned i = 0; i < 4; ++i) line(r.c, 10, "1 pwm status\n");
            assert(r.c.pending() == 4);
            r.tx.available = false;
            line(r.c, 20, "STOP\n");
            assert(r.bench.stopped() && !r.c.pending());
            break;
        case 8:
            assert(r.bench.hold(20, 20, t, 1) == Code::BadSeq);
            break;
        case 9:
            assert(r.bench.hold(20, 20, Token{}, 2) == Code::BadToken);
            break;
        }
        r.bench.opportunity(20, r.in);
        assert(r.out.writes.size() == 1 && r.out.stops == 1 && r.bench.phase() == Phase::Idle);
        assert(r.out.attempts == (fault == 6 ? 2u : 1u));
        if (fault == 0) assert(r.bench.nc().seen && !r.bench.nc().open && !r.bench.nc().stable);
        r.in = {{false, r.in.nc.generation}, true, true, true, true, true};
        r.out.accept = true;
        r.bench.opportunity(100, r.in);
        assert(r.bench.hold(101, 101, t, 2) == Code::WrongState);
        assert(r.out.writes.size() == 1);
    }
    Rig r;
    const auto t = r.active(0);
    assert(r.bench.hold(1, 1, t, 3) == Code::BadSeq);
    assert(r.out.stops == 1);
    r.in.hold = false;
    r.c.observe(2, r.in);
    const auto second = r.prepare(3);
    assert(t != second);
    assert(r.bench.confirm(4, 4, t) == Code::BadToken);
    assert(r.bench.confirm(5, 5, second) == Code::WrongState);
    Rig bad;
    bad.active(0);
    command(bad.c, 249, "9 bench hold 00000000000000000000000000000000 2\n");
    bad.tx.has("BAD_ARG");
    bad.bench.opportunity(250, bad.in);
    assert(bad.out.writes.size() == 1 && bad.out.stops == 1 && bad.bench.last() == Reason::Expired);
}

static void more_refusals() {
    auto invalid = synthetic;
    invalid.approved = false;
    Rig absent(0, invalid);
    assert(absent.bench.prepare(0, Preset::Center).code == Code::NotQualified);
    invalid = synthetic; invalid.bench_lo = invalid.normal_lo;
    assert(!invalid.valid());
    invalid = synthetic; invalid.preset[0] = invalid.preset[1];
    assert(!invalid.valid());
    invalid = synthetic; invalid.preset[0] = 1499; invalid.preset[1] = 1599; invalid.preset[2] = 1401;
    assert(invalid.valid());

    Rig entropy;
    const auto first = entropy.prepare(0);
    entropy.bench.cancel(); entropy.c.observe(1, entropy.in); entropy.rng.n = 0;
    assert(entropy.bench.prepare(1, Preset::Left).code == Code::IoError);
    assert(entropy.bench.confirm(2, 2, first) == Code::WrongState);
    Rig lost_reply;
    lost_reply.tx.accepts = false;
    command(lost_reply.c, 1, "1 bench prepare servo center\n");
    assert(lost_reply.bench.phase() == Phase::Idle && lost_reply.bench.last() == Reason::Cancel);

    Rig stale;
    const auto t = stale.prepare(0);
    assert(stale.bench.confirm(1, 1, t) == Code::Ok);
    assert(stale.bench.confirm(2, 2, t) == Code::WrongState); // does not move deadline
    stale.in.hold = true;
    stale.c.observe(249, stale.in);
    assert(stale.bench.hold(250, 0, t, 1) == Code::Expired); // RX before confirmation
    assert(stale.out.writes.empty());
    Rig before_press;
    const auto tp = before_press.prepare(0);
    assert(before_press.bench.confirm(1, 1, tp) == Code::Ok);
    before_press.in.hold = true;
    before_press.c.observe(100, before_press.in);
    assert(before_press.bench.hold(101, 99, tp, 1) == Code::NotHealthy);
    before_press.bench.opportunity(101, before_press.in);
    assert(before_press.out.writes.empty());
    Rig gates;
    gates.in.cutoff = false;
    gates.c.observe(1, gates.in);
    assert(gates.bench.prepare(1, Preset::Left).code == Code::NotHealthy);
    Rig release;
    const auto tt = release.prepare(0);
    assert(release.bench.confirm(1, 1, tt) == Code::Ok);
    assert(release.bench.hold(2, 2, tt, 1) == Code::NotHealthy);
    release.in.hold = true;
    release.bench.opportunity(3, release.in);
    assert(release.out.writes.empty() && release.bench.phase() == Phase::Idle);

    NcMonitor nc;
    nc.observe(UINT32_MAX-10, {false, UINT32_MAX});
    nc.observe(18, {false, UINT32_MAX}); assert(!nc.stable);
    nc.observe(19, {false, UINT32_MAX}); assert(nc.stable);
    assert(nc.observe(20, {false, 0}) && !nc.stable && nc.seen);
}

int main() {
    original_oracle();
    passive_serial();
    strict_framing();
    positive_console();
    deadlines(100);
    deadlines(UINT32_MAX-100);
    revocations();
    more_refusals();
    puts("servo bench: OK");
}

#pragma once
#include "parser.hpp"
#include <cstdio>

namespace servo_bench {
inline constexpr char kBootId[] = "RC_D1_SERVO_BENCH_V1";
inline constexpr size_t kJsonCapacity = 416;
inline const char* text(Code c) {
    constexpr const char* names[] = {"OK", "BAD_SYNTAX", "BAD_LENGTH", "BAD_ARG", "UNKNOWN_CMD",
        "WRONG_STATE", "NOT_ISOLATED", "NOT_QUALIFIED", "NOT_HEALTHY", "BUSY", "BAD_TOKEN",
        "BAD_SEQ", "EXPIRED", "UNSUPPORTED", "IO_ERROR"};
    return names[static_cast<unsigned>(c)];
}
inline const char* text(Reason r) {
    constexpr const char* names[] = {"NONE", "NOT_QUALIFIED", "NC_OPEN", "NC_SETTLING", "NC_EVENT",
        "NOT_HEALTHY", "UART", "STOP", "CANCEL", "EXIT", "EXPIRED", "BAD_TOKEN", "BAD_SEQ",
        "ISOLATION", "CUTOFF", "OPERATOR", "RELEASE_REQUIRED", "WRITER", "ENTROPY"};
    return names[static_cast<unsigned>(r)];
}
inline const char* text(Phase p) {
    constexpr const char* names[] = {"IDLE", "PREPARED", "CONFIRMED", "ACTIVE"};
    return names[static_cast<unsigned>(p)];
}
inline const char* json_bool(bool b) { return b ? "true" : "false"; }
struct Info {
    unsigned reset_cause = 0;
    unsigned heap_bytes = 0, loop_gap_ms = 0, stack_bytes = 0;
    bool wifi_off = false;
};

template<class Authority, class Tx>
class Console {
public:
    Console(Authority& authority, Tx& tx) : authority_(authority), tx_(tx), epoch_(authority.epoch()) {}
    void boot() {
        char msg[104];
        const int n = std::snprintf(msg, sizeof msg,
            "{\"kind\":\"log\",\"event\":\"BOOT\",\"build\":\"%s\",\"mode\":\"PASSIVE\"}\n", kBootId);
        if (n <= 0 || static_cast<size_t>(n) >= sizeof msg || !tx_.try_send(msg, static_cast<size_t>(n))) ++drops_;
    }
    void observe(Ms now, Inputs inputs) {
        authority_.observe(now, inputs);
        maintain(now);
    }
    void fault() {
        ++uart_faults_;
        authority_.uart_fault();
        frame_.fault();
        sync();
    }
    void ingest(Ms now, Ms rx, uint8_t byte) {
        maintain(now);
        Request r;
        if (!frame_.ingest(now, rx, byte, r)) return;
        // Bypass both the normal queue and TX. A reply is only best-effort.
        if (r.verb == Verb::Stop || r.verb == Verb::Cancel) {
            if (r.verb == Verb::Stop) authority_.stop();
            else authority_.cancel();
            sync();
            reply(r.id, Code::Ok);
        } else if (r.verb == Verb::Invalid) {
            ++invalid_;
            reply(r.id, r.error);
        } else if (count_ == pending_.size()) {
            ++busy_;
            reply(r.id, Code::Busy);
        } else {
            pending_[(head_ + count_) % pending_.size()] = r;
            ++count_;
        }
    }
    void process(Ms now, Info info = {}) {
        maintain(now);
        if (!count_ || !tx_.ready()) return;
        const Request r = pending_[head_];
        pending_[head_] = {};
        head_ = (head_ + 1) % pending_.size();
        --count_;
        Code code = Code::Ok;
        switch (r.verb) {
        case Verb::Help:
            reply(r.id, code, "{\"commands\":\"help; version; status; health; pwm status; service enter isolated; service exit; bench prepare servo center|left|right; bench confirm <token>; bench hold <token> <seq>; bench cancel; STOP\"}");
            return;
        case Verb::Version: {
            char data[210];
            std::snprintf(data, sizeof data,
                "{\"build\":\"%s\",\"target\":\"d1_mini_pro\",\"profile\":\"servo_bench\",\"revision\":1,\"reset_cause\":%u,\"console_schema\":1,\"radio_protocol\":null}",
                kBootId, info.reset_cause);
            reply(r.id, code, data);
            return;
        }
        case Verb::Pwm:
        case Verb::Status: {
            const auto& nc = authority_.nc();
            char data[336];
            std::snprintf(data, sizeof data,
                "{\"mode\":\"%s\",\"phase\":\"%s\",\"qualified\":%s,\"bench_test_allowed\":%s,"
                "\"pwm_valid\":false,\"pwm_us\":null,\"cap_us\":null,\"run_allowed\":false,\"nc_open\":%s,"
                "\"nc_closed_stable\":%s,\"nc_open_seen\":%s,\"nc_generation\":%lu,\"blocker\":\"%s\",\"last_event\":\"%s\"}",
                authority_.servicing() ? "SERVICE_PASSIVE" : "PASSIVE", text(authority_.phase()),
                json_bool(authority_.qualified()), json_bool(authority_.phase() == Phase::Active),
                json_bool(nc.open), json_bool(nc.stable), json_bool(nc.seen), static_cast<unsigned long>(nc.generation),
                text(authority_.blocker()), text(authority_.last()));
            reply(r.id, code, data);
            return;
        }
        case Verb::Health: {
            char data[296];
            std::snprintf(data, sizeof data,
                "{\"wifi_off\":%s,\"local_interlocks_ok\":%s,\"pending\":%u,\"uart_faults\":%lu,"
                "\"invalid\":%lu,\"busy\":%lu,\"tx_dropped\":%lu,\"purged\":%lu,\"heap_bytes\":%u,\"stack_bytes\":%u,\"loop_gap_ms\":%u}",
                json_bool(info.wifi_off), json_bool(authority_.safe()), static_cast<unsigned>(count_),
                static_cast<unsigned long>(uart_faults_), static_cast<unsigned long>(invalid_), static_cast<unsigned long>(busy_),
                static_cast<unsigned long>(drops_), static_cast<unsigned long>(purged_), info.heap_bytes, info.stack_bytes, info.loop_gap_ms);
            reply(r.id, code, data);
            return;
        }
        case Verb::Enter: code = authority_.enter(); break;
        case Verb::Exit: code = authority_.exit(); break;
        case Verb::Prepare: {
            const auto result = authority_.prepare(now, r.preset);
            if (result.code != Code::Ok) { code = result.code; break; }
            char data[] = "{\"token\":\"00000000000000000000000000000000\"}";
            constexpr char hex[] = "0123456789abcdef";
            for (size_t i = 0; i < result.token.size(); ++i) {
                data[10 + 2 * i] = hex[result.token[i] >> 4];
                data[11 + 2 * i] = hex[result.token[i] & 15];
            }
            if (!reply(r.id, code, data)) authority_.cancel();
            sync();
            return;
        }
        case Verb::Confirm: code = authority_.confirm(now, r.rx, r.token); break;
        case Verb::Hold: code = authority_.hold(now, r.rx, r.token, r.seq); break;
        case Verb::Unsupported: code = Code::Unsupported; break;
        default: code = Code::UnknownCmd; break;
        }
        sync();
        reply(r.id, code);
    }
    size_t pending() const { return count_; }
private:
    void sync() {
        if (epoch_ == authority_.epoch()) return;
        epoch_ = authority_.epoch();
        purged_ += static_cast<uint32_t>(count_);
        pending_.fill({});
        count_ = head_ = 0;
    }
    void maintain(Ms now) { frame_.expire(now); sync(); }
    bool reply(uint32_t id, Code code, const char* data = "null") {
        if (!tx_.ready()) { ++drops_; return false; }
        char id_text[11] = "null";
        if (id) std::snprintf(id_text, sizeof id_text, "%lu", static_cast<unsigned long>(id));
        char json[kJsonCapacity];
        const int n = std::snprintf(json, sizeof json,
            "{\"kind\":\"response\",\"req_id\":%s,\"status\":\"%s\",\"code\":\"%s\",\"data\":%s}\n",
            id_text, code == Code::Ok ? "OK" : code == Code::Busy ? "BUSY" : "ERR", text(code), data);
        if (n > 0 && static_cast<size_t>(n) < sizeof json && tx_.try_send(json, static_cast<size_t>(n))) return true;
        ++drops_;
        return false;
    }
    Authority& authority_;
    Tx& tx_;
    Framing frame_;
    uint32_t epoch_, invalid_ = 0, busy_ = 0, drops_ = 0, purged_ = 0, uart_faults_ = 0;
    std::array<Request, 4> pending_{};
    size_t head_ = 0, count_ = 0;
};
} // namespace servo_bench

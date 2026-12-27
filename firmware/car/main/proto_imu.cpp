#include "proto_imu.hpp"
#include "proto_imu_fifo.hpp"
#include "proto_imu_session.hpp"
#include "proto_vehicle.hpp"
#include "imu/idf_i2c.hpp"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

namespace rc::car {
namespace {
static_assert(configTICK_RATE_HZ==1000, "IMU polling requires 1 ms FreeRTOS ticks");
static_assert(CAR_IMU_ADDRESS==0x6a || CAR_IMU_ADDRESS==0x6b);
constexpr char tag[]="car_imu";
std::uint64_t clock_us() { return static_cast<std::uint64_t>(esp_timer_get_time()); }

// Only exchange data under the lock. No I/O, allocation, logs or sleeps.
portMUX_TYPE mux=portMUX_INITIALIZER_UNLOCKED;
struct Guard {
  Guard() { portENTER_CRITICAL(&mux); }
  ~Guard() { portEXIT_CRITICAL(&mux); }
};
struct Mailbox {
  SessionIdentity session{};
  std::optional<ImuCalRequest> action{};
  std::optional<ImuCalStatus> reply{};
  ImuFrame frame{};
  std::uint64_t generation{}, heartbeat_us{}, updated_us{}, raw_us{};
  bool enabled{}, authorized{}, entered{}, revoked{}, writing{};

  void revoke() {
    ++generation;
    authorized=false;
    revoked=entered;
    action.reset();
    reply.reset();
  }
  void expire(std::uint64_t now) {
    if(authorized && (now<heartbeat_us || now-heartbeat_us>=120000)) revoke();
  }
} box;

struct Input {
  std::uint64_t generation;
  std::optional<ImuCalRequest> action;
};

Input fetch() {
  Guard guard;
  box.expire(clock_us());
  const Input input{box.generation,box.action};
  box.action.reset();
  return input;
}

bool current(std::uint64_t generation) {
  Guard guard;
  box.expire(clock_us());
  return box.authorized && generation==box.generation;
}

void publish(const ImuSession& session, std::uint64_t generation) {
  const auto status=session.status();
  const auto frame=session.frame();
  const bool valid=status && valid_imu_status(*status);
  Guard guard;
  box.updated_us=clock_us();
  box.expire(box.updated_us);
  box.frame=frame;
  box.raw_us=session.last_raw_us();
  box.writing=session.writing();
  if(box.generation==generation && box.authorized)
    box.reply=valid ? status : std::nullopt;
}

class Acquisition {
  enum class Mode { Configure, Settle, Poll };
  Mode mode_{Mode::Configure};
  imu::IdfI2c bus_{true};
  TimedFifo fifo_{bus_};
  bool open_{};
  std::uint64_t due_us_{}, last_word_us_{};
  imu::Error previous_error_{imu::Error::None};
 public:
  void restart() {
    mode_=Mode::Configure;
    due_us_=0;
  }
  void poll(ImuSession& service) {
    const auto now=clock_us();
    if(now<due_us_) return;
    auto error=imu::Error::None;
    if(mode_==Mode::Configure) {
      if(!open_) {
        error=bus_.open(CAR_IMU_ADDRESS);
        open_=error==imu::Error::None;
      }
      if(open_) error=fifo_.configure();
      if(error==imu::Error::None) {
        mode_=Mode::Settle;
        due_us_=clock_us()+80000;
        return;
      }
    } else if(mode_==Mode::Settle) {
      error=fifo_.start();
      if(error==imu::Error::None) {
        mode_=Mode::Poll;
        last_word_us_=clock_us();
        return;
      }
    } else {
      imu::RawSample raw{};
      error=fifo_.next(clock_us,raw);
      if(error==imu::Error::None || error==imu::Error::Warmup) {
        last_word_us_=clock_us();
        if(error==imu::Error::None) {
          if(previous_error_!=imu::Error::None) ESP_LOGI(tag,"FIFO recovered");
          previous_error_=imu::Error::None;
          service.sample(raw,clock_us());
        }
        return;
      }
      if(error==imu::Error::Stale && now-last_word_us_<15000) return;
    }
    service.lost(error);
    if(error!=previous_error_) ESP_LOGW(tag,"FIFO fault %u",static_cast<unsigned>(error));
    previous_error_=error;
    mode_=Mode::Configure;
    due_us_=clock_us()+500000;
  }
};

void worker(void*) {
  // Both calibration windows are large. Keep them out of the task stack.
  static imu::Calibration engine;
  static imu::Pipeline pipeline;
  static CarBlobIo io;
  static CarCalibrationStore store(io);
  const auto context=imu_context(vehicle_identity(),RC_IMU_AXES);
  ImuSession session(store,context,pipeline,engine);
  if(!context.identity_attested) ESP_LOGW(tag,"Missing vehicle identity or verified mounting");
  if(io.open()) {
    store.load(vehicle_context(),context);
    if(!session.load()) ESP_LOGW(tag,"IMU record check unresolved");
  } else ESP_LOGE(tag,"NVS car_cal unavailable");
  Acquisition acquisition;
  std::uint64_t generation=0;
  while(true) {
    const auto input=fetch();
    if(generation!=input.generation) {
      session.withdraw();
      generation=input.generation;
    }
    const auto previous=session.status();
    const bool saving=previous && previous->phase==ImuPhase::Saving;
    if(!session.writing() && context.identity_attested) acquisition.poll(session);
    session.tick(clock_us());
    if(input.action && current(generation)) session.request(*input.action,clock_us());
    // Publish SAVING first. Before the first irreversible step check the
    // latest isolation decision again. A started journal always drains.
    if(session.writing() || (saving && current(generation))) {
      session.work(clock_us());
      acquisition.restart();
    }
    publish(session,generation);
    vTaskDelay(1);
  }
}
} // namespace

bool imu_start() {
  {
    Guard guard;
    if(box.enabled) return false;
    box.enabled=true;
  }
  if(xTaskCreatePinnedToCore(worker,"car_imu",10240,nullptr,7,nullptr,1)==pdPASS) return true;
  Guard guard;
  box.enabled=false;
  return false;
}

void imu_interlock(SessionIdentity session, bool isolated_and_healthy) {
  Guard guard;
  const auto now=clock_us();
  box.expire(now);
  if(session.valid!=box.session.valid || session.station_nonce!=box.session.station_nonce ||
     session.car_epoch!=box.session.car_epoch) {
    box.entered=false;
    box.revoke();
    box.session=session;
  }
  box.heartbeat_us=now;
  const bool safe=box.enabled && session.valid && session.station_nonce &&
                  session.car_epoch && isolated_and_healthy && !box.revoked;
  if(!safe && box.authorized) box.revoke();
  box.authorized=safe;
}

bool imu_request(const ImuCalRequest& r) {
  if(!valid_imu_request(r)) return false;
  Guard guard;
  box.expire(clock_us());
  if(!box.authorized || box.action || (box.writing && !box.entered)) return false;
  box.action=r;
  if(r.action==ImuAction::Begin) box.entered=true;
  return true;
}

bool imu_sampling() {
  Guard guard;
  const auto now=clock_us();
  return box.raw_us && now>=box.raw_us && now-box.raw_us<15000;
}

bool imu_busy() {
  Guard guard;
  return box.entered || box.writing;
}

std::optional<ImuCalStatus> imu_status() {
  Guard guard;
  const auto now=clock_us();
  box.expire(now);
  if(!box.authorized || now<box.updated_us || now-box.updated_us>=150000) return {};
  return box.reply;
}

bool imu_telemetry(Telemetry& t) {
  ImuFrame frame;
  {
    Guard guard;
    frame=box.frame;
  }
  return frame.fill(t,clock_us());
}
} // namespace rc::car

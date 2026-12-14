// Host test for the Shutter position model, with a simulated motor driver.

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../src/shutter/Shutter.h"

using namespace sc;

static int gFailures = 0;
#define CHECK(cond)                                            \
  do {                                                         \
    if (!(cond)) {                                             \
      printf("  FAIL %s:%d  %s\n", __FILE__, __LINE__, #cond); \
      ++gFailures;                                             \
    }                                                          \
  } while (0)

// Relay-like fake: a move starts after `latency` ms (dead time), a stop is immediate.
class FakeDriver : public MotorDriver {
 public:
  uint32_t latency = 0;
  int commands = 0;
  MotorCommand last = MotorCommand::Stop;

  bool begin() override { return true; }
  void command(MotorCommand cmd, uint32_t now) override {
    last = cmd;
    ++commands;
    effective_ = (cmd == MotorCommand::Stop ? now : now + latency) | 1u;
  }
  uint32_t effectiveAtMs() const override { return effective_; }
  Direction activeDirection() const override { return directionOf(last); }

 private:
  uint32_t effective_ = 1;
};

static ShutterConfig makeConfig() {
  ShutterConfig c;
  memset(&c, 0, sizeof(c));
  strcpy(c.name, "test");
  c.travelUpMs = 20000;    // 20 s up
  c.travelDownMs = 10000;  // 10 s down
  c.endOverrunMs = 2000;
  return c;
}

static void run(Shutter& s, uint32_t& now, uint32_t ms) {
  for (uint32_t end = now + ms; now < end; now += 10) s.loop(now);
}

static bool near(float a, float b, float tol = 1.0f) { return fabsf(a - b) <= tol; }

static void testOpenWithOverrun() {
  printf("Open from closed: relays on for travel_up + overrun, then off\n");
  ShutterConfig cfg = makeConfig();
  FakeDriver d;
  Shutter s;
  uint32_t now = 1000;
  s.begin(0, &cfg, &d, 0, now);
  s.command(ShutterAction::Open, 0, now);
  CHECK(d.last == MotorCommand::Up);
  CHECK(strcmp(s.stateName(), "opening") == 0);
  run(s, now, 10000);
  CHECK(near(s.position(), 50));  // half of 20 s
  run(s, now, 10500);
  CHECK(near(s.position(), 100, 0.01f));
  CHECK(d.last == MotorCommand::Up);  // still in the overrun
  run(s, now, 2000);
  CHECK(d.last == MotorCommand::Stop);
  CHECK(s.idle());
  CHECK(strcmp(s.stateName(), "open") == 0);
}

static void testSetPositionDown() {
  printf("Set position 30 from open, using the down travel time\n");
  ShutterConfig cfg = makeConfig();
  FakeDriver d;
  Shutter s;
  uint32_t now = 1000;
  s.begin(0, &cfg, &d, 100, now);
  s.command(ShutterAction::SetPosition, 30, now);
  CHECK(d.last == MotorCommand::Down);
  run(s, now, 6900);  // 70 % of 10 s = 7 s
  CHECK(d.last == MotorCommand::Down);
  run(s, now, 200);
  CHECK(d.last == MotorCommand::Stop);
  CHECK(near(s.position(), 30));
  CHECK(strcmp(s.stateName(), "stopped") == 0);
}

static void testLatencyCompensation() {
  printf("Relay dead time: the position waits for the motor to start\n");
  ShutterConfig cfg = makeConfig();
  FakeDriver d;
  d.latency = 500;
  Shutter s;
  uint32_t now = 1000;
  s.begin(0, &cfg, &d, 0, now);
  s.command(ShutterAction::SetPosition, 50, now);
  run(s, now, 400);
  CHECK(near(s.position(), 0, 0.01f));  // motor not running yet
  run(s, now, 10000);  // up travel is 20 s: 50 % = 10 s, counted from 0.5 s after the command
  CHECK(d.last == MotorCommand::Up);
  run(s, now, 200);
  CHECK(d.last == MotorCommand::Stop);
  run(s, now, 1000);
  CHECK(near(s.position(), 50));
}

static void testReverseThenStop() {
  printf("Reverse while moving, then stop\n");
  ShutterConfig cfg = makeConfig();
  FakeDriver d;
  Shutter s;
  uint32_t now = 1000;
  s.begin(0, &cfg, &d, 50, now);
  s.command(ShutterAction::Open, 0, now);
  run(s, now, 2000);  // +10 %
  CHECK(near(s.position(), 60));
  s.command(ShutterAction::Close, 0, now);
  CHECK(d.last == MotorCommand::Down);
  run(s, now, 1000);  // -10 %
  CHECK(near(s.position(), 50));
  s.command(ShutterAction::Stop, 0, now);
  CHECK(d.last == MotorCommand::Stop);
  run(s, now, 3000);
  CHECK(s.idle());
  CHECK(near(s.position(), 50));
  CHECK(strcmp(s.stateName(), "stopped") == 0);
}

static void testNoRelayAtEnds() {
  printf("Fully open / fully closed and still: Open / Close do not switch the relays\n");
  ShutterConfig cfg = makeConfig();
  FakeDriver d;
  Shutter s;
  uint32_t now = 1000;

  s.begin(0, &cfg, &d, 100, now);
  CHECK(!s.command(ShutterAction::Open, 0, now));
  CHECK(!s.command(ShutterAction::SetPosition, 100, now));
  CHECK(!s.command(ShutterAction::SetPosition, 99.8f, now));
  CHECK(d.commands == 0);
  CHECK(strcmp(s.stateName(), "open") == 0);
  CHECK(s.command(ShutterAction::Close, 0, now));  // the other way still works
  CHECK(d.commands == 1 && d.last == MotorCommand::Down);
  run(s, now, 13000);  // 10 s down + 2 s overrun
  CHECK(s.idle() && strcmp(s.stateName(), "closed") == 0);

  const int before = d.commands;
  CHECK(!s.command(ShutterAction::Close, 0, now));
  CHECK(!s.command(ShutterAction::SetPosition, 0, now));
  CHECK(d.commands == before);
  CHECK(s.command(ShutterAction::Open, 0, now));
  CHECK(d.last == MotorCommand::Up);
}

static void testEndCommandWhileMoving() {
  printf("At an end but moving away: the command to go back is still sent\n");
  ShutterConfig cfg = makeConfig();
  FakeDriver d;
  Shutter s;
  uint32_t now = 1000;
  s.begin(0, &cfg, &d, 100, now);
  s.command(ShutterAction::Close, 0, now);  // position still ~100 at this instant
  CHECK(s.command(ShutterAction::Open, 0, now));
  CHECK(d.last == MotorCommand::Up);
}

static void testElapsed() {
  printf("Elapsed time never wraps when a timestamp is newer than 'now'\n");
  CHECK(elapsedMs(1000, 400) == 600);
  CHECK(elapsedMs(51930, 51931) == 0);  // the relay cut-off bug of 1.2.0
  CHECK(elapsedMs(5, 0xFFFFFFF0u) == 21);  // across the millis() wrap
}

int main() {
  testElapsed();
  testOpenWithOverrun();
  testSetPositionDown();
  testLatencyCompensation();
  testReverseThenStop();
  testNoRelayAtEnds();
  testEndCommandWhileMoving();
  if (gFailures) {
    printf("\n%d check(s) FAILED\n", gFailures);
    return 1;
  }
  printf("\nAll tests passed\n");
  return 0;
}

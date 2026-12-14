#pragma once
// Line-based commands on the USB serial port (115200 baud). Type "help".
// Everything that can be set in Home Assistant can be set here too, which helps
// when the controller is not on the network yet.

#include <Arduino.h>

#include "../config/Config.h"

namespace sc {

class ConfigStore;
class ShutterController;
class RfReceiver;
class WifiService;
class MqttService;
class DeviceIdentity;
class ClientRegistry;

class SerialConsole {
 public:
  struct Context {
    AppConfig* cfg;
    ConfigStore* store;
    ShutterController* shutters;
    RfReceiver* rx;
    WifiService* wifi;
    MqttService* mqtt;
    DeviceIdentity* identity;
    ClientRegistry* clients;
  };

  void begin(Stream& io, const Context& ctx);
  void loop();

 private:
  void execute(char* line);
  void help();
  void status();
  void rf();
  void pins();
  void printConfig();
  void pairing();
  void provision(const char* arg);
  void clients(const char* arg);
  void applyPatch(const char* json);
  bool parseShutter(const char* arg, uint8_t& index);

  Stream* io_ = nullptr;
  Context ctx_{};
  char line_[512] = {};
  size_t len_ = 0;
  bool overflow_ = false;
};

}  // namespace sc

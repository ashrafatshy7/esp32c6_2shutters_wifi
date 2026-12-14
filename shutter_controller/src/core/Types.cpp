#include "Types.h"

#include <strings.h>

namespace sc {

const char* toString(CommandSource s) {
  switch (s) {
    case CommandSource::Mqtt: return "mqtt";
    case CommandSource::Web: return "web";
    case CommandSource::Button: return "button";
    case CommandSource::Remote: return "remote";
    case CommandSource::Serial: return "serial";
    case CommandSource::App: return "app";
    case CommandSource::Internal: break;
  }
  return "internal";
}

const char* toString(ShutterAction a) {
  switch (a) {
    case ShutterAction::Open: return "open";
    case ShutterAction::Close: return "close";
    case ShutterAction::Stop: return "stop";
    case ShutterAction::SetPosition: return "set_position";
  }
  return "?";
}

const char* toString(MotorCommand c) {
  switch (c) {
    case MotorCommand::Up: return "up";
    case MotorCommand::Down: return "down";
    case MotorCommand::Stop: return "stop";
  }
  return "?";
}

bool parseAction(const char* s, ShutterAction& out) {
  if (!s) return false;
  if (!strcasecmp(s, "open") || !strcasecmp(s, "up")) { out = ShutterAction::Open; return true; }
  if (!strcasecmp(s, "close") || !strcasecmp(s, "down")) { out = ShutterAction::Close; return true; }
  if (!strcasecmp(s, "stop")) { out = ShutterAction::Stop; return true; }
  return false;
}

bool parseMotorCommand(const char* s, MotorCommand& out) {
  if (!s) return false;
  if (!strcasecmp(s, "up")) { out = MotorCommand::Up; return true; }
  if (!strcasecmp(s, "down")) { out = MotorCommand::Down; return true; }
  if (!strcasecmp(s, "stop")) { out = MotorCommand::Stop; return true; }
  return false;
}

}  // namespace sc

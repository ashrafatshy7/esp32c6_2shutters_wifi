#include "ClientRegistry.h"

#include <Preferences.h>
#include <string.h>
#include <strings.h>

#include "../core/Log.h"

namespace sc {
namespace {
constexpr const char* kTag = "clients";
constexpr const char* kNamespace = "sc_clients";
constexpr const char* kKey = "list";
constexpr uint8_t kFormat = 1;

struct Blob {
  uint8_t format;
  uint8_t count;
  uint32_t nextOrder;
  ClientRegistry::Client clients[ClientRegistry::kMaxClients];
};
}  // namespace

bool ClientRegistry::load() {
  count_ = 0;
  nextOrder_ = 1;
  Preferences prefs;
  if (!prefs.begin(kNamespace, true)) return true;  // nothing stored yet
  Blob blob;
  const size_t len = prefs.getBytesLength(kKey);
  bool ok = true;
  if (len == sizeof(blob)) {
    prefs.getBytes(kKey, &blob, sizeof(blob));
    if (blob.format == kFormat && blob.count <= kMaxClients) {
      memcpy(clients_, blob.clients, sizeof(clients_));
      count_ = blob.count;
      nextOrder_ = blob.nextOrder;
      for (uint8_t i = 0; i < count_; ++i) {  // never trust stored strings to be terminated
        clients_[i].id[kIdLen] = '\0';
        clients_[i].name[kNameLen] = '\0';
      }
    } else {
      ok = false;
    }
  } else if (len != 0) {
    ok = false;
  }
  prefs.end();
  memset(&blob, 0, sizeof(blob));
  if (!ok) SC_LOGW(kTag, "Stored app list is unreadable: the apps must pair again");
  return ok;
}

bool ClientRegistry::save() {
  Blob blob;
  memset(&blob, 0, sizeof(blob));
  blob.format = kFormat;
  blob.count = count_;
  blob.nextOrder = nextOrder_;
  memcpy(blob.clients, clients_, sizeof(clients_));
  Preferences prefs;
  bool ok = prefs.begin(kNamespace, false);
  if (ok) {
    ok = prefs.putBytes(kKey, &blob, sizeof(blob)) == sizeof(blob);
    prefs.end();
  }
  memset(&blob, 0, sizeof(blob));
  if (!ok) SC_LOGE(kTag, "Saving the app list failed");
  return ok;
}

const ClientRegistry::Client* ClientRegistry::find(const char* id) const {
  if (!id) return nullptr;
  for (uint8_t i = 0; i < count_; ++i)
    if (!strcasecmp(clients_[i].id, id)) return &clients_[i];
  return nullptr;
}

bool ClientRegistry::put(const char* id, const char* name, const uint8_t key[32]) {
  if (!id || strlen(id) > kIdLen) return false;
  Client* slot = const_cast<Client*>(find(id));
  if (!slot) {
    if (count_ < kMaxClients) {
      slot = &clients_[count_++];
    } else {
      uint8_t oldest = 0;
      for (uint8_t i = 1; i < count_; ++i)
        if (clients_[i].order < clients_[oldest].order) oldest = i;
      slot = &clients_[oldest];
      SC_LOGW(kTag, "App list full: \"%s\" was removed", slot->name);
    }
  }
  memset(slot, 0, sizeof(*slot));
  strncpy(slot->id, id, kIdLen);
  strncpy(slot->name, name ? name : "", kNameLen);
  memcpy(slot->key, key, 32);
  slot->order = nextOrder_++;
  return save();
}

bool ClientRegistry::remove(const char* id) {
  for (uint8_t i = 0; i < count_; ++i) {
    if (strcasecmp(clients_[i].id, id) != 0) continue;
    for (uint8_t k = i; k + 1 < count_; ++k) clients_[k] = clients_[k + 1];
    --count_;
    memset(&clients_[count_], 0, sizeof(Client));
    return save();
  }
  return false;
}

void ClientRegistry::clear() {
  memset(clients_, 0, sizeof(clients_));
  count_ = 0;
  Preferences prefs;
  if (prefs.begin(kNamespace, false)) {
    prefs.clear();
    prefs.end();
  }
}

}  // namespace sc

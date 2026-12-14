#pragma once
// The apps (phones / tablets) that claimed this device, with the key each one
// authenticates with. Stored in NVS (namespace "sc_clients"), separate from the
// settings. A Wi-Fi reset (STOP gesture) keeps them; a factory reset erases them.
// Only used from the main loop.

#include <stddef.h>
#include <stdint.h>

namespace sc {

class ClientRegistry {
 public:
  static constexpr uint8_t kMaxClients = 8;
  static constexpr size_t kIdLen = 32;    // hex characters (16..32)
  static constexpr size_t kNameLen = 40;  // bytes of UTF-8

  struct Client {
    char id[kIdLen + 1];
    char name[kNameLen + 1];
    uint8_t key[32];
    uint32_t order;  // larger = claimed later
  };

  bool load();
  // Adds or replaces (same id). When full, the oldest entry is dropped.
  bool put(const char* id, const char* name, const uint8_t key[32]);
  bool remove(const char* id);
  void clear();

  const Client* find(const char* id) const;
  uint8_t count() const { return count_; }
  const Client& at(uint8_t i) const { return clients_[i]; }

 private:
  bool save();

  Client clients_[kMaxClients] = {};
  uint8_t count_ = 0;
  uint32_t nextOrder_ = 1;
};

}  // namespace sc

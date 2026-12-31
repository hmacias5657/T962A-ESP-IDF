#pragma once
// Simulated flash storage. Writes can be made to fail, as when the flash is full or the power is
// cut. Like the real one, it stores each value at once and limits keys to 15 characters.

#include "esp_err.h"
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

#define ESP_ERR_NVS_NOT_FOUND 0x1102
#define ESP_ERR_NVS_NOT_ENOUGH_SPACE 0x1105
#define ESP_ERR_NVS_KEY_TOO_LONG 0x1109
#define ESP_ERR_NVS_INVALID_LENGTH 0x110c

typedef uint32_t nvs_handle_t;
enum nvs_open_mode_t { NVS_READONLY, NVS_READWRITE };

typedef std::map<std::string, std::vector<uint8_t>> StubNvsSpace;
inline std::map<std::string, StubNvsSpace> g_stubNvs;
inline int g_stubNvsWritesLeft = -1;  // later writes and deletions fail; -1 for no limit
inline std::vector<std::string> g_stubNvsOpen;

static inline esp_err_t nvs_open(const char* space, nvs_open_mode_t mode, nvs_handle_t* handle) {
    if (mode == NVS_READONLY && !g_stubNvs.count(space))
        return ESP_ERR_NVS_NOT_FOUND;
    g_stubNvs[space];
    g_stubNvsOpen.push_back(space);
    *handle = (nvs_handle_t)g_stubNvsOpen.size() - 1;
    return ESP_OK;
}
static inline void nvs_close(nvs_handle_t) {}
static inline esp_err_t nvs_commit(nvs_handle_t) { return ESP_OK; }

static inline bool stubNvsWrite() {
    if (g_stubNvsWritesLeft == 0)
        return false;
    if (g_stubNvsWritesLeft > 0)
        g_stubNvsWritesLeft--;
    return true;
}
static inline esp_err_t nvs_set_blob(nvs_handle_t h, const char* key, const void* data,
                                     size_t length) {
    if (strlen(key) > 15)
        return ESP_ERR_NVS_KEY_TOO_LONG;
    if (!stubNvsWrite())
        return ESP_ERR_NVS_NOT_ENOUGH_SPACE;
    const uint8_t* bytes = (const uint8_t*)data;
    g_stubNvs[g_stubNvsOpen[h]][key].assign(bytes, bytes + length);
    return ESP_OK;
}
static inline esp_err_t nvs_get_blob(nvs_handle_t h, const char* key, void* data, size_t* length) {
    const StubNvsSpace& space = g_stubNvs[g_stubNvsOpen[h]];
    const auto found = space.find(key);
    if (found == space.end())
        return ESP_ERR_NVS_NOT_FOUND;
    if (found->second.size() > *length)
        return ESP_ERR_NVS_INVALID_LENGTH;
    *length = found->second.size();
    memcpy(data, found->second.data(), *length);
    return ESP_OK;
}
static inline esp_err_t nvs_erase_key(nvs_handle_t h, const char* key) {
    StubNvsSpace& space = g_stubNvs[g_stubNvsOpen[h]];
    if (!space.count(key))
        return ESP_ERR_NVS_NOT_FOUND;
    if (!stubNvsWrite())
        return ESP_FAIL;
    space.erase(key);
    return ESP_OK;
}
static inline esp_err_t nvs_set_i32(nvs_handle_t h, const char* key, int32_t value) {
    return nvs_set_blob(h, key, &value, sizeof(value));
}
static inline esp_err_t nvs_get_i32(nvs_handle_t h, const char* key, int32_t* value) {
    size_t length = sizeof(*value);
    return nvs_get_blob(h, key, value, &length);
}
static inline esp_err_t nvs_set_u8(nvs_handle_t h, const char* key, uint8_t value) {
    return nvs_set_blob(h, key, &value, sizeof(value));
}
static inline esp_err_t nvs_get_u8(nvs_handle_t h, const char* key, uint8_t* value) {
    size_t length = sizeof(*value);
    return nvs_get_blob(h, key, value, &length);
}
static inline esp_err_t nvs_set_str(nvs_handle_t h, const char* key, const char* value) {
    return nvs_set_blob(h, key, value, strlen(value) + 1);
}
static inline esp_err_t nvs_get_str(nvs_handle_t h, const char* key, char* value, size_t* length) {
    return nvs_get_blob(h, key, value, length);
}

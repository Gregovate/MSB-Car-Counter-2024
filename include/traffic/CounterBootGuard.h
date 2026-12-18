#pragma once
#include <esp_ota_ops.h>
#include <esp_image_format.h>
#include <nvs.h>
#include <cstring>
#include <cstdio>

namespace counterBoot {
// This release upgrades an existing two-slot installation. Learn the board
// role from the intact previous application, never from the incoming image,
// the network address or the removable card. Unknown boards stop before I/O.
enum Role : uint8_t { Unknown=0, Car=1, Gate=2 };

inline Role previousRole(const esp_partition_t* app) {
    if (!app) return Unknown;
    esp_image_metadata_t meta{};
    const esp_partition_pos_t pos{app->address,app->size};
    if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT,&pos,&meta)!=ESP_OK ||
        !meta.image_len || meta.image_len>app->size) return Unknown;

    // Construct the two search keys at runtime so the guard does not put
    // both complete MQTT status topics into every application binary.
    char keys[2][48]{};
    for (unsigned i=0;i<2;++i)
        snprintf(keys[i],sizeof(keys[i]),"msb/traffic/%sCounter/System/status",i?"Gate":"Car");
    uint8_t buf[1024+48]{};
    size_t carry=0;
    bool found[2]{};
    for (size_t offset=0;offset<meta.image_len;) {
        const size_t left=meta.image_len-offset;
        const size_t n=left>1024 ? 1024:left;
        if (esp_partition_read(app,offset,buf+carry,n)!=ESP_OK) return Unknown;
        for (unsigned i=0;i<2;++i) {
            const size_t len=strlen(keys[i])+1;
            for (size_t j=0;!found[i] && j+len<=carry+n;++j)
                if (buf[j]=='m' && !memcmp(buf+j,keys[i],len)) found[i]=true;
        }
        // Preserve a topic crossing a flash read boundary.
        const size_t total=carry+n;
        carry=total>48 ? 48:total;
        memmove(buf,buf+total-carry,carry);
        offset+=n;
    }
    return found[0]==found[1] ? Unknown : (found[0]?Car:Gate);
}

inline bool allow(Role incoming) {
    nvs_handle_t handle;
    if (nvs_open("msb-board",NVS_READWRITE,&handle)!=ESP_OK) return false;
    uint8_t saved=Unknown;
    const auto result=nvs_get_u8(handle,"role",&saved);
    const bool first=result==ESP_ERR_NVS_NOT_FOUND;
    if (!first && (result!=ESP_OK || (saved!=Car && saved!=Gate))) {
        nvs_close(handle);return false;
    }
    if (!first && saved==incoming) {nvs_close(handle);return true;}
    const auto* prior=esp_ota_get_next_update_partition(nullptr);
    const Role known=previousRole(prior);
    bool ok=known!=Unknown && (first || saved==known);
    if (ok && first) {
        ok=nvs_set_u8(handle,"role",known)==ESP_OK && nvs_commit(handle)==ESP_OK &&
           nvs_get_u8(handle,"role",&saved)==ESP_OK && saved==known;
    }
    nvs_close(handle);
    if (!ok) return false;
    if (incoming==known) return true;
    // A wrong-role upload can only return to a validated matching slot.
    if (esp_ota_set_boot_partition(prior)==ESP_OK) esp_restart();
    return false;
}
}

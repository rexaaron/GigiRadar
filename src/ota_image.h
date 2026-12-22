#pragma once
#include "ota_public.h"
#include "version.h"
#include <esp_ota_ops.h>
#include <mbedtls/pk.h>
#include <mbedtls/sha256.h>

// All transports use the same signed envelope. No partition is opened until
// the target, version, byte count and expected digest have been authenticated.
namespace updates {
struct Header {
    char target[16];
    uint32_t build, size;
    uint8_t digest[32], signature[72];
};
static_assert(sizeof(Header)==128 && offsetof(Header,signature)==56,"OTA layout");
bool authentic(const Header &h){
    if(memcmp(h.target,"GigiRadar-S3-v1",16)||!h.build||h.signature[0]!=0x30)return false;
    size_t n=h.signature[1]+2;
    if(n>sizeof h.signature)return false;
    for(size_t i=n;i<sizeof h.signature;++i)if(h.signature[i])return false;
    mbedtls_pk_context key;
    mbedtls_pk_init(&key);
    uint8_t digest[32];
    bool good=mbedtls_pk_parse_public_key(&key,otaPublicKey,sizeof otaPublicKey)==0
        && mbedtls_sha256_ret(reinterpret_cast<const uint8_t*>(&h),offsetof(Header,signature),digest,0)==0
        && mbedtls_pk_verify(&key,MBEDTLS_MD_SHA256,digest,sizeof digest,h.signature,n)==0;
    mbedtls_pk_free(&key);
    return good;
}

// A partially written slot is never selected. esp_ota_end consumes the handle
// even when validation fails, so disarm cleanup before calling it.
struct Writer {
    esp_ota_handle_t handle=0;
    bool open=false;
    mbedtls_sha256_context sha;
    Writer(){mbedtls_sha256_init(&sha);}
    ~Writer(){if(open)esp_ota_abort(handle);mbedtls_sha256_free(&sha);}
    bool start(const esp_partition_t *slot){
        if(mbedtls_sha256_starts_ret(&sha,0))return false;
        open=esp_ota_begin(slot,OTA_WITH_SEQUENTIAL_WRITES,&handle)==ESP_OK;
        return open;
    }
    bool write(const uint8_t *data,size_t len){
        return !mbedtls_sha256_update_ret(&sha,data,len)&&esp_ota_write(handle,data,len)==ESP_OK;
    }
    bool finish(const Header &h){
        uint8_t digest[32];
        if(mbedtls_sha256_finish_ret(&sha,digest)||memcmp(digest,h.digest,sizeof digest))return false;
        open=false;
        return esp_ota_end(handle)==ESP_OK;
    }
};
}

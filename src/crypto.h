// crypto.h - Red Life save encryption (AES-128-CBC, PBKDF2-SHA1 100 rounds, salt = IV, IV = first 16 bytes), via Windows CNG.
#pragma once
#include <windows.h>
#include <bcrypt.h>
#include <string>
#include <vector>
#define BOK(s) ((s) >= 0)
#include "secret.h"

static bool DeriveKey(const BYTE* iv, BYTE* key16) {
    BCRYPT_ALG_HANDLE h = nullptr; if (!BOK(BCryptOpenAlgorithmProvider(&h, BCRYPT_SHA1_ALGORITHM, nullptr, BCRYPT_ALG_HANDLE_HMAC_FLAG))) return false;
    bool ok = BOK(BCryptDeriveKeyPBKDF2(h, (PUCHAR)kSavePassword, (ULONG)strlen(kSavePassword), (PUCHAR)iv, 16, 100, key16, 16, 0));
    BCryptCloseAlgorithmProvider(h, 0); return ok;
}
static bool AesCbc(bool enc, const BYTE* iv, const BYTE* in, size_t n, std::vector<BYTE>& out) {
    BYTE key[16]; if (!DeriveKey(iv, key)) return false;
    BCRYPT_ALG_HANDLE a = nullptr; BCRYPT_KEY_HANDLE k = nullptr; bool ok = false;
    if (BOK(BCryptOpenAlgorithmProvider(&a, BCRYPT_AES_ALGORITHM, nullptr, 0)) &&
        BOK(BCryptSetProperty(a, BCRYPT_CHAINING_MODE, (PUCHAR)BCRYPT_CHAIN_MODE_CBC, sizeof(BCRYPT_CHAIN_MODE_CBC), 0)) &&
        BOK(BCryptGenerateSymmetricKey(a, &k, nullptr, 0, key, 16, 0))) {
        BYTE ivc[16]; memcpy(ivc, iv, 16); ULONG need = 0;
        NTSTATUS s = enc ? BCryptEncrypt(k, (PUCHAR)in, (ULONG)n, nullptr, ivc, 16, nullptr, 0, &need, BCRYPT_BLOCK_PADDING)
                         : BCryptDecrypt(k, (PUCHAR)in, (ULONG)n, nullptr, ivc, 16, nullptr, 0, &need, BCRYPT_BLOCK_PADDING);
        if (BOK(s)) { out.resize(need); memcpy(ivc, iv, 16); ULONG got = 0;
            s = enc ? BCryptEncrypt(k, (PUCHAR)in, (ULONG)n, nullptr, ivc, 16, out.data(), need, &got, BCRYPT_BLOCK_PADDING)
                    : BCryptDecrypt(k, (PUCHAR)in, (ULONG)n, nullptr, ivc, 16, out.data(), need, &got, BCRYPT_BLOCK_PADDING);
            if (BOK(s)) { out.resize(got); ok = true; } }
    }
    if (k) BCryptDestroyKey(k); if (a) BCryptCloseAlgorithmProvider(a, 0); return ok;
}
static bool SaveDecrypt(const std::vector<BYTE>& file, std::string& plain) {
    if (file.size() < 32 || ((file.size() - 16) % 16) != 0) return false;
    std::vector<BYTE> out; if (!AesCbc(false, file.data(), file.data() + 16, file.size() - 16, out)) return false;
    plain.assign((const char*)out.data(), out.size()); return true;
}
static bool SaveEncrypt(const std::string& plain, std::vector<BYTE>& file) {
    BYTE iv[16]; if (!BOK(BCryptGenRandom(nullptr, iv, 16, BCRYPT_USE_SYSTEM_PREFERRED_RNG))) return false;
    std::vector<BYTE> out; if (!AesCbc(true, iv, (const BYTE*)plain.data(), plain.size(), out)) return false;
    file.assign(iv, iv + 16); file.insert(file.end(), out.begin(), out.end()); return true;
}

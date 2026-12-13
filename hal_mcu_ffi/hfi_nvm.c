// hfi_nvm.c
// Pascal module `hal_nvm`: the key/value store of the HAL. Names and keys are strings (`var s: char; n: integer`).
#include "hfi.h"

#if HFI_WITH_NVM

// function hal_nvm_init: integer
HFI_FN(hal_nvm_init) {
    hfi_ret(thread, hal_nvm_init());
}

// function hal_nvm_erase(var ns: char; ns_n: integer; var key: char; key_n: integer): integer
HFI_FN(hal_nvm_erase) {
    HFI_I(key_n);
    HFI_I(key_a);
    HFI_I(ns_n);
    HFI_I(ns_a);
    char ns[HFI_STR_MAX], key[HFI_STR_MAX];
    HFI_TRY(hfi_get_string(ns_a, ns_n, ns, sizeof ns));
    HFI_TRY(hfi_get_string(key_a, key_n, key, sizeof key));
    hfi_ret(thread, hal_nvm_erase(ns, key));
}

// function hal_nvm_erase_all(var ns: char; ns_n: integer): integer
HFI_FN(hal_nvm_erase_all) {
    HFI_I(ns_n);
    HFI_I(ns_a);
    char ns[HFI_STR_MAX];
    HFI_TRY(hfi_get_string(ns_a, ns_n, ns, sizeof ns));
    hfi_ret(thread, hal_nvm_erase_all(ns));
}

// function hal_nvm_set_u32(var ns: char; ns_n: integer; var key: char; key_n, value: integer): integer
HFI_FN(hal_nvm_set_u32) {
    HFI_U(value);
    HFI_I(key_n);
    HFI_I(key_a);
    HFI_I(ns_n);
    HFI_I(ns_a);
    char ns[HFI_STR_MAX], key[HFI_STR_MAX];
    HFI_TRY(hfi_get_string(ns_a, ns_n, ns, sizeof ns));
    HFI_TRY(hfi_get_string(key_a, key_n, key, sizeof key));
    hfi_ret(thread, hal_nvm_set_u32(ns, key, value));
}

// function hal_nvm_get_u32(var ns: char; ns_n: integer; var key: char; key_n: integer; var value: integer): integer
HFI_FN(hal_nvm_get_u32) {
    HFI_I(value_addr);
    HFI_I(key_n);
    HFI_I(key_a);
    HFI_I(ns_n);
    HFI_I(ns_a);
    char ns[HFI_STR_MAX], key[HFI_STR_MAX];
    HFI_TRY(hfi_get_string(ns_a, ns_n, ns, sizeof ns));
    HFI_TRY(hfi_get_string(key_a, key_n, key, sizeof key));
    uint32_t value = 0;
    hal_status_t st = hal_nvm_get_u32(ns, key, &value);
    hfi_put_u32(value_addr, value);
    hfi_ret(thread, st);
}

// function hal_nvm_set_i32(var ns: char; ns_n: integer; var key: char; key_n, value: integer): integer
HFI_FN(hal_nvm_set_i32) {
    HFI_I(value);
    HFI_I(key_n);
    HFI_I(key_a);
    HFI_I(ns_n);
    HFI_I(ns_a);
    char ns[HFI_STR_MAX], key[HFI_STR_MAX];
    HFI_TRY(hfi_get_string(ns_a, ns_n, ns, sizeof ns));
    HFI_TRY(hfi_get_string(key_a, key_n, key, sizeof key));
    hfi_ret(thread, hal_nvm_set_i32(ns, key, value));
}

// function hal_nvm_get_i32(var ns: char; ns_n: integer; var key: char; key_n: integer; var value: integer): integer
HFI_FN(hal_nvm_get_i32) {
    HFI_I(value_addr);
    HFI_I(key_n);
    HFI_I(key_a);
    HFI_I(ns_n);
    HFI_I(ns_a);
    char ns[HFI_STR_MAX], key[HFI_STR_MAX];
    HFI_TRY(hfi_get_string(ns_a, ns_n, ns, sizeof ns));
    HFI_TRY(hfi_get_string(key_a, key_n, key, sizeof key));
    int32_t value = 0;
    hal_status_t st = hal_nvm_get_i32(ns, key, &value);
    pas_ext_put_int(value_addr, value);
    hfi_ret(thread, st);
}

// function hal_nvm_set_blob(var ns: char; ns_n: integer; var key: char; key_n: integer; var data: char; n: integer):
//                           integer
HFI_FN(hal_nvm_set_blob) {
    HFI_I(n);
    HFI_I(data_a);
    HFI_I(key_n);
    HFI_I(key_a);
    HFI_I(ns_n);
    HFI_I(ns_a);
    char ns[HFI_STR_MAX], key[HFI_STR_MAX];
    uint8_t data[HFI_BUF_MAX];
    HFI_TRY(hfi_get_string(ns_a, ns_n, ns, sizeof ns));
    HFI_TRY(hfi_get_string(key_a, key_n, key, sizeof key));
    HFI_TRY(hfi_get_bytes(data_a, n, data));
    hfi_ret(thread, hal_nvm_set_blob(ns, key, data, (size_t)n));
}

// function hal_nvm_get_blob(var ns: char; ns_n: integer; var key: char; key_n: integer; var data: char; var len:
//                           integer): integer
// `len` holds the capacity of `data` on entry and the size of the stored value on return.
HFI_FN(hal_nvm_get_blob) {
    HFI_I(len_addr);
    HFI_I(data_a);
    HFI_I(key_n);
    HFI_I(key_a);
    HFI_I(ns_n);
    HFI_I(ns_a);
    char ns[HFI_STR_MAX], key[HFI_STR_MAX];
    uint8_t data[HFI_BUF_MAX];
    HFI_TRY(hfi_get_string(ns_a, ns_n, ns, sizeof ns));
    HFI_TRY(hfi_get_string(key_a, key_n, key, sizeof key));
    int32_t cap = pas_ext_get_int(len_addr);
    if (cap < 0 || cap > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    size_t len = (size_t)cap;
    hal_status_t st = hal_nvm_get_blob(ns, key, data, &len);
    int32_t stored = len > (size_t)cap ? cap : (int32_t)len;
    HFI_TRY(hfi_put_bytes(data_a, st == HAL_OK ? stored : 0, data));
    hfi_put_u32(len_addr, (uint32_t)len);
    hfi_ret(thread, st);
}

// function hal_nvm_set_str(var ns: char; ns_n: integer; var key: char; key_n: integer; var s: char; n: integer):
//                          integer
HFI_FN(hal_nvm_set_str) {
    HFI_I(n);
    HFI_I(s_a);
    HFI_I(key_n);
    HFI_I(key_a);
    HFI_I(ns_n);
    HFI_I(ns_a);
    char ns[HFI_STR_MAX], key[HFI_STR_MAX], str[HFI_BUF_MAX + 1];
    HFI_TRY(hfi_get_string(ns_a, ns_n, ns, sizeof ns));
    HFI_TRY(hfi_get_string(key_a, key_n, key, sizeof key));
    HFI_TRY(hfi_get_string(s_a, n, str, sizeof str));
    hfi_ret(thread, hal_nvm_set_str(ns, key, str));
}

// function hal_nvm_get_str(var ns: char; ns_n: integer; var key: char; key_n: integer; var s: char; cap: integer; var
//                          n: integer): integer
HFI_FN(hal_nvm_get_str) {
    HFI_I(n_addr);
    HFI_I(cap);
    HFI_I(s_a);
    HFI_I(key_n);
    HFI_I(key_a);
    HFI_I(ns_n);
    HFI_I(ns_a);
    char ns[HFI_STR_MAX], key[HFI_STR_MAX], str[HFI_BUF_MAX + 1] = {0};
    HFI_TRY(hfi_get_string(ns_a, ns_n, ns, sizeof ns));
    HFI_TRY(hfi_get_string(key_a, key_n, key, sizeof key));
    if (cap < 1 || cap > HFI_BUF_MAX) {
        pas_trap(TRAP_RANGE);
        return;
    }
    hal_status_t st = hal_nvm_get_str(ns, key, str, (size_t)cap + 1);
    int32_t n = st == HAL_OK ? (int32_t)strlen(str) : 0;
    HFI_TRY(hfi_put_bytes(s_a, n, (const uint8_t *)str));
    pas_ext_put_int(n_addr, n);
    hfi_ret(thread, st);
}

// function hal_nvm_commit: integer
HFI_FN(hal_nvm_commit) {
    hfi_ret(thread, hal_nvm_commit());
}

static const pas_ext_entry_t k_entries[] = {
    HFI_E("hal_nvm", hal_nvm_init, "function hal_nvm_init: integer"),
    HFI_E("hal_nvm", hal_nvm_erase,
          "function hal_nvm_erase(var ns: char; ns_n: integer; var key: char; key_n: integer): integer"),
    HFI_E("hal_nvm", hal_nvm_erase_all, "function hal_nvm_erase_all(var ns: char; ns_n: integer): integer"),
    HFI_E("hal_nvm", hal_nvm_set_u32,
          "function hal_nvm_set_u32(var ns: char; ns_n: integer; var key: char; key_n, value: integer): integer"),
    HFI_E("hal_nvm", hal_nvm_get_u32,
          "function hal_nvm_get_u32(var ns: char; ns_n: integer; var key: char; key_n: integer; var value: integer): "
          "integer"),
    HFI_E("hal_nvm", hal_nvm_set_i32,
          "function hal_nvm_set_i32(var ns: char; ns_n: integer; var key: char; key_n, value: integer): integer"),
    HFI_E("hal_nvm", hal_nvm_get_i32,
          "function hal_nvm_get_i32(var ns: char; ns_n: integer; var key: char; key_n: integer; var value: integer): "
          "integer"),
    HFI_E("hal_nvm", hal_nvm_set_blob,
          "function hal_nvm_set_blob(var ns: char; ns_n: integer; var key: char; key_n: integer; var data: char; n: "
          "integer): integer"),
    HFI_E("hal_nvm", hal_nvm_get_blob,
          "function hal_nvm_get_blob(var ns: char; ns_n: integer; var key: char; key_n: integer; var data: char; var "
          "len: integer): integer"),
    HFI_E("hal_nvm", hal_nvm_set_str,
          "function hal_nvm_set_str(var ns: char; ns_n: integer; var key: char; key_n: integer; var s: char; n: "
          "integer): integer"),
    HFI_E("hal_nvm", hal_nvm_get_str,
          "function hal_nvm_get_str(var ns: char; ns_n: integer; var key: char; key_n: integer; var s: char; cap: "
          "integer; var n: integer): integer"),
    HFI_E("hal_nvm", hal_nvm_commit, "function hal_nvm_commit: integer"),
};

void hfi_register_nvm(void) {
    HFI_REGISTER(k_entries);
}

#endif

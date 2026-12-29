#define MBEDTLS_ALLOW_PRIVATE_ACCESS

#include <stdlib.h>
#include <string.h>

#include "mbedtls/platform.h"
#include "mbedtls/ssl.h"
#include "mbedtls/x509_crt.h"
#include "sdkconfig.h"

#if defined(CONFIG_MBEDTLS_CERTIFICATE_BUNDLE_CROSS_SIGNED_VERIFY) && \
    defined(MBEDTLS_X509_TRUSTED_CERTIFICATE_CALLBACK)

/*
 * Workaround for ESP-IDF v6.0.2 esp_crt_ca_cb_callback() internal SRAM/DMA leak:
 * esp_crt_bundle.c allocates a synthetic CA mbedtls_x509_crt with raw.p == NULL and
 * small heap buffers (subject_raw.p + subject RDN oid.p/val.p, <=256 B -> internal DMA),
 * while upstream mbedtls_x509_crt_free() only frees raw.p (when own_buffer != 0) and
 * shallow-frees subject.next.
 *
 * We wrap the cross-TU mbedtls_ssl_conf_ca_cb() registration (zero bypass vs same-TU
 * mbedtls_x509_crt_free calls in x509_crt.c), repack all synthetic cert buffers into a
 * single mbedtls_calloc() arena (PSRAM under CONFIG_MBEDTLS_EXTERNAL_MEM_ALLOC=y), free
 * the small internal-DMA allocations immediately, and mark raw.p/own_buffer=1 so upstream
 * mbedtls_x509_crt_free() releases the entire arena automatically.
 */
extern void __real_mbedtls_ssl_conf_ca_cb(mbedtls_ssl_config *conf,
                                          mbedtls_x509_crt_ca_cb_t f_ca_cb,
                                          void *p_ca_cb);

static mbedtls_x509_crt_ca_cb_t s_orig_ca_cb = NULL;

static void RepackSyntheticCaCert(mbedtls_x509_crt *crt) {
    for (mbedtls_x509_crt *cur = crt; cur != NULL; cur = cur->next) {
        if (cur->raw.p != NULL || cur->raw.len != 0 || cur->subject_raw.p == NULL) {
            continue;
        }
        size_t total = cur->subject_raw.len;
        for (mbedtls_asn1_named_data *dn = &cur->subject; dn != NULL; dn = dn->next) {
            if (dn->oid.p != NULL) {
                total += dn->oid.len;
            }
            if (dn->val.p != NULL) {
                total += dn->val.len;
            }
        }
        if (total == 0) {
            continue;
        }
        unsigned char *arena = (unsigned char *)mbedtls_calloc(1, total);
        if (arena == NULL) {
            continue;
        }
        unsigned char *cursor = arena;

        memcpy(cursor, cur->subject_raw.p, cur->subject_raw.len);
        free(cur->subject_raw.p);
        cur->subject_raw.p = cursor;
        cursor += cur->subject_raw.len;

        for (mbedtls_asn1_named_data *dn = &cur->subject; dn != NULL; dn = dn->next) {
            if (dn->oid.p != NULL) {
                memcpy(cursor, dn->oid.p, dn->oid.len);
                free(dn->oid.p);
                dn->oid.p = cursor;
                cursor += dn->oid.len;
            }
            if (dn->val.p != NULL) {
                memcpy(cursor, dn->val.p, dn->val.len);
                free(dn->val.p);
                dn->val.p = cursor;
                cursor += dn->val.len;
            }
        }

        cur->raw.p = arena;
        cur->raw.len = total;
        cur->MBEDTLS_PRIVATE(own_buffer) = 1;
    }
}

static int DeskbotCaCbProxy(void *p_ctx,
                            mbedtls_x509_crt const *child,
                            mbedtls_x509_crt **candidate_cas) {
    mbedtls_x509_crt_ca_cb_t cb = s_orig_ca_cb;
    if (cb == NULL) {
        return MBEDTLS_ERR_X509_FATAL_ERROR;
    }
    int ret = cb(p_ctx, child, candidate_cas);
    if (ret == 0 && candidate_cas != NULL && *candidate_cas != NULL) {
        RepackSyntheticCaCert(*candidate_cas);
    }
    return ret;
}

void __wrap_mbedtls_ssl_conf_ca_cb(mbedtls_ssl_config *conf,
                                   mbedtls_x509_crt_ca_cb_t f_ca_cb,
                                   void *p_ca_cb) {
    if (f_ca_cb != NULL && p_ca_cb == NULL) {
        s_orig_ca_cb = f_ca_cb;
        __real_mbedtls_ssl_conf_ca_cb(conf, DeskbotCaCbProxy, NULL);
        return;
    }
    __real_mbedtls_ssl_conf_ca_cb(conf, f_ca_cb, p_ca_cb);
}

#endif

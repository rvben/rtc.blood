/*
 * C interface to OpenSSL's libcrypto for the rtc.openssl package.
 *
 * Keys live in a fixed table and are named by a handle: slot index in the low
 * 32 bits, generation in the high 32 bits. Releasing a key raises the
 * generation, so a stale handle is refused instead of reaching freed memory.
 *
 * Functions return 0 on success or one of the RTC_* codes.
 */
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif
#include <stdatomic.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

#include <openssl/bn.h>
#include <openssl/core_names.h>
#include <openssl/crypto.h>
#include <openssl/ec.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/hmac.h>
#include <openssl/param_build.h>
#include <openssl/sha.h>

enum { RTC_OK = 0, RTC_REJECTED = 1, RTC_BAD_INPUT = 2, RTC_INTERNAL = 3 };
enum { SLOTS = 4096, TAG = 16, NONCE = 12, POINT_LEN = 65, SCALAR = 32 };
enum kind { FREE = 0, GCM, CTR, MAC, P256 };

struct slot {
	_Atomic uint32_t generation;
	enum kind kind;
	/* GCM: seal and open contexts. CTR and MAC: only `a`. */
	void *a;
	void *b;
};

static struct slot slots[SLOTS];

#ifdef _WIN32
static SRWLOCK slots_lock = SRWLOCK_INIT;

static void slots_enter(void) { AcquireSRWLockExclusive(&slots_lock); }
static void slots_leave(void) { ReleaseSRWLockExclusive(&slots_lock); }
#else
static pthread_mutex_t slots_lock = PTHREAD_MUTEX_INITIALIZER;

static void slots_enter(void) { pthread_mutex_lock(&slots_lock); }
static void slots_leave(void) { pthread_mutex_unlock(&slots_lock); }
#endif

static int slot_put(enum kind kind, void *a, void *b, uint64_t *out)
{
	int status = RTC_INTERNAL;

	slots_enter();
	for (uint32_t i = 0; i < SLOTS; i++) {
		struct slot *s = &slots[i];

		if (s->kind != FREE)
			continue;
		uint32_t generation = atomic_load(&s->generation) + 1;

		if (generation == 0)
			generation = 1;
		s->a = a;
		s->b = b;
		s->kind = kind;
		atomic_store(&s->generation, generation);
		*out = ((uint64_t)generation << 32) | i;
		status = RTC_OK;
		break;
	}
	slots_leave();
	return status;
}

static struct slot *slot_get(uint64_t id, enum kind kind)
{
	uint32_t index = (uint32_t)id;
	uint32_t generation = (uint32_t)(id >> 32);

	if (index >= SLOTS || generation == 0)
		return NULL;
	struct slot *s = &slots[index];

	if (atomic_load(&s->generation) != generation || s->kind != kind)
		return NULL;
	return s;
}

static void slot_free_contents(enum kind kind, void *a, void *b)
{
	switch (kind) {
	case GCM:
	case CTR:
		EVP_CIPHER_CTX_free(a);
		EVP_CIPHER_CTX_free(b);
		break;
	case MAC:
		EVP_MAC_CTX_free(a);
		break;
	case P256:
		EVP_PKEY_free(a);
		break;
	case FREE:
		break;
	}
}

void blood_rtc_release(uint64_t id)
{
	uint32_t index = (uint32_t)id;
	uint32_t generation = (uint32_t)(id >> 32);
	enum kind kind = FREE;
	void *a = NULL, *b = NULL;

	if (index >= SLOTS || generation == 0)
		return;
	slots_enter();
	struct slot *s = &slots[index];

	if (atomic_load(&s->generation) == generation && s->kind != FREE) {
		kind = s->kind;
		a = s->a;
		b = s->b;
		s->kind = FREE;
		s->a = s->b = NULL;
		/* A free slot has a generation that no live handle carries. */
		atomic_store(&s->generation, generation + 1);
	}
	slots_leave();
	slot_free_contents(kind, a, b);
}

/* Stores a new key, or frees it when the table is full. */
static int slot_keep(enum kind kind, void *a, void *b, uint64_t *out)
{
	int status = slot_put(kind, a, b, out);

	if (status != RTC_OK)
		slot_free_contents(kind, a, b);
	return status;
}

int32_t blood_rtc_sha256(const uint8_t *data, size_t len, uint8_t *out, size_t out_len)
{
	if (out_len != 32)
		return RTC_BAD_INPUT;
	return SHA256(data, len, out) ? RTC_OK : RTC_INTERNAL;
}

static int32_t hmac_once(const EVP_MD *md, const uint8_t *key, size_t key_len,
			 const uint8_t *data, size_t len, uint8_t *out, size_t out_len)
{
	unsigned int written = 0;
	/* HMAC() reads a null key as "keep the previous key". */
	static const uint8_t empty = 0;

	if (key_len > INT32_MAX || out_len != (size_t)EVP_MD_get_size(md))
		return RTC_BAD_INPUT;
	if (!HMAC(md, key_len ? key : &empty, (int)key_len, data, len, out, &written))
		return RTC_INTERNAL;
	return written == out_len ? RTC_OK : RTC_INTERNAL;
}

int32_t blood_rtc_hmac_sha256(const uint8_t *key, size_t key_len, const uint8_t *data,
			size_t len, uint8_t *out, size_t out_len)
{
	return hmac_once(EVP_sha256(), key, key_len, data, len, out, out_len);
}

int32_t blood_rtc_hmac_sha1(const uint8_t *key, size_t key_len, const uint8_t *data,
		      size_t len, uint8_t *out, size_t out_len)
{
	return hmac_once(EVP_sha1(), key, key_len, data, len, out, out_len);
}

int32_t blood_rtc_md5(const uint8_t *data, size_t len, uint8_t *out, size_t out_len)
{
	unsigned int written = 0;

	if (out_len != 16)
		return RTC_BAD_INPUT;
	if (!EVP_Digest(data, len, out, &written, EVP_md5(), NULL))
		return RTC_INTERNAL;
	return written == out_len ? RTC_OK : RTC_INTERNAL;
}

static EVP_CIPHER_CTX *cipher_ctx(const EVP_CIPHER *cipher, const uint8_t *key, int seal)
{
	EVP_CIPHER_CTX *ctx = EVP_CIPHER_CTX_new();

	if (ctx && EVP_CipherInit_ex2(ctx, cipher, key, NULL, seal, NULL) == 1)
		return ctx;
	EVP_CIPHER_CTX_free(ctx);
	return NULL;
}

int32_t blood_rtc_gcm_key(const uint8_t *key, size_t key_len, uint64_t *out)
{
	const EVP_CIPHER *cipher;

	if (key_len == 16)
		cipher = EVP_aes_128_gcm();
	else if (key_len == 32)
		cipher = EVP_aes_256_gcm();
	else
		return RTC_BAD_INPUT;
	EVP_CIPHER_CTX *seal = cipher_ctx(cipher, key, 1);
	EVP_CIPHER_CTX *open = cipher_ctx(cipher, key, 0);

	if (!seal || !open) {
		EVP_CIPHER_CTX_free(seal);
		EVP_CIPHER_CTX_free(open);
		return RTC_INTERNAL;
	}
	return slot_keep(GCM, seal, open, out);
}

static int32_t gcm_seal(uint64_t id, const uint8_t *nonce, size_t nonce_len,
			const uint8_t *aad, size_t aad_len, uint8_t *body, size_t len)
{
	struct slot *s = slot_get(id, GCM);
	int n = 0;

	if (!s || nonce_len != NONCE || len < TAG || len > INT32_MAX || aad_len > INT32_MAX)
		return RTC_BAD_INPUT;
	EVP_CIPHER_CTX *ctx = s->a;
	int text = (int)(len - TAG);

	if (EVP_CipherInit_ex2(ctx, NULL, NULL, nonce, 1, NULL) != 1)
		return RTC_INTERNAL;
	if (aad_len && EVP_CipherUpdate(ctx, NULL, &n, aad, (int)aad_len) != 1)
		return RTC_INTERNAL;
	if (text && EVP_CipherUpdate(ctx, body, &n, body, text) != 1)
		return RTC_INTERNAL;
	if (EVP_CipherFinal_ex(ctx, body + text, &n) != 1)
		return RTC_INTERNAL;
	if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_GET_TAG, TAG, body + text) != 1)
		return RTC_INTERNAL;
	return RTC_OK;
}

static int32_t gcm_open(uint64_t id, const uint8_t *nonce, size_t nonce_len,
			const uint8_t *aad, size_t aad_len, uint8_t *body, size_t len)
{
	struct slot *s = slot_get(id, GCM);
	uint8_t tag[TAG];
	int n = 0;

	if (!s || nonce_len != NONCE || len > INT32_MAX || aad_len > INT32_MAX)
		return RTC_BAD_INPUT;
	if (len < TAG)
		return RTC_REJECTED;
	EVP_CIPHER_CTX *ctx = s->b;
	int text = (int)(len - TAG);

	memcpy(tag, body + text, TAG);
	if (EVP_CipherInit_ex2(ctx, NULL, NULL, nonce, 0, NULL) != 1)
		return RTC_INTERNAL;
	if (EVP_CIPHER_CTX_ctrl(ctx, EVP_CTRL_AEAD_SET_TAG, TAG, tag) != 1)
		return RTC_INTERNAL;
	if (aad_len && EVP_CipherUpdate(ctx, NULL, &n, aad, (int)aad_len) != 1)
		return RTC_INTERNAL;
	if (text && EVP_CipherUpdate(ctx, body, &n, body, text) != 1)
		return RTC_INTERNAL;
	if (EVP_CipherFinal_ex(ctx, body + text, &n) != 1) {
		ERR_clear_error();
		return RTC_REJECTED;
	}
	return RTC_OK;
}

int32_t blood_rtc_gcm_seal(uint64_t id, const uint8_t *nonce, size_t nonce_len,
		     const uint8_t *aad, size_t aad_len, uint8_t *body, size_t len)
{
	return gcm_seal(id, nonce, nonce_len, aad, aad_len, body, len);
}

int32_t blood_rtc_gcm_open(uint64_t id, const uint8_t *nonce, size_t nonce_len,
		     const uint8_t *aad, size_t aad_len, uint8_t *body, size_t len)
{
	return gcm_open(id, nonce, nonce_len, aad, aad_len, body, len);
}

int32_t blood_rtc_gcm_seal_packet(uint64_t id, const uint8_t *nonce, size_t nonce_len,
			    uint8_t *packet, size_t len, uint64_t aad_len)
{
	if (aad_len > len)
		return RTC_BAD_INPUT;
	return gcm_seal(id, nonce, nonce_len, packet, aad_len, packet + aad_len, len - aad_len);
}

int32_t blood_rtc_gcm_open_packet(uint64_t id, const uint8_t *nonce, size_t nonce_len,
			    uint8_t *packet, size_t len, uint64_t aad_len)
{
	if (aad_len > len)
		return RTC_BAD_INPUT;
	return gcm_open(id, nonce, nonce_len, packet, aad_len, packet + aad_len, len - aad_len);
}

int32_t blood_rtc_ctr_key(const uint8_t *key, size_t key_len, uint64_t *out)
{
	const EVP_CIPHER *cipher;

	if (key_len == 16)
		cipher = EVP_aes_128_ctr();
	else if (key_len == 32)
		cipher = EVP_aes_256_ctr();
	else
		return RTC_BAD_INPUT;
	EVP_CIPHER_CTX *ctx = cipher_ctx(cipher, key, 1);

	return ctx ? slot_keep(CTR, ctx, NULL, out) : RTC_INTERNAL;
}

int32_t blood_rtc_ctr_xor(uint64_t id, const uint8_t *iv, size_t iv_len, uint8_t *data, size_t len)
{
	struct slot *s = slot_get(id, CTR);
	int n = 0;

	if (!s || iv_len != 16 || len > INT32_MAX)
		return RTC_BAD_INPUT;
	if (EVP_CipherInit_ex2(s->a, NULL, NULL, iv, 1, NULL) != 1)
		return RTC_INTERNAL;
	if (len && EVP_CipherUpdate(s->a, data, &n, data, (int)len) != 1)
		return RTC_INTERNAL;
	return RTC_OK;
}

int32_t blood_rtc_mac_key(const uint8_t *key, size_t key_len, uint64_t *out)
{
	static const uint8_t empty = 0;
	char digest[] = "SHA1";
	OSSL_PARAM params[] = {
		OSSL_PARAM_construct_utf8_string(OSSL_MAC_PARAM_DIGEST, digest, 0),
		OSSL_PARAM_construct_end(),
	};
	EVP_MAC *mac = EVP_MAC_fetch(NULL, "HMAC", NULL);
	EVP_MAC_CTX *ctx = mac ? EVP_MAC_CTX_new(mac) : NULL;

	EVP_MAC_free(mac);
	if (!ctx || EVP_MAC_init(ctx, key_len ? key : &empty, key_len, params) != 1) {
		EVP_MAC_CTX_free(ctx);
		return RTC_INTERNAL;
	}
	return slot_keep(MAC, ctx, NULL, out);
}

int32_t blood_rtc_mac_sha1(uint64_t id, const uint8_t *head, size_t head_len,
		     const uint8_t *tail, size_t tail_len, uint8_t *out, size_t out_len)
{
	struct slot *s = slot_get(id, MAC);
	size_t written = 0;

	if (!s || out_len != 20)
		return RTC_BAD_INPUT;
	if (EVP_MAC_init(s->a, NULL, 0, NULL) != 1)
		return RTC_INTERNAL;
	if (head_len && EVP_MAC_update(s->a, head, head_len) != 1)
		return RTC_INTERNAL;
	if (tail_len && EVP_MAC_update(s->a, tail, tail_len) != 1)
		return RTC_INTERNAL;
	if (EVP_MAC_final(s->a, out, &written, out_len) != 1 || written != out_len)
		return RTC_INTERNAL;
	return RTC_OK;
}

int32_t blood_rtc_p256_generate(uint64_t *out)
{
	EVP_PKEY *key = EVP_EC_gen("P-256");

	return key ? slot_keep(P256, key, NULL, out) : RTC_INTERNAL;
}

static EVP_PKEY *p256_from(int selection, const uint8_t *point, const uint8_t *secret)
{
	EVP_PKEY *key = NULL;
	EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new_from_name(NULL, "EC", NULL);
	OSSL_PARAM_BLD *bld = OSSL_PARAM_BLD_new();
	BIGNUM *d = secret ? BN_secure_new() : NULL;
	OSSL_PARAM *params = NULL;

	if (!ctx || !bld)
		goto done;
	if (OSSL_PARAM_BLD_push_utf8_string(bld, OSSL_PKEY_PARAM_GROUP_NAME, "P-256", 0) != 1)
		goto done;
	if (OSSL_PARAM_BLD_push_octet_string(bld, OSSL_PKEY_PARAM_PUB_KEY, point, POINT_LEN) != 1)
		goto done;
	if (secret && (!d || !BN_bin2bn(secret, SCALAR, d) ||
		       OSSL_PARAM_BLD_push_BN(bld, OSSL_PKEY_PARAM_PRIV_KEY, d) != 1))
		goto done;
	params = OSSL_PARAM_BLD_to_param(bld);
	if (!params || EVP_PKEY_fromdata_init(ctx) != 1 ||
	    EVP_PKEY_fromdata(ctx, &key, selection, params) != 1)
		key = NULL;
done:
	OSSL_PARAM_free(params);
	OSSL_PARAM_BLD_free(bld);
	BN_clear_free(d);
	EVP_PKEY_CTX_free(ctx);
	ERR_clear_error();
	return key;
}

/* The public key at `point`, or null when the point is not on the curve. */
static EVP_PKEY *p256_peer(const uint8_t *point, size_t len)
{
	if (len != POINT_LEN || point[0] != 0x04)
		return NULL;
	EVP_PKEY *key = p256_from(EVP_PKEY_PUBLIC_KEY, point, NULL);

	if (!key)
		return NULL;
	EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new_from_pkey(NULL, key, NULL);
	int valid = ctx && EVP_PKEY_public_check(ctx) == 1;

	EVP_PKEY_CTX_free(ctx);
	if (!valid) {
		ERR_clear_error();
		EVP_PKEY_free(key);
		return NULL;
	}
	return key;
}

int32_t blood_rtc_p256_import(const uint8_t *secret, size_t len, uint64_t *out)
{
	if (len != SCALAR)
		return RTC_BAD_INPUT;
	int32_t status = RTC_BAD_INPUT;
	EC_GROUP *group = EC_GROUP_new_by_curve_name(NID_X9_62_prime256v1);
	BIGNUM *d = BN_secure_new();
	EC_POINT *q = group ? EC_POINT_new(group) : NULL;
	uint8_t point[POINT_LEN];

	if (!group || !d || !q || !BN_bin2bn(secret, SCALAR, d)) {
		status = RTC_INTERNAL;
		goto done;
	}
	if (BN_is_zero(d) || BN_cmp(d, EC_GROUP_get0_order(group)) >= 0)
		goto done;
	if (EC_POINT_mul(group, q, d, NULL, NULL, NULL) != 1 ||
	    EC_POINT_point2oct(group, q, POINT_CONVERSION_UNCOMPRESSED, point, POINT_LEN, NULL) != POINT_LEN) {
		status = RTC_INTERNAL;
		goto done;
	}
	EVP_PKEY *key = p256_from(EVP_PKEY_KEYPAIR, point, secret);

	status = key ? slot_keep(P256, key, NULL, out) : RTC_INTERNAL;
done:
	EC_POINT_free(q);
	BN_clear_free(d);
	EC_GROUP_free(group);
	return status;
}

int32_t blood_rtc_p256_public(uint64_t id, uint8_t *out, size_t out_len)
{
	struct slot *s = slot_get(id, P256);
	size_t written = 0;

	if (!s || out_len != POINT_LEN)
		return RTC_BAD_INPUT;
	if (EVP_PKEY_get_octet_string_param(s->a, OSSL_PKEY_PARAM_PUB_KEY, out, out_len, &written) != 1 ||
	    written != POINT_LEN || out[0] != 0x04)
		return RTC_INTERNAL;
	return RTC_OK;
}

int32_t blood_rtc_p256_agree(uint64_t id, const uint8_t *peer, size_t peer_len, uint8_t *out, size_t out_len)
{
	struct slot *s = slot_get(id, P256);
	size_t written = out_len;

	if (!s || out_len != SCALAR)
		return RTC_BAD_INPUT;
	EVP_PKEY *other = p256_peer(peer, peer_len);

	if (!other)
		return RTC_REJECTED;
	EVP_PKEY_CTX *ctx = EVP_PKEY_CTX_new_from_pkey(NULL, s->a, NULL);
	int ok = ctx && EVP_PKEY_derive_init(ctx) == 1 &&
		 EVP_PKEY_derive_set_peer(ctx, other) == 1 &&
		 EVP_PKEY_derive(ctx, out, &written) == 1 && written == SCALAR;

	EVP_PKEY_CTX_free(ctx);
	EVP_PKEY_free(other);
	return ok ? RTC_OK : RTC_INTERNAL;
}

int32_t blood_rtc_p256_sign(uint64_t id, const uint8_t *message, size_t len,
		      uint8_t *out, size_t out_len, uint64_t *written)
{
	struct slot *s = slot_get(id, P256);
	size_t n = out_len;

	if (!s)
		return RTC_BAD_INPUT;
	EVP_MD_CTX *ctx = EVP_MD_CTX_new();
	int ok = ctx && EVP_DigestSignInit(ctx, NULL, EVP_sha256(), NULL, s->a) == 1 &&
		 EVP_DigestSign(ctx, out, &n, message, len) == 1;

	EVP_MD_CTX_free(ctx);
	*written = ok ? n : 0;
	return ok ? RTC_OK : RTC_INTERNAL;
}

int32_t blood_rtc_p256_verify(const uint8_t *point, size_t point_len, const uint8_t *message,
			size_t len, const uint8_t *sig, size_t sig_len)
{
	EVP_PKEY *key = p256_peer(point, point_len);

	if (!key)
		return RTC_REJECTED;
	EVP_MD_CTX *ctx = EVP_MD_CTX_new();
	int ready = ctx && EVP_DigestVerifyInit(ctx, NULL, EVP_sha256(), NULL, key) == 1;
	int valid = ready && EVP_DigestVerify(ctx, sig, sig_len, message, len) == 1;

	EVP_MD_CTX_free(ctx);
	EVP_PKEY_free(key);
	ERR_clear_error();
	if (!ready)
		return RTC_INTERNAL;
	return valid ? RTC_OK : RTC_REJECTED;
}

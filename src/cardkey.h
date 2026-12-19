/* A card's key for the online services: 32 random bytes made the first time the card goes online, kept in the garage file with its car (garage
 * "ckey" lines). A server never sees the key: each gets its own token, HMAC-SHA-256(key, the server's address), so one server cannot act as the
 * card on another. The server keeps only the token's SHA-256, the card's id there. */
#ifndef CARDKEY_H
#define CARDKEY_H

#include <stddef.h>
#include <stdint.h>

void sha256(const void *data, size_t len, uint8_t out[32]);
void hmac_sha256(const uint8_t *key, size_t key_len, const void *msg, size_t len, uint8_t out[32]);
/* n bytes from the system's secure source: 0 if it had none (no key is made then) */
int cardkey_random(uint8_t *out, size_t n);
/* the card's token for a server (64 hex characters and a 0) */
void cardkey_token(const uint8_t key[32], const char *server_url, char out[65]);
void cardkey_hex(const uint8_t *in, size_t n, char *out);
/* 64 hex characters to 32 bytes: 0 if not */
int cardkey_unhex(const char *in, uint8_t out[32]);

#endif

#ifndef SHA256_H
#define SHA256_H

#include <stddef.h>
#include <stdint.h>

#define SHA256_DIGEST_SIZE 32

/** Compute the FIPS 180-4 SHA-256 digest of data[0..len) into out[32]. */
void sha256_digest(const void* data, size_t len, uint8_t out[SHA256_DIGEST_SIZE]);

#endif

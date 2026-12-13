/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbhash.h - MD5, SHA-1 and SHA-256 hash functions.
 *
 * The program has its own hash functions, because the CryptoAPI of
 * Windows 95 and NT 4.0 does not have SHA-256, and the first Windows 95
 * has no CryptoAPI.
 */
#ifndef NEOBOX_NBHASH_H
#define NEOBOX_NBHASH_H

#include <stddef.h>

/* State of the three hash functions. */
struct nb_hash {
    unsigned int md5[4];        /* MD5 state. */
    unsigned int sha1[5];       /* SHA-1 state. */
    unsigned int sha256[8];     /* SHA-256 state. */
    unsigned char block[64];    /* Data that is not processed yet. */
    size_t used;                /* Bytes in block. */
    unsigned long long length;  /* Total length in bytes. */
};

/* Results of the three hash functions. */
struct nb_digest {
    unsigned char md5[16];      /* MD5 digest. */
    unsigned char sha1[20];     /* SHA-1 digest. */
    unsigned char sha256[32];   /* SHA-256 digest. */
};

/*
 * Sets the state to the start values.
 */
void nb_hash_init(struct nb_hash *h);

/*
 * Adds size bytes of data to the hashes.
 */
void nb_hash_update(struct nb_hash *h, const void *data, size_t size);

/*
 * Ends the hashes and writes the digests into d.
 */
void nb_hash_final(struct nb_hash *h, struct nb_digest *d);

/*
 * Writes size bytes as lowercase hexadecimal text into out. out must
 * have space for 2 * size + 1 characters.
 */
void nb_hex(const unsigned char *data, size_t size, char *out);

#endif /* NEOBOX_NBHASH_H */

/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * nbdns.h - DNS messages: make queries, read answers, show records in
 * the text format of zone files, and send queries with UDP or TCP.
 *
 * The functions use only Windows Sockets 1.1. Thus they operate on
 * Windows 95 and later.
 */
#ifndef NB_DNS_H
#define NB_DNS_H

#include <windows.h>

#define NB_DNS_HEADER 12      /* The size of the message header. */
#define NB_DNS_UDP_SIZE 4096  /* The largest UDP answer that the functions accept. */
#define NB_DNS_MAX_NAME 1100  /* Buffer size for a name in text format, with escapes. */
#define NB_DNS_MAX_SERVERS 8  /* The largest number of servers that nb_dns_servers gives. */

#define NB_DNS_T_A 1
#define NB_DNS_T_NS 2
#define NB_DNS_T_SOA 6
#define NB_DNS_T_PTR 12
#define NB_DNS_T_OPT 41
#define NB_DNS_T_ANY 255
#define NB_DNS_C_IN 1

#define NB_DNS_F_QR 0x8000 /* The message is an answer. */
#define NB_DNS_F_AA 0x0400 /* Authoritative answer. */
#define NB_DNS_F_TC 0x0200 /* The answer is truncated. */
#define NB_DNS_F_RD 0x0100 /* Recursion desired. */
#define NB_DNS_F_RA 0x0080 /* Recursion available. */
#define NB_DNS_F_AD 0x0020 /* Authentic data. */
#define NB_DNS_F_CD 0x0010 /* Checking disabled. */

/* The options of a query. */
struct nb_dns_query {
    WORD id;        /* Message ID. */
    WORD type;      /* Record type. */
    WORD qclass;    /* Record class. */
    BOOL recurse;   /* Set the RD flag. */
    BOOL edns;      /* Add an OPT record. */
    BOOL dnssec;    /* Set the DO flag in the OPT record. */
    WORD bufsize;   /* The UDP size in the OPT record. */
};

/* The header of a message, in host byte order. */
struct nb_dns_header {
    WORD id;        /* Message ID. */
    WORD flags;     /* Flags, opcode and RCODE. */
    WORD count[4];  /* Question, answer, authority and additional counts. */
};

/* One resource record in a message. */
struct nb_dns_rr {
    char name[NB_DNS_MAX_NAME]; /* Owner name in text format. */
    WORD type;      /* Record type. */
    WORD rclass;    /* Class (for OPT: the UDP size). */
    DWORD ttl;      /* TTL (for OPT: the extended RCODE and flags). */
    DWORD data;     /* Offset of the record data in the message. */
    WORD length;    /* Length of the record data. */
};

/*
 * Makes a query message for name in out. Returns the length of the
 * message, or 0 if the name is not valid or out is too small.
 */
DWORD nb_dns_make_query(const struct nb_dns_query *q, const char *name, BYTE *out, DWORD size);

/*
 * Reads the header of a message. Returns FALSE if the message is too
 * short.
 */
BOOL nb_dns_read_header(const BYTE *msg, DWORD len, struct nb_dns_header *h);

/*
 * Reads a name at *pos in text format, with a dot at the end. Follows
 * compression pointers to earlier positions only. Moves *pos after the
 * name. Returns FALSE if the name is not valid.
 */
BOOL nb_dns_read_name(const BYTE *msg, DWORD len, DWORD *pos, char *out, DWORD size);

/*
 * Reads one question entry at *pos and moves *pos after it. Returns
 * FALSE if the entry is not valid.
 */
BOOL nb_dns_read_question(const BYTE *msg, DWORD len, DWORD *pos, char *name, WORD *type,
                          WORD *qclass);

/*
 * Reads one resource record at *pos and moves *pos after it. Returns
 * FALSE if the record is not valid.
 */
BOOL nb_dns_read_rr(const BYTE *msg, DWORD len, DWORD *pos, struct nb_dns_rr *rr);

/*
 * Writes the record data of rr in zone file format. For an unknown type
 * or data that is not valid, writes the generic format of RFC 3597.
 */
void nb_dns_rdata(const BYTE *msg, DWORD len, const struct nb_dns_rr *rr, char *out, DWORD size);

/*
 * Gives the name of a record type. For an unknown type, writes
 * "TYPEnnn" in buf (16 bytes) and returns buf.
 */
const char *nb_dns_type_name(WORD type, char *buf);

/*
 * Gives the value of a record type name, or of "TYPEnnn". Returns 0 if
 * the name is not known.
 */
WORD nb_dns_type_value(const char *name);

/*
 * Gives the name of a class. For an unknown class, writes "CLASSnnn"
 * in buf (16 bytes) and returns buf.
 */
const char *nb_dns_class_name(WORD qclass, char *buf);

/*
 * Gives the value of a class name, or of "CLASSnnn". Returns 0 if the
 * name is not known.
 */
WORD nb_dns_class_value(const char *name);

/*
 * Gives the name of a response code. Returns "RCODE" for a code that
 * has no name.
 */
const char *nb_dns_rcode_name(unsigned rcode);

/*
 * Makes the reverse lookup name of an IPv4 address (in-addr.arpa) or
 * an IPv6 address (ip6.arpa). Returns FALSE if the text is not an
 * address or out is too small.
 */
BOOL nb_dns_reverse(const char *address, char *out, DWORD size);

/*
 * Gets the IPv4 addresses of the DNS servers of Windows, in network
 * byte order. Uses the IP Helper API (Windows 98 and 2000 and later),
 * else the TCP/IP settings in the registry. Returns the number of
 * addresses. Start Windows Sockets first.
 */
DWORD nb_dns_servers(DWORD *addr, DWORD max);

/*
 * Sends a query to a server (IPv4 address in network byte order) and
 * receives the answer in answer. Returns 0 or a Windows Sockets error
 * code, for example WSAETIMEDOUT. Start Windows Sockets first.
 */
int nb_dns_exchange(DWORD server, WORD port, BOOL tcp, const BYTE *query, DWORD qlen, BYTE *answer,
                    DWORD size, DWORD timeout_ms, DWORD *got);

#endif

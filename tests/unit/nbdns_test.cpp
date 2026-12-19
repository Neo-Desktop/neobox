// SPDX-License-Identifier: GPL-3.0-or-later
//
// nbdns_test.cpp - Unit tests for src/lib/nbdns.cpp: queries, names
// with compression, record data, reverse names and type names.

#include <windows.h>

#include <gtest/gtest.h>

#include <string>

#include "lib/nbdns.h"

namespace {

/*
 * Adds a 16-bit value in network byte order to m.
 */
void Put16(std::string &m, unsigned v)
{
    m += static_cast<char>((v >> 8) & 0xFF);
    m += static_cast<char>(v & 0xFF);
}

/*
 * Adds a resource record with a compression pointer to offset 12 as
 * its owner name.
 */
void PutRecord(std::string &m, unsigned type, const std::string &data)
{
    Put16(m, 0xC00C);
    Put16(m, type);
    Put16(m, 1);
    Put16(m, 0);
    Put16(m, 300);
    Put16(m, static_cast<unsigned>(data.size()));
    m += data;
}

/*
 * Reads record number index (from 0) after the question of msg.
 */
nb_dns_rr ReadRecord(const std::string &msg, int index)
{
    const BYTE *p = reinterpret_cast<const BYTE *>(msg.data());
    DWORD len = static_cast<DWORD>(msg.size()), pos = NB_DNS_HEADER;
    char name[NB_DNS_MAX_NAME];
    WORD type, qclass;
    nb_dns_rr rr = {};
    EXPECT_TRUE(nb_dns_read_question(p, len, &pos, name, &type, &qclass));
    for (int i = 0; i <= index; i++)
        EXPECT_TRUE(nb_dns_read_rr(p, len, &pos, &rr));
    return rr;
}

/*
 * Gives the record data of record number index as text.
 */
std::string Rdata(const std::string &msg, int index)
{
    nb_dns_rr rr = ReadRecord(msg, index);
    char out[2048];
    nb_dns_rdata(reinterpret_cast<const BYTE *>(msg.data()), static_cast<DWORD>(msg.size()), &rr,
                 out, sizeof out);
    return out;
}

/*
 * Makes an answer for example.com with the record types A, MX, TXT,
 * AAAA, SOA and an unknown type.
 */
std::string Answer()
{
    std::string m;
    Put16(m, 0x1234);
    Put16(m, 0x8180);
    Put16(m, 1);
    Put16(m, 6);
    Put16(m, 0);
    Put16(m, 0);
    m += std::string("\x07" "example" "\x03" "com", 12);
    m += '\0';
    Put16(m, 1);
    Put16(m, 1);
    PutRecord(m, 1, std::string("\x5D\xB8\xD8\x22", 4));
    PutRecord(m, 15, std::string("\x00\x0A\x04mail\xC0\x0C", 9));
    PutRecord(m, 16, std::string("\x08hi \"x\"\\\x01", 9));
    PutRecord(m, 28, std::string("\x20\x01\x0d\xb8\0\0\0\0\0\0\0\0\0\0\0\x01", 16));
    PutRecord(m, 6, std::string("\x02ns\xC0\x0C\x04host\xC0\x0C" "\0\0\0\x01" "\0\0\0\x02"
                                "\0\0\0\x03" "\0\0\0\x04" "\0\0\0\x05", 32));
    PutRecord(m, 999, std::string("\xAB\xCD", 2));
    return m;
}

} // namespace

// A query has the header, the encoded name, the type and an OPT record.
TEST(NbDns, MakeQuery)
{
    nb_dns_query q = {0x1234, 15, 1, TRUE, TRUE, TRUE, 1232};
    BYTE out[600];
    DWORD n = nb_dns_make_query(&q, "example.com.", out, sizeof out);
    ASSERT_EQ(n, 12u + 13u + 4u + 11u);
    EXPECT_EQ(out[0], 0x12);
    EXPECT_EQ(out[2], 0x01); // RD
    EXPECT_EQ(out[11], 1);   // ARCOUNT
    EXPECT_EQ(0, memcmp(out + 12, "\x07" "example" "\x03" "com", 13));
    EXPECT_EQ(out[29 + 3], 0x04); // OPT UDP size 1232 = 0x04D0
    EXPECT_EQ(out[29 + 7], 0x80); // DO
}

// The root name and names with empty or long labels.
TEST(NbDns, MakeQueryNames)
{
    nb_dns_query q = {1, 2, 1, TRUE, FALSE, FALSE, 0};
    BYTE out[600];
    EXPECT_EQ(nb_dns_make_query(&q, ".", out, sizeof out), 17u);
    EXPECT_EQ(nb_dns_make_query(&q, "a..b", out, sizeof out), 0u);
    EXPECT_EQ(nb_dns_make_query(&q, std::string(64, 'a').c_str(), out, sizeof out), 0u);
}

// The record data of the known types and the generic format.
TEST(NbDns, Rdata)
{
    std::string m = Answer();
    EXPECT_EQ(Rdata(m, 0), "93.184.216.34");
    EXPECT_EQ(Rdata(m, 1), "10 mail.example.com.");
    EXPECT_EQ(Rdata(m, 2), "\"hi \\\"x\\\"\\\\\\001\"");
    EXPECT_EQ(Rdata(m, 3), "2001:db8::1");
    EXPECT_EQ(Rdata(m, 4), "ns.example.com. host.example.com. 1 2 3 4 5");
    EXPECT_EQ(Rdata(m, 5), "\\# 2 ABCD");
    EXPECT_STREQ(ReadRecord(m, 1).name, "example.com.");
}

// A compression pointer that points forward or to itself gives an error.
TEST(NbDns, PointerLoop)
{
    const BYTE msg[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xC0, 0x0C};
    char name[NB_DNS_MAX_NAME];
    DWORD pos = 12;
    EXPECT_FALSE(nb_dns_read_name(msg, sizeof msg, &pos, name, sizeof name));
}

// Reverse names for IPv4 and IPv6 addresses.
TEST(NbDns, Reverse)
{
    char out[100];
    ASSERT_TRUE(nb_dns_reverse("192.0.2.10", out, sizeof out));
    EXPECT_STREQ(out, "10.2.0.192.in-addr.arpa.");
    ASSERT_TRUE(nb_dns_reverse("2001:db8::1", out, sizeof out));
    EXPECT_STREQ(out, "1.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.8.b.d.0.1.0.0.2.ip6.arpa.");
    EXPECT_FALSE(nb_dns_reverse("example.com", out, sizeof out));
    EXPECT_FALSE(nb_dns_reverse("1:2:3", out, sizeof out));
}

// Type and class names in both directions.
TEST(NbDns, Names)
{
    char buf[16];
    EXPECT_EQ(nb_dns_type_value("mx"), 15);
    EXPECT_EQ(nb_dns_type_value("TYPE65280"), 65280);
    EXPECT_EQ(nb_dns_type_value("bogus"), 0);
    EXPECT_STREQ(nb_dns_type_name(28, buf), "AAAA");
    EXPECT_STREQ(nb_dns_type_name(999, buf), "TYPE999");
    EXPECT_EQ(nb_dns_class_value("ch"), 3);
    EXPECT_STREQ(nb_dns_rcode_name(3), "NXDOMAIN");
}

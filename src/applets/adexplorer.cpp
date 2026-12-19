/* SPDX-License-Identifier: GPL-3.0-or-later */
/*
 * adexplorer.cpp - The "adexplorer" applet. Browses and searches an
 * Active Directory (or another LDAP directory).
 *
 * The functions are a part of those of AD Explorer (browse and search;
 * no snapshots and no changes).
 *
 * Usage: adexplorer [-s server] [-b base] [-f filter] [-a attr,...]
 *                   [-o | -t] [-n count] [-c]
 *        adexplorer -r [-s server]
 *   -s  The domain controller or LDAP server. The default is a domain
 *       controller of the domain of this computer.
 *   -b  The object to start at (a distinguished name). The default is
 *       the domain (defaultNamingContext).
 *   -f  An LDAP filter. The default is (objectClass=*).
 *   -a  Show only these attributes. The default is the name and the
 *       object class; "*" shows all attributes.
 *   -o  Show only the base object.
 *   -t  Search the full tree under the base. The default is the
 *       children of the base.
 *   -n  Show at most this number of objects. The default is 1000.
 *   -c  Write CSV: one row for each value.
 *   -r  Show the root object of the server (RootDSE).
 *
 * The applet signs in as the current user (Negotiate). It uses
 * WLDAP32.DLL (Windows 2000 and later, or Windows 9x and NT 4.0 with
 * the Active Directory Client).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <winldap.h>

#include "../applet.h"
#include "../lib/nbutil.h"

#define AD_AUTH_NEGOTIATE 0x0486

/* The WLDAP32 functions. The applet loads them at run time. */
static struct {
    decltype(&ldap_initA) init;
    ULONG(LDAPAPI *set_option)(LDAP *, int, const void *);
    decltype(&ldap_bind_sA) bind;
    decltype(&ldap_search_ext_sA) search;
    decltype(&ldap_first_entry) first_entry;
    decltype(&ldap_next_entry) next_entry;
    decltype(&ldap_get_dnA) get_dn;
    decltype(&ldap_first_attributeA) first_attr;
    decltype(&ldap_next_attributeA) next_attr;
    decltype(&ldap_get_values_lenA) get_values;
    decltype(&ldap_value_free_len) value_free;
    decltype(&ldap_memfreeA) memfree;
    void(LDAPAPI *ber_free)(BerElement *, int);
    decltype(&ldap_msgfree) msgfree;
    decltype(&ldap_unbind) unbind;
} ad;

/* Loads one function of WLDAP32.DLL into a member of ad. */
#define AD_LOAD(member, name) ad.member = (decltype(ad.member))(void *)nb_proc("wldap32.dll", name)

/*
 * Loads the functions into ad. Returns TRUE if all are present.
 */
static BOOL ad_load(void)
{
    AD_LOAD(init, "ldap_initA");
    AD_LOAD(set_option, "ldap_set_optionA");
    AD_LOAD(bind, "ldap_bind_sA");
    AD_LOAD(search, "ldap_search_ext_sA");
    AD_LOAD(first_entry, "ldap_first_entry");
    AD_LOAD(next_entry, "ldap_next_entry");
    AD_LOAD(get_dn, "ldap_get_dnA");
    AD_LOAD(first_attr, "ldap_first_attributeA");
    AD_LOAD(next_attr, "ldap_next_attributeA");
    AD_LOAD(get_values, "ldap_get_values_lenA");
    AD_LOAD(value_free, "ldap_value_free_len");
    AD_LOAD(memfree, "ldap_memfreeA");
    AD_LOAD(ber_free, "ber_free");
    AD_LOAD(msgfree, "ldap_msgfree");
    AD_LOAD(unbind, "ldap_unbind");
    return ad.init && ad.set_option && ad.bind && ad.search && ad.first_entry && ad.next_entry &&
           ad.get_dn && ad.first_attr && ad.next_attr && ad.get_values && ad.value_free &&
           ad.memfree && ad.ber_free && ad.msgfree && ad.unbind;
}

/*
 * Writes a value as text into out (size bytes). A value that is not
 * printable text shows as hexadecimal bytes. A 16-byte value of the
 * attribute objectGUID shows as a GUID.
 */
static void ad_value(const char *attr, const struct berval *v, char *out, size_t size)
{
    ULONG i;
    BOOL text = TRUE;
    size_t len = 0;

    for (i = 0; i < v->bv_len; i++)
        if ((unsigned char)v->bv_val[i] < 0x20 && v->bv_val[i] != '\t')
            text = FALSE;
    if (text) {
        _snprintf(out, size, "%.*s", (int)v->bv_len, v->bv_val);
        out[size - 1] = '\0';
        return;
    }
    if (v->bv_len == 16 && lstrcmpiA(attr, "objectGUID") == 0) {
        const unsigned char *b = (const unsigned char *)v->bv_val;
        _snprintf(out, size, "{%02x%02x%02x%02x-%02x%02x-%02x%02x-%02x%02x-%02x%02x%02x%02x%02x%02x}",
                  b[3], b[2], b[1], b[0], b[5], b[4], b[7], b[6], b[8], b[9], b[10], b[11], b[12],
                  b[13], b[14], b[15]);
        out[size - 1] = '\0';
        return;
    }
    out[0] = '\0';
    for (i = 0; i < v->bv_len && len + 4 < size; i++)
        len += (size_t)sprintf(out + len, "%02x%s", (unsigned char)v->bv_val[i],
                               i + 1 < v->bv_len ? " " : "");
}

/*
 * Writes the attributes of one entry, as text or as CSV rows.
 */
static void ad_entry(LDAP *ld, LDAPMessage *e, BOOL csv)
{
    BerElement *ber = NULL;
    char *dn = ad.get_dn(ld, e), *attr;

    if (!csv)
        printf("dn: %s\n", dn != NULL ? dn : "");
    for (attr = ad.first_attr(ld, e, &ber); attr != NULL; attr = ad.next_attr(ld, e, ber)) {
        struct berval **vals = ad.get_values(ld, e, attr);
        ULONG i;
        for (i = 0; vals != NULL && vals[i] != NULL; i++) {
            char text[1024];
            ad_value(attr, vals[i], text, sizeof text);
            if (csv) {
                nb_csv_field(dn != NULL ? dn : "", FALSE);
                nb_csv_field(attr, FALSE);
                nb_csv_field(text, TRUE);
            } else {
                printf("  %s: %s\n", attr, text);
            }
        }
        if (vals != NULL)
            ad.value_free(vals);
        ad.memfree(attr);
    }
    if (ber != NULL)
        ad.ber_free(ber, 0);
    if (dn != NULL)
        ad.memfree(dn);
    if (!csv)
        putchar('\n');
}

/*
 * Reads the value of one attribute of the RootDSE into out. Returns
 * FALSE if the server does not give it.
 */
static BOOL ad_root_value(LDAP *ld, const char *attr, char *out, size_t size)
{
    char *attrs[2] = {(char *)attr, NULL};
    LDAPMessage *res = NULL, *e;
    BOOL ok = FALSE;

    if (ad.search(ld, (char *)"", LDAP_SCOPE_BASE, (char *)"(objectClass=*)", attrs, 0, NULL,
                  NULL, NULL, 1, &res) == LDAP_SUCCESS &&
        (e = ad.first_entry(ld, res)) != NULL) {
        struct berval **vals = ad.get_values(ld, e, (char *)attr);
        if (vals != NULL && vals[0] != NULL) {
            _snprintf(out, size, "%.*s", (int)vals[0]->bv_len, vals[0]->bv_val);
            out[size - 1] = '\0';
            ok = TRUE;
        }
        if (vals != NULL)
            ad.value_free(vals);
    }
    if (res != NULL)
        ad.msgfree(res);
    return ok;
}

/*
 * Splits a comma-separated attribute list into attrs (at most max - 1
 * names and a NULL). The function changes list.
 */
static void ad_attrs(char *list, char **attrs, int max)
{
    int n = 0;
    char *p = list;

    while (p != NULL && *p != '\0' && n < max - 1) {
        char *comma = strchr(p, ',');
        if (comma != NULL)
            *comma++ = '\0';
        attrs[n++] = p;
        p = comma;
    }
    attrs[n] = NULL;
}

/*
 * Writes the usage text to standard error.
 */
static void ad_usage(void)
{
    fprintf(stderr, "Usage: adexplorer [-s server] [-b base] [-f filter] [-a attr,...]\n"
                    "                  [-o | -t] [-n count] [-c]\n"
                    "       adexplorer -r [-s server]\n");
}

/*
 * Entry function of the "adexplorer" applet.
 */
int nb_applet_adexplorer(int argc, char **argv)
{
    const char *server = NULL, *base = NULL, *filter = "(objectClass=*)";
    char base_buf[512], attr_buf[512] = "name,objectClass";
    char *attrs[64];
    ULONG scope = LDAP_SCOPE_ONELEVEL, version = LDAP_VERSION3, rc;
    unsigned long limit = 1000, shown = 0;
    BOOL csv = FALSE, root = FALSE, all = FALSE;
    struct nb_getopt go;
    LDAPMessage *res = NULL, *e;
    LDAP *ld;
    int c, scopes = 0;

    memset(&go, 0, sizeof go);
    while ((c = nb_getopt(argc, argv, "s:b:f:a:otn:cr", &go)) != -1) {
        BOOL ok = TRUE;
        switch (c) {
        case 's': server = go.arg; break;
        case 'b': base = go.arg; break;
        case 'f': filter = go.arg; break;
        case 'a':
            if (strcmp(go.arg, "*") == 0)
                all = TRUE;
            else
                lstrcpynA(attr_buf, go.arg, sizeof attr_buf);
            break;
        case 'o': scope = LDAP_SCOPE_BASE; scopes++; break;
        case 't': scope = LDAP_SCOPE_SUBTREE; scopes++; break;
        case 'n': ok = nb_parse_ulong(go.arg, &limit) && limit > 0; break;
        case 'c': csv = TRUE; break;
        case 'r': root = TRUE; break;
        default: ok = FALSE; break;
        }
        if (!ok) {
            ad_usage();
            return 2;
        }
    }
    if (go.index < argc || scopes > 1 || (root && (base != NULL || scopes > 0))) {
        ad_usage();
        return 2;
    }
    if (!ad_load()) {
        fprintf(stderr, "adexplorer: this Windows has no LDAP client (WLDAP32.DLL)\n");
        return 1;
    }
    ld = ad.init((PSTR)server, LDAP_PORT);
    if (ld == NULL) {
        fprintf(stderr, "adexplorer: cannot open an LDAP session\n");
        return 1;
    }
    ad.set_option(ld, LDAP_OPT_PROTOCOL_VERSION, &version);
    rc = ad.bind(ld, NULL, NULL, AD_AUTH_NEGOTIATE);
    if (rc != LDAP_SUCCESS) {
        fprintf(stderr, "adexplorer: cannot sign in to the directory (LDAP error 0x%lx)\n",
                (unsigned long)rc);
        ad.unbind(ld);
        return 1;
    }
    if (root) {
        base = "";
        scope = LDAP_SCOPE_BASE;
        all = TRUE;
    } else if (base == NULL) {
        if (!ad_root_value(ld, "defaultNamingContext", base_buf, sizeof base_buf)) {
            fprintf(stderr, "adexplorer: the server gives no default naming context; use -b\n");
            ad.unbind(ld);
            return 1;
        }
        base = base_buf;
    }
    ad_attrs(attr_buf, attrs, 64);
    rc = ad.search(ld, (PSTR)base, scope, (PSTR)filter, all ? NULL : attrs, 0, NULL, NULL, NULL,
                   (ULONG)limit, &res);
    if (rc != LDAP_SUCCESS && rc != LDAP_SIZELIMIT_EXCEEDED) {
        fprintf(stderr, "adexplorer: the search failed (LDAP error 0x%lx)\n", (unsigned long)rc);
        if (res != NULL)
            ad.msgfree(res);
        ad.unbind(ld);
        return 1;
    }
    if (csv)
        printf("\"DN\",\"Attribute\",\"Value\"\n");
    for (e = ad.first_entry(ld, res); e != NULL; e = ad.next_entry(ld, e)) {
        ad_entry(ld, e, csv);
        shown++;
    }
    if (!csv)
        fprintf(stderr, "adexplorer: %lu objects%s\n", shown,
                rc == LDAP_SIZELIMIT_EXCEEDED ? " (the limit of -n)" : "");
    ad.msgfree(res);
    ad.unbind(ld);
    return 0;
}

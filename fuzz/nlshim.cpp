// SPDX-License-Identifier: GPL-3.0-or-later
// Instrumented replacements for the libnl attribute helpers used by the
// parsers. The fuzzer binary defines these symbols, so calls from our code bind
// here instead of to the uninstrumented libnl.so. Semantics follow libnl 3.12
// for policy == nullptr (no validation), which is what the parsers use.
#include <netlink/attr.h>

#include <cstring>

extern "C" {

int nla_len(const struct nlattr *nla)
{
    return int(nla->nla_len) - NLA_HDRLEN;
}

void *nla_data(const struct nlattr *nla)
{
    return reinterpret_cast<char *>(const_cast<struct nlattr *>(nla)) + NLA_HDRLEN;
}

int nla_type(const struct nlattr *nla)
{
    return nla->nla_type & NLA_TYPE_MASK;
}

int nla_ok(const struct nlattr *nla, int remaining)
{
    return remaining >= int(sizeof(*nla)) && nla->nla_len >= sizeof(*nla) && nla->nla_len <= remaining;
}

struct nlattr *nla_next(const struct nlattr *nla, int *remaining)
{
    const int totlen = NLA_ALIGN(nla->nla_len);
    *remaining -= totlen;
    return reinterpret_cast<struct nlattr *>(reinterpret_cast<char *>(const_cast<struct nlattr *>(nla)) + totlen);
}

uint8_t nla_get_u8(const struct nlattr *nla)
{
    return *static_cast<const uint8_t *>(nla_data(nla));
}

uint16_t nla_get_u16(const struct nlattr *nla)
{
    uint16_t v;
    std::memcpy(&v, nla_data(nla), sizeof(v));
    return v;
}

uint32_t nla_get_u32(const struct nlattr *nla)
{
    uint32_t v;
    std::memcpy(&v, nla_data(nla), sizeof(v));
    return v;
}

char *nla_get_string(const struct nlattr *nla)
{
    return static_cast<char *>(nla_data(nla));
}

int nla_parse(struct nlattr *tb[], int maxtype, struct nlattr *head, int len, const struct nla_policy *)
{
    std::memset(tb, 0, sizeof(struct nlattr *) * size_t(maxtype + 1));
    struct nlattr *nla = head;
    int rem = len;
    for (; nla_ok(nla, rem); nla = nla_next(nla, &rem)) {
        const int type = nla_type(nla);
        if (type > 0 && type <= maxtype) {
            tb[type] = nla;
        }
    }
    return 0;
}

int nla_parse_nested(struct nlattr *tb[], int maxtype, struct nlattr *nla, const struct nla_policy *policy)
{
    return nla_parse(tb, maxtype, static_cast<struct nlattr *>(nla_data(nla)), nla_len(nla), policy);
}
}

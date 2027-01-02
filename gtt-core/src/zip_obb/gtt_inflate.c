/*
 * GTTDroid - gtt-core
 * Copyright (C) 2026 GTTDroid contributors
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */

/*
 * Streaming DEFLATE decoder.
 *
 * The Huffman machinery follows puff 2.3 (Mark Adler, zlib licence) — the
 * reference implementation written to be an unambiguous reading of RFC 1951 —
 * but the I/O is rewritten: puff inflates into one contiguous buffer and is
 * not resumable, which cannot work for a 28 MB station on a 2 GB phone. Here
 * input arrives through 64 KiB reads and output leaves through a sliding 64 KiB
 * window that keeps the 32 KiB back-reference history, so memory is flat.
 *
 * Back-references always point at bytes that are still in the window: the copy
 * is done one byte at a time, so a flush in the middle of an overlapped copy
 * (distance 1, length 258) cannot lose the history it still needs.
 */

#include <stdlib.h>
#include <string.h>

#include "gtt/gtt_crc32.h"
#include "gtt_inflate_internal.h"
#include "gtt_internal.h"

#define INF_IN (64u * 1024u)
#define INF_WIN (64u * 1024u)
#define INF_HIST 32768u
#define INF_MAXBITS 15
#define INF_MAXLCODES 286
#define INF_MAXDCODES 30
#define INF_MAXCODES (INF_MAXLCODES + INF_MAXDCODES)
#define INF_FIXLCODES 288

typedef struct inf_huffman {
    short count[INF_MAXBITS + 1]; /* codes of each length */
    short symbol[INF_FIXLCODES];  /* symbols in canonical order */
} inf_huffman;

typedef struct inf_state {
    gtt_stream *in;
    uint64_t in_left;
    uint8_t *ibuf;
    size_t ipos;
    size_t ilen;
    gtt_stream *out;
    uint8_t *win;
    size_t wpos;  /* end of the bytes held in win */
    size_t whist; /* front bytes of win already written out (history only) */
    uint64_t produced;
    uint32_t crc;
    uint32_t bitbuf;
    int bitcnt;
} inf_state;

static gtt_status inf_format(gtt_error *err, const char *what) {
    return gtt_error_set(err, GTT_ERR_FORMAT, -1, "DEFLATE: %s", what);
}

static int inf_fill(inf_state *s) {
    size_t got = 0;
    gtt_status st;

    if (s->in_left == 0) {
        return 0;
    }
    s->ipos = 0;
    s->ilen = 0;
    st = gtt_stream_read(s->in, s->ibuf,
                         s->in_left < INF_IN ? (size_t)s->in_left : INF_IN,
                         &got);
    if (st != GTT_OK) {
        return -1;
    }
    if (got == 0) {
        s->in_left = 0;
        return 0;
    }
    s->ilen = got;
    if (s->in_left >= got) {
        s->in_left -= got;
    } else {
        s->in_left = 0;
    }
    s->ipos = 0;
    return 1;
}

/* Need `n` bits in the accumulator. */
static int inf_need(inf_state *s, int n) {
    while (s->bitcnt < n) {
        int c;
        if (s->ipos == s->ilen) {
            int more = inf_fill(s);
            if (more <= 0) {
                return -1;
            }
        }
        c = s->ibuf[s->ipos++];
        s->bitbuf |= (uint32_t)c << s->bitcnt;
        s->bitcnt += 8;
    }
    return 0;
}

static uint32_t inf_take(inf_state *s, int n) {
    uint32_t v;
    if (n == 0) {
        return 0;
    }
    v = s->bitbuf & ((n >= 32) ? 0xFFFFFFFFu : ((1u << n) - 1u));
    s->bitbuf >>= n;
    s->bitcnt -= n;
    return v;
}

static int inf_bits(inf_state *s, int n, uint32_t *out) {
    if (inf_need(s, n) != 0) {
        return -1;
    }
    *out = inf_take(s, n);
    return 0;
}

/* Writes the bytes that have not left yet and keeps the last 32 KiB, which is
 * the furthest a back-reference can reach (distance max 32768). */
static gtt_status inf_flush(inf_state *s, gtt_error *err) {
    size_t fresh = s->wpos - s->whist;
    size_t keep = s->wpos > INF_HIST ? INF_HIST : s->wpos;
    gtt_status st;

    if (fresh > 0) {
        st = gtt_stream_write_all(s->out, s->win + s->whist, fresh, err);
        if (st != GTT_OK) {
            return st;
        }
    }
    if (keep > 0 && keep != s->wpos) {
        memmove(s->win, s->win + s->wpos - keep, keep);
    }
    s->wpos = keep;
    s->whist = keep;
    return GTT_OK;
}

static gtt_status inf_put(inf_state *s, uint8_t byte, gtt_error *err) {
    gtt_status st;

    s->win[s->wpos++] = byte;
    s->produced++;
    s->crc = gtt_crc32(s->crc, &byte, 1);
    if (s->wpos == INF_WIN) {
        st = inf_flush(s, err);
        if (st != GTT_OK) {
            return st;
        }
    }
    return GTT_OK;
}

static int inf_decode(inf_state *s, const inf_huffman *h) {
    int len;
    int code = 0;
    int first = 0;
    int index = 0;

    for (len = 1; len <= INF_MAXBITS; len++) {
        int count;
        if (inf_need(s, 1) != 0) {
            return -1;
        }
        code |= (int)inf_take(s, 1);
        count = h->count[len];
        if (code - count < first) {
            return h->symbol[index + (code - first)];
        }
        index += count;
        first += count;
        first <<= 1;
        code <<= 1;
    }
    return -1;
}

/* Returns 0 complete, negative over-subscribed, positive incomplete. */
static int inf_construct(inf_huffman *h, const short *length, int n) {
    int symbol;
    int len;
    int left;
    short offs[INF_MAXBITS + 1];

    for (len = 0; len <= INF_MAXBITS; len++) {
        h->count[len] = 0;
    }
    for (symbol = 0; symbol < n; symbol++) {
        h->count[length[symbol]]++;
    }
    if (h->count[0] == n) {
        return 0;
    }
    left = 1;
    for (len = 1; len <= INF_MAXBITS; len++) {
        left <<= 1;
        left -= h->count[len];
        if (left < 0) {
            return left;
        }
    }
    offs[1] = 0;
    for (len = 1; len < INF_MAXBITS; len++) {
        offs[len + 1] = (short)(offs[len] + h->count[len]);
    }
    for (symbol = 0; symbol < n; symbol++) {
        if (length[symbol] != 0) {
            h->symbol[offs[length[symbol]]++] = (short)symbol;
        }
    }
    return left;
}

static gtt_status inf_stored(inf_state *s, gtt_error *err) {
    uint32_t len;
    uint32_t nlen;
    uint32_t i;
    uint32_t byte;

    /* Discard the bits left in the current byte (stored blocks are aligned). */
    inf_take(s, s->bitcnt & 7);
    if (inf_bits(s, 16, &len) != 0 || inf_bits(s, 16, &nlen) != 0) {
        return inf_format(err, "truncated stored block header");
    }
    if ((len ^ 0xFFFFu) != nlen) {
        return inf_format(err, "stored block length does not match its "
                               "one's complement");
    }
    for (i = 0; i < len; i++) {
        gtt_status st;
        if (inf_bits(s, 8, &byte) != 0) {
            return inf_format(err, "truncated stored block");
        }
        st = inf_put(s, (uint8_t)byte, err);
        if (st != GTT_OK) {
            return st;
        }
    }
    return GTT_OK;
}

static gtt_status inf_codes(inf_state *s, const inf_huffman *lencode,
                            const inf_huffman *distcode, gtt_error *err) {
    static const short lens[29] = {3,  4,  5,  6,  7,  8,  9,  10, 11, 13,
                                   15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
                                   67, 83, 99, 115, 131, 163, 195, 227, 258};
    static const short lext[29] = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2,
                                   2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5,
                                   0};
    static const short dists[30] = {1,    2,    3,    4,    5,    7,    9,
                                    13,   17,   25,   33,   49,   65,   97,
                                    129,  193,  257,  385,  513,  769,  1025,
                                    1537, 2049, 3073, 4097, 6145, 8193, 12289,
                                    16385, 24577};
    static const short dext[30] = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5,
                                   6, 6, 7, 7, 8, 8, 9, 9, 10, 10, 11, 11,
                                   12, 12, 13, 13};
    int symbol;

    do {
        uint32_t extra;
        symbol = inf_decode(s, lencode);
        if (symbol < 0) {
            return inf_format(err, "invalid literal/length code");
        }
        if (symbol < 256) {
            gtt_status st = inf_put(s, (uint8_t)symbol, err);
            if (st != GTT_OK) {
                return st;
            }
            continue;
        }
        if (symbol > 256) {
            int index = symbol - 257;
            unsigned len;
            unsigned dist;
            unsigned i;
            if (index >= 29) {
                return inf_format(err, "invalid length symbol");
            }
            if (inf_bits(s, lext[index], &extra) != 0) {
                return inf_format(err, "truncated length bits");
            }
            len = (unsigned)lens[index] + extra;
            symbol = inf_decode(s, distcode);
            if (symbol < 0) {
                return inf_format(err, "invalid distance code");
            }
            if (symbol >= 30) {
                return inf_format(err, "invalid distance symbol");
            }
            if (inf_bits(s, dext[symbol], &extra) != 0) {
                return inf_format(err, "truncated distance bits");
            }
            dist = (unsigned)dists[symbol] + extra;
            if (dist > s->produced) {
                return inf_format(err, "distance reaches before the output");
            }
            if (dist > s->wpos) {
                /* Cannot happen while the history window is at least 32 KiB;
                 * guarding here keeps a corrupt stream from reading garbage. */
                return inf_format(err, "distance leaves the history window");
            }
            for (i = 0; i < len; i++) {
                uint8_t b;
                gtt_status st;
                if (dist > s->wpos) {
                    return inf_format(err, "distance leaves the history "
                                           "window");
                }
                b = s->win[s->wpos - dist];
                st = inf_put(s, b, err);
                if (st != GTT_OK) {
                    return st;
                }
            }
        }
    } while (symbol != 256);
    return GTT_OK;
}

static gtt_status inf_fixed(inf_state *s, gtt_error *err) {
    short lengths[INF_FIXLCODES];
    inf_huffman lencode;
    inf_huffman distcode;
    int symbol;

    for (symbol = 0; symbol < 144; symbol++) {
        lengths[symbol] = 8;
    }
    for (; symbol < 256; symbol++) {
        lengths[symbol] = 9;
    }
    for (; symbol < 280; symbol++) {
        lengths[symbol] = 7;
    }
    for (; symbol < INF_FIXLCODES; symbol++) {
        lengths[symbol] = 8;
    }
    inf_construct(&lencode, lengths, INF_FIXLCODES);
    for (symbol = 0; symbol < INF_MAXDCODES; symbol++) {
        lengths[symbol] = 5;
    }
    inf_construct(&distcode, lengths, INF_MAXDCODES);
    return inf_codes(s, &lencode, &distcode, err);
}

static gtt_status inf_dynamic(inf_state *s, gtt_error *err) {
    static const short order[19] = {16, 17, 18, 0, 8,  7, 9,  6, 10, 5,
                                    11, 4,  12, 3, 13, 2, 14, 1, 15};
    short lengths[INF_MAXCODES];
    short clens[19];
    inf_huffman lencode;
    inf_huffman distcode;
    inf_huffman clencode;
    int nlen;
    int ndist;
    int ncode;
    int index;
    int errcode;

    {
        uint32_t v;
        if (inf_bits(s, 5, &v) != 0) {
            return inf_format(err, "truncated dynamic block header");
        }
        nlen = (int)v + 257;
        if (inf_bits(s, 5, &v) != 0) {
            return inf_format(err, "truncated dynamic block header");
        }
        ndist = (int)v + 1;
        if (inf_bits(s, 4, &v) != 0) {
            return inf_format(err, "truncated dynamic block header");
        }
        ncode = (int)v + 4;
    }
    if (nlen > INF_MAXLCODES || ndist > INF_MAXDCODES) {
        return inf_format(err, "too many length or distance codes");
    }
    for (index = 0; index < ncode; index++) {
        uint32_t v;
        if (inf_bits(s, 3, &v) != 0) {
            return inf_format(err, "truncated code length table");
        }
        clens[order[index]] = (short)v;
    }
    for (; index < 19; index++) {
        clens[order[index]] = 0;
    }
    if (inf_construct(&clencode, clens, 19) != 0) {
        return inf_format(err, "code length code is incomplete");
    }
    index = 0;
    while (index < nlen + ndist) {
        int symbol = inf_decode(s, &clencode);
        int len = 0;
        if (symbol < 0) {
            return inf_format(err, "invalid code length symbol");
        }
        if (symbol < 16) {
            lengths[index++] = (short)symbol;
            continue;
        }
        if (symbol == 16) {
            uint32_t v;
            if (index == 0) {
                return inf_format(err, "repeat with no previous length");
            }
            len = lengths[index - 1];
            if (inf_bits(s, 2, &v) != 0) {
                return inf_format(err, "truncated repeat length");
            }
            symbol = 3 + (int)v;
        } else if (symbol == 17) {
            uint32_t v;
            if (inf_bits(s, 3, &v) != 0) {
                return inf_format(err, "truncated repeat length");
            }
            symbol = 3 + (int)v;
        } else {
            uint32_t v;
            if (inf_bits(s, 7, &v) != 0) {
                return inf_format(err, "truncated repeat length");
            }
            symbol = 11 + (int)v;
        }
        if (index + symbol > nlen + ndist) {
            return inf_format(err, "run-length repeat overruns the table");
        }
        while (symbol-- > 0) {
            lengths[index++] = (short)len;
        }
    }
    if (lengths[256] == 0) {
        return inf_format(err, "no end-of-block code");
    }
    errcode = inf_construct(&lencode, lengths, nlen);
    if (errcode != 0 &&
        (errcode < 0 || nlen != lencode.count[0] + lencode.count[1])) {
        return inf_format(err, "invalid literal/length code lengths");
    }
    errcode = inf_construct(&distcode, lengths + nlen, ndist);
    if (errcode != 0 &&
        (errcode < 0 || ndist != distcode.count[0] + distcode.count[1])) {
        return inf_format(err, "invalid distance code lengths");
    }
    return inf_codes(s, &lencode, &distcode, err);
}

gtt_status gtt_inflate_stream(gtt_stream *in, uint64_t in_len, gtt_stream *out,
                              uint64_t *out_written, uint32_t *out_crc,
                              uint64_t *in_consumed, gtt_error *err) {
    inf_state s;
    gtt_status st = GTT_OK;
    int last = 0;

    if (in == NULL || out == NULL) {
        return gtt_error_set(err, GTT_ERR_INVALID_ARGUMENT, -1,
                             "invalid DEFLATE arguments");
    }
    memset(&s, 0, sizeof(s));
    s.in = in;
    s.in_left = in_len;
    s.out = out;
    /* One allocation for both 64 KiB buffers keeps this to a single malloc. */
    s.ibuf = (uint8_t *)malloc(INF_IN + INF_WIN);
    if (s.ibuf == NULL) {
        return gtt_error_set(err, GTT_ERR_OUT_OF_MEMORY, -1, "out of memory");
    }
    s.win = s.ibuf + INF_IN;

    while (!last) {
        uint32_t hdr;
        uint32_t type;
        if (inf_bits(&s, 1, &hdr) != 0) {
            st = inf_format(err, "truncated block header");
            break;
        }
        last = (int)hdr;
        if (inf_bits(&s, 2, &type) != 0) {
            st = inf_format(err, "truncated block type");
            break;
        }
        if (type == 0) {
            st = inf_stored(&s, err);
        } else if (type == 1) {
            st = inf_fixed(&s, err);
        } else if (type == 2) {
            st = inf_dynamic(&s, err);
        } else {
            st = inf_format(err, "invalid block type");
        }
        if (st != GTT_OK) {
            break;
        }
    }
    if (st == GTT_OK) {
        st = inf_flush(&s, err);
    }
    if (st == GTT_OK) {
        if (out_written != NULL) {
            *out_written = s.produced;
        }
        if (out_crc != NULL) {
            *out_crc = s.crc;
        }
        if (in_consumed != NULL) {
            *in_consumed = in_len - s.in_left -
                           (uint64_t)(s.ilen - s.ipos);
        }
    }
    free(s.ibuf);
    return st;
}

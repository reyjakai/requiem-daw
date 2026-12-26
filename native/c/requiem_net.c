// RequiemDAW — Zero-Dependency Verified HTTPS Sound Pack Downloader,
// FIPS 180-4 SHA-256 Verifier, and Zip-Slip-Proof RFC 1951 ZIP Extractor.
// Security guarantees:
//   1. Strict HTTPS-only + host allowlist for curated catalog downloads.
//   2. Streaming SHA-256 verification BEFORE any byte is extracted (mismatches abort & delete .part).
//   3. Zero shell execution (WinHTTP on Windows, dlopen libcurl on Linux/macOS).
//   4. Zip-Slip path-traversal rejection + strict audio/patch extension allowlist + zip-bomb cap.

#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <ctype.h>

#ifdef _WIN32
#include <windows.h>
#include <winhttp.h>
#include <shellapi.h>
#include <direct.h>
#define MKDIR_P(p) _mkdir(p)
#define FSEEK64(fp, off, wh) _fseeki64((fp), (int64_t)(off), (wh))
#define FTELL64(fp) ((int64_t)_ftelli64((fp)))
#else
#include <pthread.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <dlfcn.h>
#define MKDIR_P(p) mkdir((p), 0755)
#define FSEEK64(fp, off, wh) fseeko((fp), (off_t)(off), (wh))
#define FTELL64(fp) ((int64_t)ftello((fp)))
#endif

// ============================================================================
// 1. Portable FIPS 180-4 SHA-256
// ============================================================================

typedef struct {
    uint32_t state[8];
    uint64_t bitlen;
    uint8_t  data[64];
    size_t   datalen;
} ReqSha256;

static const uint32_t SHA256_K[64] = {
    0x428a2f98u,0x71374491u,0xb5c0fbcfu,0xe9b5dba5u,0x3956c25bu,0x59f111f1u,0x923f82a4u,0xab1c5ed5u,
    0xd807aa98u,0x12835b01u,0x243185beu,0x550c7dc3u,0x72be5d74u,0x80deb1feu,0x9bdc06a7u,0xc19bf174u,
    0xe49b69c1u,0xefbe4786u,0x0fc19dc6u,0x240ca1ccu,0x2de92c6fu,0x4a7484aau,0x5cb0a9dcu,0x76f988dau,
    0x983e5152u,0xa831c66du,0xb00327c8u,0xbf597fc7u,0xc6e00bf3u,0xd5a79147u,0x06ca6351u,0x14292967u,
    0x27b70a85u,0x2e1b2138u,0x4d2c6dfcu,0x53380d13u,0x650a7354u,0x766a0abbu,0x81c2c92eu,0x92722c85u,
    0xa2bfe8a1u,0xa81a664bu,0xc24b8b70u,0xc76c51a3u,0xd192e819u,0xd6990624u,0xf40e3585u,0x106aa070u,
    0x19a4c116u,0x1e376c08u,0x2748774cu,0x34b0bcb5u,0x391c0cb3u,0x4ed8aa4au,0x5b9cca4fu,0x682e6ff3u,
    0x748f82eeu,0x78a5636fu,0x84c87814u,0x8cc70208u,0x90befffau,0xa4506cebu,0xbef9a3f7u,0xc67178f2u
};

static inline uint32_t rotr32(uint32_t x, uint32_t n) { return (x >> n) | (x << (32u - n)); }

static void sha256_transform(ReqSha256 *ctx, const uint8_t blk[64]) {
    uint32_t m[64];
    for (int i = 0; i < 16; i++) {
        m[i] = ((uint32_t)blk[i*4] << 24) | ((uint32_t)blk[i*4+1] << 16) |
               ((uint32_t)blk[i*4+2] << 8) | (uint32_t)blk[i*4+3];
    }
    for (int i = 16; i < 64; i++) {
        uint32_t s0 = rotr32(m[i-15], 7) ^ rotr32(m[i-15], 18) ^ (m[i-15] >> 3);
        uint32_t s1 = rotr32(m[i-2], 17) ^ rotr32(m[i-2], 19) ^ (m[i-2] >> 10);
        m[i] = m[i-16] + s0 + m[i-7] + s1;
    }
    uint32_t a=ctx->state[0], b=ctx->state[1], c=ctx->state[2], d=ctx->state[3];
    uint32_t e=ctx->state[4], f=ctx->state[5], g=ctx->state[6], h=ctx->state[7];
    for (int i = 0; i < 64; i++) {
        uint32_t S1 = rotr32(e, 6) ^ rotr32(e, 11) ^ rotr32(e, 25);
        uint32_t ch = (e & f) ^ ((~e) & g);
        uint32_t t1 = h + S1 + ch + SHA256_K[i] + m[i];
        uint32_t S0 = rotr32(a, 2) ^ rotr32(a, 13) ^ rotr32(a, 22);
        uint32_t maj = (a & b) ^ (a & c) ^ (b & c);
        uint32_t t2 = S0 + maj;
        h = g; g = f; f = e; e = d + t1;
        d = c; c = b; b = a; a = t1 + t2;
    }
    ctx->state[0]+=a; ctx->state[1]+=b; ctx->state[2]+=c; ctx->state[3]+=d;
    ctx->state[4]+=e; ctx->state[5]+=f; ctx->state[6]+=g; ctx->state[7]+=h;
}

static void sha256_init(ReqSha256 *ctx) {
    ctx->datalen = 0;
    ctx->bitlen = 0;
    ctx->state[0]=0x6a09e667u; ctx->state[1]=0xbb67ae85u; ctx->state[2]=0x3c6ef372u; ctx->state[3]=0xa54ff53au;
    ctx->state[4]=0x510e527fu; ctx->state[5]=0x9b05688cu; ctx->state[6]=0x1f83d9abu; ctx->state[7]=0x5be0cd19u;
}

static void sha256_update(ReqSha256 *ctx, const uint8_t *data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        ctx->data[ctx->datalen++] = data[i];
        if (ctx->datalen == 64) {
            sha256_transform(ctx, ctx->data);
            ctx->bitlen += 512;
            ctx->datalen = 0;
        }
    }
}

static void sha256_final_hex(ReqSha256 *ctx, char out_hex[65]) {
    size_t i = ctx->datalen;
    ctx->bitlen += (uint64_t)ctx->datalen * 8u;
    ctx->data[i++] = 0x80;
    if (i > 56) {
        while (i < 64) ctx->data[i++] = 0;
        sha256_transform(ctx, ctx->data);
        i = 0;
    }
    while (i < 56) ctx->data[i++] = 0;
    for (int j = 0; j < 8; j++) ctx->data[63 - j] = (uint8_t)(ctx->bitlen >> (j * 8));
    sha256_transform(ctx, ctx->data);
    static const char HEX[] = "0123456789abcdef";
    for (int j = 0; j < 8; j++) {
        uint32_t w = ctx->state[j];
        for (int b = 0; b < 4; b++) {
            uint8_t v = (uint8_t)((w >> ((3 - b) * 8)) & 0xFFu);
            out_hex[j * 8 + b * 2]     = HEX[v >> 4];
            out_hex[j * 8 + b * 2 + 1] = HEX[v & 0x0Fu];
        }
    }
    out_hex[64] = '\0';
}

static int const_time_hex_eq(const char *a, const char *b) {
    if (!a || !b) return 0;
    if (strlen(a) != 64 || strlen(b) != 64) return 0;
    unsigned char diff = 0;
    for (int i = 0; i < 64; i++) {
        diff |= (unsigned char)(tolower((unsigned char)a[i]) ^ tolower((unsigned char)b[i]));
    }
    return diff == 0;
}

// ============================================================================
// 2. Compact Zero-Dependency RFC 1951 Inflate + Safe ZIP Extractor
// ============================================================================

typedef struct {
    const uint8_t *src;
    size_t len;
    size_t pos;
    uint32_t bitbuf;
    int bitcnt;
} BitReader;

static uint32_t br_bits(BitReader *br, int n) {
    while (br->bitcnt < n) {
        uint8_t b = (br->pos < br->len) ? br->src[br->pos++] : 0;
        br->bitbuf |= ((uint32_t)b) << br->bitcnt;
        br->bitcnt += 8;
    }
    uint32_t v = br->bitbuf & ((1u << n) - 1u);
    br->bitbuf >>= n;
    br->bitcnt -= n;
    return v;
}

typedef struct {
    uint16_t count[16];
    uint16_t symbol[288];
} HuffTable;

static int huff_build(HuffTable *t, const uint8_t *lengths, int num) {
    memset(t->count, 0, sizeof(t->count));
    for (int i = 0; i < num; i++) {
        if (lengths[i] > 15) return 0;
        t->count[lengths[i]]++;
    }
    t->count[0] = 0;
    uint16_t offs[16];
    offs[1] = 0;
    for (int i = 1; i < 15; i++) offs[i + 1] = (uint16_t)(offs[i] + t->count[i]);
    for (int i = 0; i < num; i++) {
        if (lengths[i] != 0) t->symbol[offs[lengths[i]]++] = (uint16_t)i;
    }
    return 1;
}

static int huff_decode(BitReader *br, const HuffTable *t) {
    int code = 0, first = 0, index = 0;
    for (int len = 1; len <= 15; len++) {
        code |= (int)br_bits(br, 1);
        int cnt = t->count[len];
        if (code - cnt < first) return t->symbol[index + (code - first)];
        index += cnt;
        first = (first + cnt) << 1;
        code <<= 1;
    }
    return -1;
}

static int inflate_raw(const uint8_t *in, size_t in_len, uint8_t *out, size_t out_cap, size_t *out_written) {
    static const uint16_t LEN_BASE[29] = {3,4,5,6,7,8,9,10,11,13,15,17,19,23,27,31,35,43,51,59,67,83,99,115,131,163,195,227,258};
    static const uint8_t  LEN_EXT[29]  = {0,0,0,0,0,0,0,0,1,1,1,1,2,2,2,2,3,3,3,3,4,4,4,4,5,5,5,5,0};
    static const uint16_t DST_BASE[30] = {1,2,3,4,5,7,9,13,17,25,33,49,65,97,129,193,257,385,513,769,1025,1537,2049,3073,4097,6145,8193,12289,16385,24577};
    static const uint8_t  DST_EXT[30]  = {0,0,0,0,1,1,2,2,3,3,4,4,5,5,6,6,7,7,8,8,9,9,10,10,11,11,12,12,13,13};
    static const uint8_t  CL_ORD[19]   = {16,17,18,0,8,7,9,6,10,5,11,4,12,3,13,2,14,1,15};

    BitReader br = { in, in_len, 0, 0, 0 };
    size_t op = 0;
    int bfinal = 0;
    while (!bfinal) {
        bfinal = (int)br_bits(&br, 1);
        int btype = (int)br_bits(&br, 2);
        if (btype == 0) {
            if (br.bitcnt >= 8) {
                size_t extra_bytes = (size_t)(br.bitcnt / 8);
                if (br.pos >= extra_bytes) br.pos -= extra_bytes;
            }
            br.bitbuf = 0; br.bitcnt = 0;
            if (br.pos + 4 > br.len) return 0;
            uint16_t l  = (uint16_t)(br.src[br.pos] | (br.src[br.pos+1] << 8));
            uint16_t nl = (uint16_t)(br.src[br.pos+2] | (br.src[br.pos+3] << 8));
            if ((uint16_t)(l ^ nl) != 0xFFFFu) return 0;
            br.pos += 4;
            if (br.pos + l > br.len || op + l > out_cap) return 0;
            memcpy(out + op, br.src + br.pos, l);
            br.pos += l; op += l;
        } else if (btype == 1 || btype == 2) {
            HuffTable lit_t, dst_t;
            uint8_t lens[320];
            if (btype == 1) {
                for (int i = 0; i <= 143; i++) lens[i] = 8;
                for (int i = 144; i <= 255; i++) lens[i] = 9;
                for (int i = 256; i <= 279; i++) lens[i] = 7;
                for (int i = 280; i <= 287; i++) lens[i] = 8;
                huff_build(&lit_t, lens, 288);
                for (int i = 0; i < 32; i++) lens[i] = 5;
                huff_build(&dst_t, lens, 32);
            } else {
                int hlit  = (int)br_bits(&br, 5) + 257;
                int hdist = (int)br_bits(&br, 5) + 1;
                int hclen = (int)br_bits(&br, 4) + 4;
                if (hlit > 286 || hdist > 30) return 0;
                uint8_t cl[19]; memset(cl, 0, sizeof(cl));
                for (int i = 0; i < hclen; i++) cl[CL_ORD[i]] = (uint8_t)br_bits(&br, 3);
                HuffTable cl_t;
                if (!huff_build(&cl_t, cl, 19)) return 0;
                int tot = hlit + hdist, idx = 0;
                while (idx < tot) {
                    int sym = huff_decode(&br, &cl_t);
                    if (sym < 0) return 0;
                    if (sym < 16) {
                        lens[idx++] = (uint8_t)sym;
                    } else if (sym == 16) {
                        if (idx == 0) return 0;
                        int rep = (int)br_bits(&br, 2) + 3;
                        uint8_t prev = lens[idx - 1];
                        while (rep-- > 0 && idx < tot) lens[idx++] = prev;
                    } else if (sym == 17) {
                        int rep = (int)br_bits(&br, 3) + 3;
                        while (rep-- > 0 && idx < tot) lens[idx++] = 0;
                    } else {
                        int rep = (int)br_bits(&br, 7) + 11;
                        while (rep-- > 0 && idx < tot) lens[idx++] = 0;
                    }
                }
                if (!huff_build(&lit_t, lens, hlit)) return 0;
                if (!huff_build(&dst_t, lens + hlit, hdist)) return 0;
            }
            for (;;) {
                int sym = huff_decode(&br, &lit_t);
                if (sym < 0) return 0;
                if (sym < 256) {
                    if (op >= out_cap) return 0;
                    out[op++] = (uint8_t)sym;
                } else if (sym == 256) {
                    break;
                } else {
                    int li = sym - 257;
                    if (li >= 29) return 0;
                    size_t length = LEN_BASE[li] + br_bits(&br, LEN_EXT[li]);
                    int di = huff_decode(&br, &dst_t);
                    if (di < 0 || di >= 30) return 0;
                    size_t dist = DST_BASE[di] + br_bits(&br, DST_EXT[di]);
                    if (dist == 0 || dist > op || op + length > out_cap) return 0;
                    for (size_t k = 0; k < length; k++) {
                        out[op] = out[op - dist];
                        op++;
                    }
                }
            }
        } else {
            return 0;
        }
    }
    *out_written = op;
    return 1;
}

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | (p[1] << 8)); }
static uint32_t rd32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static void mkdirs_for_path(const char *filepath) {
    char tmp[1024];
    size_t n = strlen(filepath);
    if (n >= sizeof(tmp)) return;
    memcpy(tmp, filepath, n + 1);
    for (size_t i = 1; i < n; i++) {
        if (tmp[i] == '/' || tmp[i] == '\\') {
            char sav = tmp[i];
            if (i == 2 && tmp[1] == ':') continue;
            tmp[i] = '\0';
            MKDIR_P(tmp);
            tmp[i] = sav;
        }
    }
}

// Strict Zip-Slip & Audio/Patch Extension Allowlist Check!
static int is_safe_pack_entry(const char *rel_name) {
    if (!rel_name || !rel_name[0]) return 0;
    size_t len = strlen(rel_name);
    if (len > 240) return 0;
    if (rel_name[0] == '/' || rel_name[0] == '\\') return 0;
    for (size_t i = 0; i < len; i++) {
        unsigned char c = (unsigned char)rel_name[i];
        // Reject control chars, drive colons, backslashes, and parent-dir traversal!
        if (c < 32 || c == ':' || c == '\\') return 0;
        if (c == '.' && i + 1 < len && rel_name[i+1] == '.') return 0;
    }
    if (rel_name[len - 1] == '/') return 0; // directory entry
    // Check extension allowlist (case-insensitive)
    const char *dot = strrchr(rel_name, '.');
    const char *slash = strrchr(rel_name, '/');
    const char *base = slash ? (slash + 1) : rel_name;
    // Allow exact plain LICENSE / README filenames without extension
    if (!dot || (slash && dot < slash)) {
        char up[64];
        size_t bl = strlen(base);
        if (bl >= sizeof(up)) return 0;
        for (size_t i = 0; i <= bl; i++) up[i] = (char)toupper((unsigned char)base[i]);
        return (strcmp(up, "LICENSE") == 0 || strcmp(up, "COPYING") == 0 || strcmp(up, "README") == 0);
    }
    char ext[16];
    size_t el = strlen(dot);
    if (el >= sizeof(ext)) return 0;
    for (size_t i = 0; i <= el; i++) ext[i] = (char)tolower((unsigned char)dot[i]);
    return (
        strcmp(ext, ".sfz") == 0 ||
        strcmp(ext, ".sfzh") == 0 ||
        strcmp(ext, ".wav") == 0 ||
        strcmp(ext, ".flac") == 0 ||
        strcmp(ext, ".ogg") == 0 ||
        strcmp(ext, ".nam") == 0 ||
        strcmp(ext, ".prismkit") == 0 ||
        strcmp(ext, ".requiemkit") == 0 ||
        strcmp(ext, ".txt") == 0 ||
        strcmp(ext, ".md") == 0
    );
}

static int extract_zip_safely(const char *zip_path, const char *dest_dir, int *out_files) {
    FILE *fp = fopen(zip_path, "rb");
    if (!fp) return 0;
    if (FSEEK64(fp, 0, SEEK_END) != 0) { fclose(fp); return 0; }
    int64_t fsz_s = FTELL64(fp);
    if (FSEEK64(fp, 0, SEEK_SET) != 0) { fclose(fp); return 0; }
    if (fsz_s < 22 || fsz_s > (int64_t)(600ULL * 1024ULL * 1024ULL)) { fclose(fp); return 0; }
    uint64_t ufsz = (uint64_t)fsz_s;

    // Locate EOCD record within last 65557 bytes
    uint64_t tail_len = ufsz < 65557ULL ? ufsz : 65557ULL;
    uint8_t *tail = (uint8_t *)malloc((size_t)tail_len);
    if (!tail) { fclose(fp); return 0; }
    if (FSEEK64(fp, (int64_t)(ufsz - tail_len), SEEK_SET) != 0 ||
        fread(tail, 1, (size_t)tail_len, fp) != (size_t)tail_len) {
        free(tail); fclose(fp); return 0;
    }
    int64_t eocd = -1;
    for (int64_t i = (int64_t)tail_len - 22; i >= 0; i--) {
        if (rd32(tail + i) == 0x06054b50u) { eocd = i; break; }
    }
    if (eocd < 0) { free(tail); fclose(fp); return 0; }
    uint16_t num_entries = rd16(tail + eocd + 10);
    uint64_t cd_size     = (uint64_t)rd32(tail + eocd + 12);
    uint64_t cd_off      = (uint64_t)rd32(tail + eocd + 16);
    free(tail);

    if (num_entries == 0 || num_entries > 4000 || cd_off > ufsz || cd_size > ufsz - cd_off || cd_size > 64ULL * 1024ULL * 1024ULL) {
        fclose(fp); return 0;
    }
    uint8_t *cd = (uint8_t *)malloc((size_t)cd_size);
    if (!cd) { fclose(fp); return 0; }
    if (FSEEK64(fp, (int64_t)cd_off, SEEK_SET) != 0 ||
        fread(cd, 1, (size_t)cd_size, fp) != (size_t)cd_size) {
        free(cd); fclose(fp); return 0;
    }

    uint64_t total_uncomp = 0;
    const uint64_t MAX_TOTAL = 600ULL * 1024ULL * 1024ULL;
    int extracted = 0;
    size_t pos = 0;

    for (uint16_t ei = 0; ei < num_entries && pos + 46 <= cd_size; ei++) {
        if (rd32(cd + pos) != 0x02014b50u) break;
        uint16_t method  = rd16(cd + pos + 10);
        uint64_t comp_sz = (uint64_t)rd32(cd + pos + 20);
        uint64_t uncp_sz = (uint64_t)rd32(cd + pos + 24);
        uint16_t fn_len  = rd16(cd + pos + 28);
        uint16_t ex_len  = rd16(cd + pos + 30);
        uint16_t cm_len  = rd16(cd + pos + 32);
        uint64_t lfh_off = (uint64_t)rd32(cd + pos + 42);
        if (pos + 46 + fn_len > cd_size) break;

        char rel[260];
        if (fn_len < sizeof(rel)) {
            memcpy(rel, cd + pos + 46, fn_len);
            rel[fn_len] = '\0';
            // Strip leading GitHub top-level repo-commit/ directory so packs land cleanly inside dest_dir!
            const char *clean = rel;
            const char *first_sl = strchr(rel, '/');
            if (first_sl && first_sl[1] != '\0') clean = first_sl + 1;

            int sizes_ok = (uncp_sz <= 128ULL * 1024ULL * 1024ULL) &&
                           (comp_sz <= ufsz) &&
                           (method != 0 || comp_sz == uncp_sz);
            if (is_safe_pack_entry(clean) && (method == 0 || method == 8) && sizes_ok && lfh_off + 30ULL <= ufsz) {
                if (total_uncomp + uncp_sz > MAX_TOTAL) { free(cd); fclose(fp); return 0; }
                uint8_t lfh[30];
                if (FSEEK64(fp, (int64_t)lfh_off, SEEK_SET) == 0 &&
                    fread(lfh, 1, 30, fp) == 30 && rd32(lfh) == 0x04034b50u) {
                    uint64_t l_fn = (uint64_t)rd16(lfh + 26);
                    uint64_t l_ex = (uint64_t)rd16(lfh + 28);
                    uint64_t data_off = lfh_off + 30ULL + l_fn + l_ex;
                    if (data_off <= ufsz && comp_sz <= ufsz - data_off &&
                        FSEEK64(fp, (int64_t)data_off, SEEK_SET) == 0) {
                        uint8_t *cbuf = (uint8_t *)malloc(comp_sz > 0 ? (size_t)comp_sz : 1);
                        if (cbuf && (comp_sz == 0 || fread(cbuf, 1, (size_t)comp_sz, fp) == (size_t)comp_sz)) {
                            uint8_t *ubuf = NULL;
                            size_t ulen = 0;
                            int ok = 0;
                            if (method == 0) {
                                ubuf = cbuf; ulen = (size_t)comp_sz; ok = 1;
                            } else {
                                ubuf = (uint8_t *)malloc(uncp_sz > 0 ? (size_t)uncp_sz : 1);
                                if (ubuf && inflate_raw(cbuf, (size_t)comp_sz, ubuf, (size_t)uncp_sz, &ulen) && ulen == (size_t)uncp_sz) {
                                    ok = 1;
                                }
                            }
                            if (ok) {
                                char full_out[1024];
                                int pn = snprintf(full_out, sizeof(full_out), "%s/%s", dest_dir, clean);
                                if (pn > 0 && (size_t)pn < sizeof(full_out)) {
                                    mkdirs_for_path(full_out);
                                    FILE *of = fopen(full_out, "wb");
                                    if (of) {
                                        if (ulen == 0 || fwrite(ubuf, 1, ulen, of) == ulen) {
                                            total_uncomp += ulen;
                                            extracted++;
                                        }
                                        fclose(of);
                                    }
                                }
                            }
                            if (method != 0) free(ubuf);
                        }
                        free(cbuf);
                    }
                }
            }
        }
        pos += 46 + fn_len + ex_len + cm_len;
    }

    free(cd);
    fclose(fp);
    if (out_files) *out_files = extracted;
    return extracted > 0;
}

// ============================================================================
// 3. Background Verified HTTPS Downloader (WinHTTP on Windows / libcurl on Unix)
// ============================================================================

typedef struct {
    volatile int status; // 0=idle, 1=downloading, 2=verifying, 3=extracting, 4=done, -1=net_err, -2=hash_mismatch, -3=extract_err
    volatile int progress_pct;
    char url[512];
    char dest_dir[512];
    char expected_sha256[80];
    char msg[256];
} PackJob;

static PackJob g_job = {0};

static int is_allowed_https_url(const char *url) {
    if (!url || strncmp(url, "https://", 8) != 0) return 0;
    const char *host = url + 8;
    return (
        strncmp(host, "codeload.github.com/", 20) == 0 ||
        strncmp(host, "github.com/", 11) == 0 ||
        strncmp(host, "raw.githubusercontent.com/", 26) == 0 ||
        strncmp(host, "objects.githubusercontent.com/", 30) == 0
    );
}

#ifdef _WIN32
static int download_https_to_file(const char *url, const char *part_path, ReqSha256 *sha) {
    WCHAR wurl[512];
    int wn = MultiByteToWideChar(CP_UTF8, 0, url, -1, wurl, 512);
    if (wn <= 0) return 0;

    URL_COMPONENTS uc;
    memset(&uc, 0, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    WCHAR host[256] = {0};
    WCHAR path[512] = {0};
    uc.lpszHostName = host; uc.dwHostNameLength = 255;
    uc.lpszUrlPath  = path; uc.dwUrlPathLength  = 511;
    if (!WinHttpCrackUrl(wurl, 0, 0, &uc)) return 0;
    if (uc.nScheme != INTERNET_SCHEME_HTTPS) return 0;

    HINTERNET hSess = WinHttpOpen(L"RequiemDAW/1.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, NULL, NULL, 0);
    if (!hSess) return 0;
    DWORD tls = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_3;
    WinHttpSetOption(hSess, WINHTTP_OPTION_SECURE_PROTOCOLS, &tls, sizeof(tls));

    HINTERNET hConn = WinHttpConnect(hSess, host, uc.nPort ? uc.nPort : INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!hConn) { WinHttpCloseHandle(hSess); return 0; }
    HINTERNET hReq = WinHttpOpenRequest(hConn, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!hReq) { WinHttpCloseHandle(hConn); WinHttpCloseHandle(hSess); return 0; }
    DWORD redir_pol = WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(hReq, WINHTTP_OPTION_REDIRECT_POLICY, &redir_pol, sizeof(redir_pol));

    const uint64_t MAX_DL_BYTES = 512ULL * 1024ULL * 1024ULL;
    int ok = 0;
    if (WinHttpSendRequest(hReq, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) &&
        WinHttpReceiveResponse(hReq, NULL)) {
        DWORD status_code = 0, sc_sz = sizeof(status_code);
        WinHttpQueryHeaders(hReq, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status_code, &sc_sz, WINHTTP_NO_HEADER_INDEX);
        if (status_code == 200) {
            WCHAR cl_buf[64] = {0}; DWORD cl_sz = sizeof(cl_buf);
            uint64_t total_len = 0;
            if (WinHttpQueryHeaders(hReq, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, cl_buf, &cl_sz, WINHTTP_NO_HEADER_INDEX)) {
                total_len = (uint64_t)_wcstoui64(cl_buf, NULL, 10);
            }
            if (total_len <= MAX_DL_BYTES) {
            FILE *fp = fopen(part_path, "wb");
            if (fp) {
                uint8_t buf[65536];
                uint64_t got = 0;
                ok = 1;
                for (;;) {
                    DWORD avail = 0;
                    if (!WinHttpQueryDataAvailable(hReq, &avail)) { ok = 0; break; }
                    if (avail == 0) break;
                    while (avail > 0) {
                        DWORD want = avail > sizeof(buf) ? (DWORD)sizeof(buf) : avail;
                        DWORD rd = 0;
                        if (!WinHttpReadData(hReq, buf, want, &rd) || rd == 0) { ok = 0; break; }
                        if (got + rd > MAX_DL_BYTES || fwrite(buf, 1, rd, fp) != rd) { ok = 0; break; }
                        sha256_update(sha, buf, rd);
                        got += rd;
                        avail -= rd;
                        if (total_len > 0) {
                            int pct = (int)((got * 100ULL) / total_len);
                            g_job.progress_pct = pct > 99 ? 99 : pct;
                        } else {
                            g_job.progress_pct = (int)((got / (1024ULL * 1024ULL)) % 95);
                        }
                    }
                    if (!ok) break;
                }
                fclose(fp);
                if (got == 0) ok = 0;
            }
            }
        }
    }
    WinHttpCloseHandle(hReq);
    WinHttpCloseHandle(hConn);
    WinHttpCloseHandle(hSess);
    return ok;
}

static DWORD WINAPI pack_worker_proc(LPVOID unused) {
    (void)unused;
    char part_path[640];
    snprintf(part_path, sizeof(part_path), "%s/.requiem_pack.part", g_job.dest_dir);
    mkdirs_for_path(part_path);

    ReqSha256 sha;
    sha256_init(&sha);
    g_job.status = 1;
    g_job.progress_pct = 0;
    snprintf(g_job.msg, sizeof(g_job.msg), "Downloading over verified HTTPS...");

    if (!download_https_to_file(g_job.url, part_path, &sha)) {
        remove(part_path);
        snprintf(g_job.msg, sizeof(g_job.msg), "HTTPS download failed (check connection)");
        g_job.status = -1;
        return 0;
    }

    g_job.status = 2;
    g_job.progress_pct = 100;
    snprintf(g_job.msg, sizeof(g_job.msg), "Verifying SHA-256 checksum...");
    char got_hex[65];
    sha256_final_hex(&sha, got_hex);

    if (!const_time_hex_eq(got_hex, g_job.expected_sha256)) {
        remove(part_path);
        snprintf(g_job.msg, sizeof(g_job.msg), "BLOCKED: SHA-256 mismatch! Got %.12s...", got_hex);
        g_job.status = -2;
        return 0;
    }

    g_job.status = 3;
    snprintf(g_job.msg, sizeof(g_job.msg), "SHA-256 OK! Extracting safe audio files...");
    int n_files = 0;
    int ex_ok = extract_zip_safely(part_path, g_job.dest_dir, &n_files);
    remove(part_path);
    if (!ex_ok) {
        snprintf(g_job.msg, sizeof(g_job.msg), "Archive extraction failed or no safe audio files");
        g_job.status = -3;
        return 0;
    }

    snprintf(g_job.msg, sizeof(g_job.msg), "Verified SHA-256 & installed (%d files)!", n_files);
    g_job.status = 4;
    return 0;
}
#else
typedef struct { FILE *fp; ReqSha256 *sha; uint64_t got; int failed; } CurlCtx;
static size_t curl_write_cb(void *ptr, size_t sz, size_t nm, void *ud) {
    CurlCtx *c = (CurlCtx *)ud;
    size_t n = sz * nm;
    if (c->failed || c->got + n > 512ULL * 1024ULL * 1024ULL || fwrite(ptr, 1, n, c->fp) != n) {
        c->failed = 1;
        return 0;
    }
    sha256_update(c->sha, (const uint8_t *)ptr, n);
    c->got += n;
    g_job.progress_pct = (int)((c->got / (1024ULL * 1024ULL)) % 95);
    return n;
}

static void *pack_worker_unix(void *unused) {
    (void)unused;
    char part_path[640];
    snprintf(part_path, sizeof(part_path), "%s/.requiem_pack.part", g_job.dest_dir);
    mkdirs_for_path(part_path);

    void *lib = dlopen("libcurl.so.4", RTLD_LAZY);
    if (!lib) lib = dlopen("libcurl.dylib", RTLD_LAZY);
    if (!lib) {
        snprintf(g_job.msg, sizeof(g_job.msg), "libcurl not found (use Open Official Site)");
        g_job.status = -1;
        return NULL;
    }
    typedef void *(*fn_init)(void);
    typedef int (*fn_setopt)(void *, int, ...);
    typedef int (*fn_perform)(void *);
    typedef void (*fn_cleanup)(void *);
    fn_init p_init = (fn_init)dlsym(lib, "curl_easy_init");
    fn_setopt p_opt = (fn_setopt)dlsym(lib, "curl_easy_setopt");
    fn_perform p_perf = (fn_perform)dlsym(lib, "curl_easy_perform");
    fn_cleanup p_clean = (fn_cleanup)dlsym(lib, "curl_easy_cleanup");
    if (!p_init || !p_opt || !p_perf || !p_clean) {
        dlclose(lib);
        g_job.status = -1;
        return NULL;
    }

    FILE *fp = fopen(part_path, "wb");
    if (!fp) { dlclose(lib); g_job.status = -1; return NULL; }
    ReqSha256 sha; sha256_init(&sha);
    CurlCtx cctx = { fp, &sha, 0, 0 };
    void *curl = p_init();
    if (!curl) { fclose(fp); remove(part_path); dlclose(lib); g_job.status = -1; return NULL; }
    g_job.status = 1;
    // CURLOPT_URL=10002, FOLLOWLOCATION=52 (disabled!), WRITEFUNCTION=20011, WRITEDATA=10001, SSL_VERIFYPEER=64, USERAGENT=10018
    p_opt(curl, 10002, g_job.url);
    p_opt(curl, 52, 0L);
    p_opt(curl, 64, 1L);
    p_opt(curl, 10018, "RequiemDAW/1.0");
    p_opt(curl, 20011, curl_write_cb);
    p_opt(curl, 10001, &cctx);
    int res = p_perf(curl);
    p_clean(curl);
    fclose(fp);
    dlclose(lib);

    if (res != 0 || cctx.failed || cctx.got == 0) {
        remove(part_path);
        snprintf(g_job.msg, sizeof(g_job.msg), "HTTPS download failed");
        g_job.status = -1;
        return NULL;
    }

    g_job.status = 2;
    char got_hex[65]; sha256_final_hex(&sha, got_hex);
    if (!const_time_hex_eq(got_hex, g_job.expected_sha256)) {
        remove(part_path);
        snprintf(g_job.msg, sizeof(g_job.msg), "BLOCKED: SHA-256 mismatch! Got %.12s...", got_hex);
        g_job.status = -2;
        return NULL;
    }
    g_job.status = 3;
    int n_files = 0;
    int ex_ok = extract_zip_safely(part_path, g_job.dest_dir, &n_files);
    remove(part_path);
    if (!ex_ok) { g_job.status = -3; return NULL; }
    snprintf(g_job.msg, sizeof(g_job.msg), "Verified SHA-256 & installed (%d files)!", n_files);
    g_job.status = 4;
    return NULL;
}
#endif

// ============================================================================
// 4. Public C23 FFI Entry Points (`req_pack_*`, `req_open_url`, `req_sha256_file`)
// ============================================================================

int32_t req_pack_start_download(
    const uint8_t *url, size_t url_len,
    const uint8_t *dest, size_t dest_len,
    const uint8_t *sha_hex, size_t sha_len
) {
    if (g_job.status == 1 || g_job.status == 2 || g_job.status == 3) return 0; // busy
    if (!url || url_len == 0 || url_len >= sizeof(g_job.url)) return 0;
    if (!dest || dest_len == 0 || dest_len >= sizeof(g_job.dest_dir)) return 0;
    if (!sha_hex || sha_len != 64) return 0;

    memcpy(g_job.url, url, url_len); g_job.url[url_len] = '\0';
    memcpy(g_job.dest_dir, dest, dest_len); g_job.dest_dir[dest_len] = '\0';
    memcpy(g_job.expected_sha256, sha_hex, 64); g_job.expected_sha256[64] = '\0';

    if (!is_allowed_https_url(g_job.url)) {
        snprintf(g_job.msg, sizeof(g_job.msg), "Blocked: URL not in verified HTTPS allowlist");
        g_job.status = -1;
        return 0;
    }

    g_job.progress_pct = 0;
    g_job.status = 1;
#ifdef _WIN32
    HANDLE th = CreateThread(NULL, 0, pack_worker_proc, NULL, 0, NULL);
    if (!th) { g_job.status = -1; return 0; }
    CloseHandle(th);
#else
    pthread_t th;
    if (pthread_create(&th, NULL, pack_worker_unix, NULL) != 0) { g_job.status = -1; return 0; }
    pthread_detach(th);
#endif
    return 1;
}

int32_t req_pack_poll_status(int32_t *out_pct, size_t out_pct_len, uint8_t *out_msg, size_t out_msg_cap) {
    if (out_pct && out_pct_len > 0) *out_pct = g_job.progress_pct;
    if (out_msg && out_msg_cap > 1) {
        size_t n = strlen(g_job.msg);
        if (n >= out_msg_cap) n = out_msg_cap - 1;
        memcpy(out_msg, g_job.msg, n);
        out_msg[n] = '\0';
    }
    return g_job.status;
}

void req_pack_reset_status(void) {
    if (g_job.status != 1 && g_job.status != 2 && g_job.status != 3) {
        g_job.status = 0;
        g_job.progress_pct = 0;
        g_job.msg[0] = '\0';
    }
}

int32_t req_open_url(const uint8_t *url, size_t url_len) {
    if (!url || url_len < 12 || url_len > 2040) return 0;
    char u[2048];
    memcpy(u, url, url_len);
    u[url_len] = '\0';
    if (strncmp(u, "https://", 8) != 0) return 0; // strictly https only!
    for (size_t i = 0; i < url_len; i++) {
        unsigned char c = (unsigned char)u[i];
        if (c < 33 || c == '"' || c == '\'' || c == '`' || c == '|' || c == ';') return 0;
    }
#ifdef _WIN32
    WCHAR wu[2048];
    if (MultiByteToWideChar(CP_UTF8, 0, u, -1, wu, 2048) <= 0) return 0;
    HINSTANCE r = ShellExecuteW(NULL, L"open", wu, NULL, NULL, SW_SHOWNORMAL);
    return ((intptr_t)r > 32) ? 1 : 0;
#elif defined(__APPLE__)
    pid_t pid = fork();
    if (pid == 0) {
        if (fork() == 0) { execlp("open", "open", u, (char *)NULL); _exit(1); }
        _exit(0);
    }
    if (pid > 0) waitpid(pid, NULL, 0);
    return 1;
#else
    pid_t pid = fork();
    if (pid == 0) {
        if (fork() == 0) { execlp("xdg-open", "xdg-open", u, (char *)NULL); _exit(1); }
        _exit(0);
    }
    if (pid > 0) waitpid(pid, NULL, 0);
    return 1;
#endif
}

int32_t req_sha256_file(const uint8_t *path, size_t path_len, uint8_t *out_hex, size_t out_cap) {
    if (!path || path_len == 0 || path_len > 1000 || !out_hex || out_cap < 64) return 0;
    char p[1024];
    memcpy(p, path, path_len); p[path_len] = '\0';
    FILE *fp = fopen(p, "rb");
    if (!fp) return 0;
    ReqSha256 sha; sha256_init(&sha);
    uint8_t buf[32768];
    size_t rd;
    while ((rd = fread(buf, 1, sizeof(buf), fp)) > 0) sha256_update(&sha, buf, rd);
    fclose(fp);
    char hex[65];
    sha256_final_hex(&sha, hex);
    memcpy(out_hex, hex, 64);
    return 64;
}

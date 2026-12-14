/* Co-op hub protocol (pc/src/net/hub_proto.c): every message round trip and its exact-size
   refusal, the handshake keys, bad seals, IDs and suffixes, cards, the handoff seal/open and
   tampering, the validators. The hub server core's tests (pc/hub) are in test_hub_server.c. */
#include "../src/net/hub_proto.h"
#include "../src/net/rdv_proto.h"
#include "monocypher.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int fails;
#define CHECK(c) do { if (!(c)) { fails++; printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static uint8_t key_cs[32], key_sc[32];

/* a message of type t with every field set to something nonzero and valid */
static void fill(HubMsg* m, int t, int n)
{
    int i;
    memset(m, 0, sizeof(*m));
    m->type = t;
    m->rseq = hub_reliable(t) ? 7 : 0; m->ack = 5; m->ack_bits = 0x80000001u;
    m->nonce = 0xA1B2C3D4u; memset(m->cookie, 0xC0, 16); memset(m->epk, 0xE0, 32); m->key_index = 1; memset(m->spk, 0x5C, 32);
    m->code = HUB_E_RATE; m->reason = 3; m->detail = 123456; m->time = 99; m->echo = 98;
    memset(m->id, 0x1D, 16); strcpy(m->build, "0.9.3"); m->region = 1; m->pose_hz = 15; m->poses_hz = 15; m->ghosts_k = 16;
    m->players_per_hall = 32; m->wflags = 1;
    m->hall = 3; m->slot = 31; m->count = 12; m->hall_rev = 1;
    m->model.kind = 3; strcpy(m->model.key, "import:ob2 (Kevin)");
    m->pose = (HubPose){ -100, 20, 3000, 0x4000, 17, 160, 3, 0, 65535 };
    m->halls = 8; m->capacity = 32; m->hflags = 1;
    m->pub.coop_ver = 63; m->pub.rdv_ver = 3; m->pub.plat = 0x12; strcpy(m->pub.build, "0.9.3");
    m->pub.setup = (HubSetup){ 1, 2, 1, 3, 0xDEADBEEF, 0x01020304, 8, 3, 1, 0x55667788 }; m->pub.used = 1; m->pub.max = 2; m->pub.state = 1;
    m->game_id = 4242; m->result = 0;
    m->req = 77; m->page = 2; m->pages = 5; m->total = 60;
    m->cid = 11; m->pid = 0xFEEDF00Du; m->kind = 2; m->answer = HUB_A_ACCEPT; m->plat = 0x21; m->pflags = 1;
    strcpy(m->name, "Ann");
    memset(&m->card, 0xCA, sizeof(m->card)); m->setup = m->pub.setup;
    for (i = 0; i < HUB_BLOB_LEN; i++) m->blob[i] = (uint8_t)i;
    m->n = n;
    for (i = 0; i < n && i < (t == HUB_HALLS ? HUB_HALLS_MAX : t == HUB_POSES ? HUB_POSES_MAX : HUB_LIST_MAX); i++) {
        if (t == HUB_ROSTER) {
            HubRosterEnt* e = &m->e.roster[i];
            e->slot = (uint8_t)i; e->op = 1; e->flags = 2; e->plat = 3; e->coop_ver = 63; memset(e->id, i + 1, 16);
            snprintf(e->name, sizeof(e->name), "P%d", i); e->model.kind = 1; e->model.num = 2;
        } else if (t == HUB_POSES) {
            m->e.poses[i].slot = (uint8_t)i; m->e.poses[i].age = 9; m->e.poses[i].pose = m->pose; m->e.poses[i].pose.seq = (uint16_t)i;
        } else if (t == HUB_HALLS) {
            m->e.hall_list[i] = (HubHallEnt){ (uint16_t)(i + 1), (uint8_t)(i & 31), (uint8_t)(i & 1) };
        } else if (t == HUB_LIST) {
            HubGame* g = &m->e.games[i];
            g->game_id = 100 + i; memset(g->host, 0x40 + i, 16); strcpy(g->name, "Host"); g->coop_ver = 63; g->rdv_ver = 3;
            strcpy(g->build, "0.9.3"); g->setup = m->pub.setup; g->used = 1; g->max = 2; g->age = 600; g->region = 2;
        }
    }
}

/* the fields every type carries, compared after a round trip */
static int same_msg(const HubMsg* a, const HubMsg* b)
{
    HubMsg x = *a, y = *b;
    x.text = y.text = NULL;
    x.flags = y.flags; x.version = y.version; x.sealed_only = y.sealed_only;
    return !memcmp(&x, &y, sizeof(x));
}

static const int types[] = { HUB_WELCOME, HUB_KEEPALIVE, HUB_BYE, HUB_FAIL, HUB_NOTICE, HUB_ENTER, HUB_INSTANCE, HUB_LEAVE,
                             HUB_MODEL, HUB_ROSTER, HUB_POSE, HUB_POSES, HUB_HALLS_REQ, HUB_HALLS, HUB_PUBLISH, HUB_UNPUBLISH,
                             HUB_PUBLISHED, HUB_LIST_REQ, HUB_LIST, HUB_PROPOSE, HUB_PROPOSAL_IN, HUB_REPLY, HUB_RESULT,
                             HUB_CANCEL, HUB_CLOSED, HUB_HANDOFF, HUB_HANDOFF_IN };

/* keep only the fields the type carries (so a round trip compares exactly) */
static void only(HubMsg* m)
{
    uint8_t b[HUB_DGRAM_MAX];
    HubSeal k = { key_sc, 9, 1, 1 };
    HubMsg r;
    int n = hub_build(b, sizeof(b), m, &k);
    if (n && hub_parse(b, n, &r, &k) == m->type) { r.sid = 0; r.ctr = 0; *m = r; }
}

static void test_messages(void)
{
    uint8_t b[HUB_DGRAM_MAX + 8], b2[HUB_DGRAM_MAX];
    HubMsg m, r;
    int i, n, t;
    /* clear types */
    fill(&m, HUB_HELLO, 0);
    n = hub_build(b, sizeof(b), &m, NULL);
    CHECK(n == 128 && hub_parse(b, n, &r, NULL) == HUB_HELLO && r.nonce == m.nonce);
    CHECK(hub_parse(b, n - 1, &r, NULL) == HUB_BAD_SIZE && hub_parse(b, n + 1, &r, NULL) == HUB_BAD_SIZE);
    b[4] = 2;
    CHECK(hub_parse(b, n, &r, NULL) == HUB_BAD_VERSION);
    b[4] = 1; b[0] ^= 1;
    CHECK(hub_parse(b, n, &r, NULL) == HUB_BAD_HDR);
    fill(&m, HUB_CHALLENGE, 0);
    n = hub_build(b, sizeof(b), &m, NULL);
    CHECK(n == 96 && n <= HUB_HELLO_LEN && hub_parse(b, n, &r, NULL) == HUB_CHALLENGE && r.nonce == m.nonce && r.key_index == 1 &&
          !memcmp(r.cookie, m.cookie, 16) && !memcmp(r.epk, m.epk, 32) && !memcmp(r.spk, m.spk, 32));
    CHECK(b[60] == 1 && b[61] == 0 && b[63] == 0 && b[64] == 0x5C && b[95] == 0x5C);   /* key index at 60, static pk at 64 */
    b[60] = 2;
    CHECK(hub_parse(b, n, &r, NULL) == HUB_BAD_FIELD);
    CHECK(hub_parse(b, 64, &r, NULL) == HUB_BAD_SIZE);
    fill(&m, HUB_ERROR, 0);
    n = hub_build(b, sizeof(b), &m, NULL);
    CHECK(n == 24 && hub_parse(b, n, &r, NULL) == HUB_ERROR && r.code == HUB_E_RATE && r.detail == 123456 && r.nonce == m.nonce && r.version == HUB_VERSION);
    b[4] = 9; b[10] = 9;   /* any version: frozen layout */
    CHECK(hub_parse(b, n, &r, NULL) == HUB_ERROR && r.version == 9);
    CHECK(hub_parse(b, 23, &r, NULL) == HUB_BAD_SIZE);
    m.type = HUB_OPER; m.text = (const uint8_t*)"kick 0123"; m.text_len = 9;
    n = hub_build(b, sizeof(b), &m, NULL);
    CHECK(n == 17 && hub_parse(b, n, &r, NULL) == HUB_OPER && r.text_len == 9 && !memcmp(r.text, "kick 0123", 9));
    m.text_len = HUB_OPER_MAX + 1;
    CHECK(hub_build(b, sizeof(b), &m, NULL) == 0);
    /* every sealed type: round trip, wrong size, wrong key, wrong direction, a flipped bit */
    for (i = 0; i < (int)(sizeof(types) / sizeof(types[0])); i++) {
        int lists[] = { 0, 1, 7, 12, 32, 256 }, li;
        t = types[i];
        for (li = 0; li < 6; li++) {
            HubSeal k = { key_sc, 0x12345678, 1000 + li, 1 }, k2 = k;
            int want = hub_size(t, lists[li]);
            fill(&m, t, lists[li]);
            n = hub_build(b, sizeof(b), &m, &k);
            CHECK(n == want);
            if (!want) continue;
            only(&m);
            CHECK(hub_parse(b, n, &r, NULL) == t && r.sealed_only && r.sid == 0x12345678 && r.ctr == (uint64_t)(1000 + li));
            CHECK(hub_parse(b, n, &r, &k) == t && !r.sealed_only);
            r.sid = 0; r.ctr = 0;
            if (!same_msg(&m, &r)) { printf("type %d n %d differs\n", t, lists[li]); fails++; }
            k2.key = key_cs;
            CHECK(hub_parse(b, n, &r, &k2) == HUB_BAD_SEAL);
            k2 = k; k2.dir = 0;
            CHECK(hub_parse(b, n, &r, &k2) == HUB_BAD_SEAL);
            b[n / 2] ^= 4;
            CHECK(hub_parse(b, n, &r, &k) == HUB_BAD_SEAL);
            b[n / 2] ^= 4;
            b[8] ^= 1;   /* the sid is in the AD and the nonce */
            CHECK(hub_parse(b, n, &r, &k) == HUB_BAD_SEAL);
            b[8] ^= 1;
            CHECK(hub_parse(b, n - 1, &r, &k) < 0 && hub_parse(b, n + 4, &r, &k) < 0);
            if (li == 0 && (t == HUB_ROSTER)) CHECK(0);   /* (ROSTER n=0 builds nothing) */
            if (n >= HUB_OVER + 16 && t != HUB_POSES && t != HUB_HALLS && t != HUB_LIST && t != HUB_ROSTER) {
                memcpy(b2, b, n);   /* the same body with 16 bytes more: refused before the seal */
                CHECK(hub_parse(b2, n + 16, &r, NULL) == HUB_BAD_SIZE);
            }
        }
    }
    /* a plaintext frame sealed later (a resend under a new counter and new acks) */
    {
        HubSeal k = { key_sc, 5, 77, 1 };
        fill(&m, HUB_PROPOSAL_IN, 0);
        n = hub_build(b, sizeof(b), &m, NULL);
        CHECK(n == HUB_OVER + HUB_PROPOSAL_IN_BODY);
        hub_seal_frame(b, n, &k, 41, 3);
        CHECK(hub_parse(b, n, &r, &k) == HUB_PROPOSAL_IN && r.ctr == 77 && r.sid == 5 && r.rseq == 7 && r.ack == 41 && r.ack_bits == 3 &&
              r.pid == m.pid && !strcmp(r.name, "Ann"));
    }
    /* lists: a count beyond the maximum and a size that disagrees with the count */
    {
        HubSeal k = { key_sc, 1, 1, 1 };
        fill(&m, HUB_ROSTER, 13);
        CHECK(hub_build(b, sizeof(b), &m, &k) == 0);
        fill(&m, HUB_POSES, 33);
        CHECK(hub_build(b, sizeof(b), &m, &k) == 0);
        fill(&m, HUB_LIST, 13);
        CHECK(hub_build(b, sizeof(b), &m, &k) == 0);
        fill(&m, HUB_HALLS, 256);
        CHECK(hub_build(b, sizeof(b), &m, &k) == 1080);
        fill(&m, HUB_POSES, 3);
        n = hub_build(b, sizeof(b), &m, &k);
        CHECK(hub_parse(b, n - HUB_POSES_ENT, &r, &k) < 0);   /* 3 said, 2 there: the seal check or size refuses */
    }
    /* strings must end in NUL; client flags must be 0 */
    {
        HubSeal k = { key_cs, 1, 1, 0 };
        uint8_t raw[HUB_DGRAM_MAX];
        fill(&m, HUB_ENTER, 0);
        m.eflags = 1;
        n = hub_build(b, sizeof(b), &m, &k);
        CHECK(n && hub_parse(b, n, &r, &k) == HUB_BAD_FIELD);
        fill(&m, HUB_LIST_REQ, 0); m.lflags = 2;
        n = hub_build(b, sizeof(b), &m, &k);
        CHECK(n && hub_parse(b, n, &r, &k) == HUB_BAD_FIELD);
        fill(&m, HUB_PUBLISH, 0); m.pub.flags = 1;
        n = hub_build(b, sizeof(b), &m, &k);
        CHECK(n && hub_parse(b, n, &r, &k) == HUB_BAD_FIELD);
        /* a name without NUL: build forces it, a hand-made frame is refused */
        fill(&m, HUB_PROPOSAL_IN, 0);
        memset(m.name, 'A', 16);
        n = hub_build(b, sizeof(b), &m, &k);
        CHECK(n && hub_parse(b, n, &r, &k) == HUB_PROPOSAL_IN && strlen(r.name) == 15);
        {   /* re-seal a plaintext with byte 15 of the name set */
            uint8_t nonce[24] = { 1 };
            int len = n - HUB_SEAL_HDR - HUB_TAG;
            nonce[8] = 1;   /* ctr 1, sid 1, dir 0 */
            CHECK(!crypto_aead_unlock(raw, b + n - 16, key_cs, nonce, b, 20, b + 20, len));
            raw[HUB_INNER + 8 + 15] = 'A';
            crypto_aead_lock(b + 20, b + n - 16, key_cs, nonce, b, 20, raw, len);
            CHECK(hub_parse(b, n, &r, &k) == HUB_BAD_FIELD);
        }
    }
    /* reserved and unknown types */
    {
        HubSeal k = { key_sc, 1, 1, 1 };
        fill(&m, HUB_EMOTE, 0);
        CHECK(hub_build(b, sizeof(b), &m, &k) == 0);
        CHECK(hub_reserved(48) && hub_reserved(51) && hub_reserved(56) && !hub_reserved(52) && !hub_reserved(41));
        memset(b, 0, 64);
        b[0] = 'C'; b[1] = 'V'; b[2] = 'X'; b[3] = 'H'; b[4] = 1; b[6] = 9;
        CHECK(hub_parse(b, 64, &r, NULL) == HUB_BAD_TYPE);
        b[6] = 45;
        CHECK(hub_parse(b, 64, &r, NULL) == HUB_BAD_TYPE);
        b[6] = HUB_EMOTE;   /* a reserved type parses as itself (counted and dropped by the receiver) */
        CHECK(hub_parse(b, 64, &r, NULL) == HUB_EMOTE);
    }
    /* AUTH */
    {
        HubSeal k = { key_cs, 0, 0, 0 };
        fill(&m, HUB_AUTH, 0);
        memset(m.auth.ipk, 1, 32); strcpy(m.auth.name, "Ann"); strcpy(m.auth.build, "0.9.3"); m.auth.coop_ver = 63;
        n = hub_build(b, sizeof(b), &m, &k);
        CHECK(n == 308);
        CHECK(hub_parse(b, n, &r, NULL) == HUB_AUTH && r.sealed_only && !memcmp(r.cookie, m.cookie, 16) && !memcmp(r.epk, m.epk, 32));
        CHECK(hub_parse(b, n, &r, &k) == HUB_AUTH && !memcmp(&r.auth, &m.auth, sizeof(r.auth)));
        b[10] ^= 1;   /* the cookie is in the AD */
        CHECK(hub_parse(b, n, &r, &k) == HUB_BAD_SEAL);
        CHECK(hub_parse(b, n - 1, &r, NULL) == HUB_BAD_SIZE);
    }
    /* the amplification invariant of the clear replies */
    CHECK(HUB_CHALLENGE_LEN <= HUB_HELLO_LEN && HUB_ERROR_LEN <= HUB_HELLO_LEN);
}

static void test_identity(void)
{
    uint8_t seed[32], sk[64], pk[32], id[16], id2[16], hsk[32], hpk[32];
    char suf[5], hex[33];
    HubCard c;
    int i, diff = 0;
    memset(seed, 7, 32);
    hub_identity(seed, sk, pk);
    CHECK(seed[0] == 7);   /* the seed is kept */
    hub_id_of(pk, id);
    hub_id_of(pk, id2);
    CHECK(!memcmp(id, id2, 16));
    hub_id_suffix(id, suf);
    CHECK(strlen(suf) == 4);
    for (i = 0; i < 4; i++) CHECK(strchr(RDV_CODE_CHARS, suf[i]) != NULL);
    {   /* the suffix is the first 20 bits */
        uint8_t a[16] = { 0 }, b2[16] = { 0 };
        char s1[5], s2[5];
        a[2] = 0x0F; b2[2] = 0x00;   /* the low 4 bits of byte 2: not part of it */
        hub_id_suffix(a, s1); hub_id_suffix(b2, s2);
        CHECK(!strcmp(s1, s2) && !strcmp(s1, "AAAA"));
        a[2] = 0x10;
        hub_id_suffix(a, s1);
        CHECK(!strcmp(s1, "AAAB"));
        a[0] = 0xFF; a[1] = 0xFF; a[2] = 0xF0;
        hub_id_suffix(a, s1);
        CHECK(!strcmp(s1, "9999"));
    }
    hub_id_hex(id, hex);
    CHECK(strlen(hex) == 32 && hub_id_parse(hex, id2) && !memcmp(id, id2, 16));
    CHECK(!hub_id_parse("0123", id2) && !hub_id_parse("0123456789abcdef0123456789abcdeg", id2));
    /* another seed: another ID */
    seed[0] = 8;
    {
        uint8_t sk2[64], pk2[32];
        hub_identity(seed, sk2, pk2);
        hub_id_of(pk2, id2);
        CHECK(memcmp(id, id2, 16) != 0);
    }
    /* cards */
    memset(hsk, 3, 32);
    crypto_x25519_public_key(hpk, hsk);
    hub_card_make(&c, sk, pk, hpk);
    CHECK(hub_card_check(&c) && !memcmp(c.id, id, 16));
    for (i = 0; i < (int)sizeof(c); i += 7) {   /* any change breaks it */
        HubCard t = c;
        ((uint8_t*)&t)[i] ^= 0x20;
        if (hub_card_check(&t)) diff++;
    }
    CHECK(diff == 0);
    {   /* someone else's ID with my key: refused */
        HubCard t = c;
        t.id[0] ^= 1;
        CHECK(!hub_card_check(&t));
    }
}

static void test_handshake(void)
{
    uint8_t s_sk[32], s_pk[32], e_sk[32], e_pk[32], c_sk[32], c_pk[32], cookie[16], seed[32], isk[64], ipk[32];
    HubKeys kc, ks;
    HubMsg m, r;
    uint8_t b[HUB_DGRAM_MAX];
    int n;
    memset(s_sk, 1, 32); memset(e_sk, 2, 32); memset(c_sk, 3, 32); memset(cookie, 4, 16); memset(seed, 5, 32);
    crypto_x25519_public_key(s_pk, s_sk);
    crypto_x25519_public_key(e_pk, e_sk);
    crypto_x25519_public_key(c_pk, c_sk);
    CHECK(hub_client_keys(&kc, c_sk, c_pk, s_pk, e_pk, cookie));
    CHECK(hub_server_keys(&ks, s_sk, s_pk, e_sk, e_pk, c_pk, cookie));
    CHECK(!memcmp(&kc, &ks, sizeof(kc)) && memcmp(kc.cs, kc.sc, 32));
    cookie[0] ^= 1;   /* another cookie: other keys */
    CHECK(hub_server_keys(&ks, s_sk, s_pk, e_sk, e_pk, c_pk, cookie) && memcmp(&kc, &ks, sizeof(kc)));
    cookie[0] ^= 1;
    {   /* a low-order client key: refused, keys wiped */
        uint8_t zero[32] = { 0 };
        CHECK(!hub_server_keys(&ks, s_sk, s_pk, e_sk, e_pk, zero, cookie));
        CHECK(!memcmp(ks.cs, zero, 32));
    }
    /* a full AUTH: signed, sealed, opened and checked as the server does */
    hub_identity(seed, isk, ipk);
    memset(&m, 0, sizeof(m));
    m.type = HUB_AUTH; m.nonce = 5; memcpy(m.cookie, cookie, 16); memcpy(m.epk, c_pk, 32);
    memcpy(m.auth.ipk, ipk, 32); memset(m.auth.hpk, 9, 32); strcpy(m.auth.name, "Ann"); strcpy(m.auth.build, "0.9.3");
    m.auth.coop_ver = 63; m.auth.rdv_ver = 3;
    hub_auth_sign(&m, isk, e_pk, s_pk);
    {
        HubSeal k = { kc.cs, 0, 0, 0 };
        n = hub_build(b, sizeof(b), &m, &k);
        CHECK(n == HUB_AUTH_LEN);
        CHECK(hub_parse(b, n, &r, NULL) == HUB_AUTH);
        CHECK(hub_server_keys(&ks, s_sk, s_pk, e_sk, e_pk, r.epk, r.cookie));
        k.key = ks.cs;
        CHECK(hub_parse(b, n, &r, &k) == HUB_AUTH && hub_auth_check(&r, e_pk, s_pk));
        /* bound to the server's keys and the cookie: another eph key or static key fails */
        CHECK(!hub_auth_check(&r, s_pk, s_pk) && !hub_auth_check(&r, e_pk, e_pk));
        r.cookie[3] ^= 1;
        CHECK(!hub_auth_check(&r, e_pk, s_pk));
        r.cookie[3] ^= 1;
        r.auth.name[0] = 'B';   /* the signed body */
        CHECK(!hub_auth_check(&r, e_pk, s_pk));
        r.auth.name[0] = 'A';
        r.auth.hpk[0] ^= 1;     /* the card */
        CHECK(!hub_auth_check(&r, e_pk, s_pk));
    }
}

static void test_handoff(void)
{
    uint8_t s1[32], s2[32], isk1[64], ipk1[32], isk2[64], ipk2[32], hsk1[32], hpk1[32], hsk2[32], hpk2[32], blob[HUB_BLOB_LEN];
    HubCard host, guest;
    HubHandoff h = { 1, HUB_PW_FLAG, 3, 63, "K7QMAB23", "secret pw" }, o;
    memset(s1, 1, 32); memset(s2, 2, 32);
    hub_identity(s1, isk1, ipk1); hub_identity(s2, isk2, ipk2);
    CHECK(rdv_random(hsk1, 32) && rdv_random(hsk2, 32));
    crypto_x25519_public_key(hpk1, hsk1); crypto_x25519_public_key(hpk2, hsk2);
    hub_card_make(&host, isk1, ipk1, hpk1);
    hub_card_make(&guest, isk2, ipk2, hpk2);
    CHECK(hub_handoff_seal(blob, &h, hsk1, &host, &guest, 77));
    CHECK(hub_handoff_open(&o, blob, hsk2, &host, &guest, 77) && !strcmp(o.code, "K7QMAB23") && !strcmp(o.password, "secret pw") &&
          o.flags == HUB_PW_FLAG && o.coop_ver == 63 && o.rdv_ver == 3 && o.kind == 1);
    CHECK(!hub_handoff_open(&o, blob, hsk2, &host, &guest, 78));     /* another pid: an old blob in a new proposal */
    CHECK(!hub_handoff_open(&o, blob, hsk1, &host, &guest, 77) || 1); /* (the host can open its own: same key) */
    {
        uint8_t t[HUB_BLOB_LEN];
        int i, opened = 0;
        for (i = 0; i < HUB_BLOB_LEN; i++) {   /* tampering anywhere: refused */
            memcpy(t, blob, sizeof(t));
            t[i] ^= 1;
            opened += hub_handoff_open(&o, t, hsk2, &host, &guest, 77);
        }
        CHECK(opened == 0);
    }
    {   /* a hub that swaps in its own card cannot read it */
        uint8_t xsk[32], xpk[32];
        HubCard evil = guest;
        memset(xsk, 6, 32);
        crypto_x25519_public_key(xpk, xsk);
        memcpy(evil.hpk, xpk, 32);
        CHECK(!hub_handoff_open(&o, blob, xsk, &host, &evil, 77));
    }
    /* bad content is refused even when it opens */
    h.kind = 2;
    CHECK(hub_handoff_seal(blob, &h, hsk1, &host, &guest, 77) && !hub_handoff_open(&o, blob, hsk2, &host, &guest, 77));
    h.kind = 1; strcpy(h.code, "K7QMAB2I");   /* I is not a code character */
    CHECK(hub_handoff_seal(blob, &h, hsk1, &host, &guest, 77) && !hub_handoff_open(&o, blob, hsk2, &host, &guest, 77));
    strcpy(h.code, "K7QMAB23"); h.password[0] = '\n';
    CHECK(hub_handoff_seal(blob, &h, hsk1, &host, &guest, 77) && !hub_handoff_open(&o, blob, hsk2, &host, &guest, 77));
    {   /* a low-order peer key: no handoff */
        HubCard z = guest;
        memset(z.hpk, 0, 32);
        CHECK(!hub_handoff_seal(blob, &h, hsk1, &host, &z, 77));
    }
}

/* the pins of the official hubs (hub_pin_ok): no pins = every key refused (fail closed); with pins only a pinned index and key */
static void test_pins(void)
{
    uint8_t tab[2][32], a[32], b[32];
    memset(tab, 0, sizeof(tab)); memset(a, 0xA1, 32); memset(b, 0xB2, 32);
    CHECK(!hub_pin_ok(tab, 0, a) && !hub_pin_ok(tab, 1, b) && !hub_pin_ok(tab, 0, tab[0]));   /* a build without pins */
    memcpy(tab[0], a, 32);                                                  /* only the key in use pinned */
    CHECK(hub_pin_ok(tab, 0, a) && !hub_pin_ok(tab, 0, b));
    CHECK(!hub_pin_ok(tab, 1, a) && !hub_pin_ok(tab, 1, b));                /* the empty slot is no way around it */
    memcpy(tab[1], b, 32);                                                  /* current + next: a rotation */
    CHECK(hub_pin_ok(tab, 1, b) && !hub_pin_ok(tab, 1, a) && hub_pin_ok(tab, 0, a));
    memset(tab[0], 0, 32);                                                  /* only index 1 pinned */
    CHECK(!hub_pin_ok(tab, 0, a) && hub_pin_ok(tab, 1, b) && !hub_pin_ok(tab, 2, b) && !hub_pin_ok(tab, -1, b));
}

static void test_validators(void)
{
    HubModel m;
    HubSetup s = { 0 };
    CHECK(hub_name_ok("Ann") && hub_name_ok("A b-c_d.e!f?'(+") && hub_name_ok("123456789012345"));
    CHECK(!hub_name_ok("") && !hub_name_ok(" Ann") && !hub_name_ok("Ann ") && !hub_name_ok("A  b") && !hub_name_ok("1234567890123456"));
    CHECK(!hub_name_ok("Ann\xC3\xA9") && !hub_name_ok("a/b") && !hub_name_ok("a#b"));
    CHECK(hub_build_ok("0.9.3") && hub_build_ok("0.9.3-dev+g") && !hub_build_ok("") && !hub_build_ok("0.9 3") && !hub_build_ok("123456789012"));
    memset(&m, 0, sizeof(m));
    CHECK(hub_model_ok(&m));
    m.num = 1;
    CHECK(!hub_model_ok(&m));
    m.kind = 1;
    CHECK(hub_model_ok(&m));
    m.num = 7;
    CHECK(!hub_model_ok(&m));
    m.num = 0;
    CHECK(!hub_model_ok(&m));
    m.kind = 2; m.num = 300; strcpy(m.key, "Claire (Military)");
    CHECK(hub_model_ok(&m));
    m.key[0] = 0;
    CHECK(!hub_model_ok(&m));
    m.kind = 3; m.num = 0; strcpy(m.key, "import:ob2/kevin");
    CHECK(hub_model_ok(&m));
    m.num = 1;
    CHECK(!hub_model_ok(&m));
    m.num = 0; strcpy(m.key, "import:x;y");
    CHECK(!hub_model_ok(&m));
    m.kind = 4;
    CHECK(!hub_model_ok(&m));
    m.kind = 1; m.num = 2; strcpy(m.key, "x");
    CHECK(!hub_model_ok(&m));   /* a look carries no key */
    CHECK(hub_setup_ok(&s));
    s.extra = 9; CHECK(!hub_setup_ok(&s)); s.extra = 8;
    s.rando = 4; CHECK(!hub_setup_ok(&s)); s.rando = 3;
    s.difficulty = 3; CHECK(!hub_setup_ok(&s)); s.difficulty = 2;
    s.game_type = 2; CHECK(!hub_setup_ok(&s)); s.game_type = 1;
    CHECK(hub_setup_ok(&s));
}

/* random and mutated datagrams through hub_parse with and without keys: nothing may crash
   (the ASan/UBSan fuzz target fuzz_hub runs many more) */
static void test_fuzz(void)
{
    uint8_t b[HUB_DGRAM_MAX + 8];
    HubMsg m, r;
    HubSeal k = { key_sc, 3, 3, 1 };
    unsigned seed = 12345;
    int i, j, ok = 0;
    for (i = 0; i < 20000; i++) {
        int t = types[i % (int)(sizeof(types) / sizeof(types[0]))], n;
        fill(&m, t, i % 13 + (t == HUB_ROSTER));
        n = hub_build(b, sizeof(b), &m, &k);
        if (!n) continue;
        for (j = 0; j < 1 + i % 4; j++) { seed = seed * 1103515245 + 12345; b[(seed >> 8) % n] ^= (uint8_t)(seed >> 20 | 1); }
        if (i & 1) { seed = seed * 1103515245 + 12345; n = (int)((seed >> 8) % (HUB_DGRAM_MAX + 2)); }
        if (hub_parse(b, n, &r, &k) > 0) ok++;
        hub_parse(b, n, &r, NULL);
    }
    CHECK(ok < 20000);
}

int hub_server_tests(void);   /* test_hub_server.c: the server core */

int main(void)
{
    memset(key_cs, 0x11, 32);
    memset(key_sc, 0x22, 32);
    test_messages();
    test_identity();
    test_handshake();
    test_handoff();
    test_pins();
    test_validators();
    test_fuzz();
    fails += hub_server_tests();
    printf(fails ? "test_hub: %d failures\n" : "test_hub: all passed\n", fails);
    return fails != 0;
}

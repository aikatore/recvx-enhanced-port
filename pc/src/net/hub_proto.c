/* Co-op hub protocol: messages, sealed frames, handshake keys, identities, cards, the handoff
   (hub_proto.h, docs/HUB.md section 3). */
#include "hub_proto.h"
#include "rdv_proto.h"
#include "monocypher.h"
#include <string.h>

/* the official servers' keys (hub_proto.h): the server manager's "Export pins" lines go here */
const uint8_t HUB_EU_PK[2][32] = {   /* EU1 (162.55.60.38), exported 2026-12-15 */
    { 0xd4, 0x04, 0xf3, 0x37, 0xda, 0xf3, 0xdd, 0x45, 0x4c, 0xc1, 0x8d, 0x4b, 0xf0, 0xeb, 0xdd, 0xbc,
      0x5b, 0xe8, 0x22, 0x4b, 0x09, 0x32, 0xac, 0x24, 0x7c, 0x39, 0x56, 0xee, 0x12, 0xf7, 0xa3, 0x00 },   /* index 0: in use */
    { 0x92, 0x42, 0x47, 0x9b, 0xf8, 0x97, 0x1c, 0x25, 0xfd, 0x3c, 0x1c, 0x0e, 0x36, 0xb2, 0xd0, 0x4e,
      0x17, 0x15, 0xc8, 0x89, 0x25, 0xe7, 0xb7, 0xce, 0x02, 0x8e, 0x81, 0xb8, 0x49, 0x25, 0x65, 0x41 },   /* index 1: next */
};
const uint8_t HUB_US_PK[2][32] = {   /* US1 (66.179.93.191), exported 2026-12-15 */
    { 0xee, 0x3c, 0x42, 0x61, 0x5c, 0x42, 0x54, 0xd6, 0x0f, 0x30, 0xe0, 0xae, 0x63, 0xbd, 0xd8, 0x55,
      0x2e, 0x3f, 0xce, 0x85, 0x3a, 0x82, 0x50, 0xda, 0x5a, 0xab, 0x6c, 0x5c, 0x59, 0x60, 0xc0, 0x07 },   /* index 0: in use */
    { 0x0b, 0x8e, 0x55, 0x43, 0xf4, 0xb3, 0x20, 0x6a, 0xa0, 0x3d, 0x70, 0x6e, 0x7e, 0x0b, 0x9c, 0xd9,
      0x08, 0x19, 0xd2, 0x45, 0xcd, 0xb5, 0x34, 0xa3, 0xc7, 0x1a, 0x8e, 0xb6, 0xc5, 0x6f, 0x53, 0x12 },   /* index 1: next */
};

int hub_pin_ok(const uint8_t tab[2][32], int index, const uint8_t spk[32])
{
    static const uint8_t zero[32];
    if (index < 0 || index > 1 || !crypto_verify32(tab[index], zero)) return 0;
    return !crypto_verify32(tab[index], spk);
}

/* ---------------------------------------------------------------- one walk for both directions
   Every layout is written once: io() reads into the message (rd) or writes it out, so parse and
   build can never disagree about an offset. */
typedef struct { uint8_t* p; int n, cap, rd, bad; } Io;
static void io8(Io* s, uint8_t* v)
{
    if (s->n + 1 > s->cap) { s->bad = 1; return; }
    if (s->rd) *v = s->p[s->n]; else s->p[s->n] = *v;
    s->n++;
}
static void io16(Io* s, uint16_t* v)
{
    uint8_t a = (uint8_t)*v, b = (uint8_t)(*v >> 8);
    io8(s, &a); io8(s, &b);
    if (s->rd) *v = (uint16_t)(a | b << 8);
}
static void io32(Io* s, uint32_t* v)
{
    uint16_t a = (uint16_t)*v, b = (uint16_t)(*v >> 16);
    io16(s, &a); io16(s, &b);
    if (s->rd) *v = a | (uint32_t)b << 16;
}
static void io64(Io* s, uint64_t* v)
{
    uint32_t a = (uint32_t)*v, b = (uint32_t)(*v >> 32);
    io32(s, &a); io32(s, &b);
    if (s->rd) *v = a | (uint64_t)b << 32;
}
static void iob(Io* s, void* d, int n)
{
    if (s->n + n > s->cap) { s->bad = 1; return; }
    if (s->rd) memcpy(d, s->p + s->n, n); else memcpy(s->p + s->n, d, n);
    s->n += n;
}
static void ioz(Io* s, int n)   /* zero on write, ignored on read */
{
    if (s->n + n > s->cap) { s->bad = 1; return; }
    if (!s->rd) memset(s->p + s->n, 0, n);
    s->n += n;
}
static void ios(Io* s, char* d, int n)   /* a fixed string: the last byte must be NUL */
{
    iob(s, d, n);
    if (s->rd && d[n - 1]) s->bad = 2;
    if (!s->rd && d[n - 1]) s->p[s->n - 1] = 0;
}
static void io16s(Io* s, int16_t* v) { uint16_t u = (uint16_t)*v; io16(s, &u); if (s->rd) *v = (int16_t)u; }

static void io_model(Io* s, HubModel* m) { io8(s, &m->kind); ioz(s, 1); io16(s, &m->num); ios(s, m->key, HUB_KEY_LEN); }
static void io_pose(Io* s, HubPose* p)
{
    io16s(s, &p->x); io16s(s, &p->y); io16s(s, &p->z); io16(s, &p->ay); io16(s, &p->motion); io16(s, &p->frame);
    io8(s, &p->flags); io8(s, &p->emote); io16(s, &p->seq);
}
static void io_setup(Io* s, HubSetup* u)
{
    io8(s, &u->game_type); io8(s, &u->difficulty); io8(s, &u->start); io8(s, &u->changes);
    io32(s, &u->opts); io32(s, &u->opts2); io8(s, &u->extra); io8(s, &u->rando); io8(s, &u->cast); ioz(s, 1);
    io32(s, &u->seed_hash); ioz(s, 4);
}
static void io_card(Io* s, HubCard* c) { iob(s, c->id, 16); iob(s, c->ipk, 32); iob(s, c->hpk, 32); iob(s, c->sig, 64); }
static void io_game(Io* s, HubGame* g)
{
    io32(s, &g->game_id); iob(s, g->host, 16); ios(s, g->name, HUB_NAME_LEN); io16(s, &g->coop_ver); io8(s, &g->rdv_ver);
    io8(s, &g->plat); ios(s, g->build, HUB_BUILD_LEN); io_setup(s, &g->setup); io8(s, &g->used); io8(s, &g->max);
    io8(s, &g->state); io8(s, &g->flags); io16(s, &g->age); io8(s, &g->region); ioz(s, 5);
}
static void io_auth(Io* s, HubAuthBody* a)
{
    iob(s, a->ipk, 32); iob(s, a->hpk, 32); iob(s, a->card_sig, 64); ios(s, a->name, HUB_NAME_LEN);
    io16(s, &a->coop_ver); io8(s, &a->rdv_ver); io8(s, &a->plat); io8(s, &a->caps); io8(s, &a->flags); ioz(s, 2);
    ios(s, a->build, HUB_BUILD_LEN); iob(s, a->hello_sig, 64);
}

/* the body of a sealed type, after the 12-byte reliability header. Entry counts: m->n (written
   by the header walk before the entries) */
static void io_body(Io* s, HubMsg* m)
{
    int i;
    uint8_t n8;
    uint16_t n16;
    switch (m->type) {
    case HUB_WELCOME:
        iob(s, m->id, 16); ios(s, m->build, HUB_BUILD_LEN); io8(s, &m->region); io8(s, &m->pose_hz); io8(s, &m->poses_hz);
        io8(s, &m->ghosts_k); io8(s, &m->players_per_hall); io8(s, &m->wflags); ioz(s, 2);
        break;
    case HUB_KEEPALIVE: io32(s, &m->time); io32(s, &m->echo); break;
    case HUB_BYE: io16(s, &m->reason); ioz(s, 2); io32(s, &m->detail); break;
    case HUB_FAIL: case HUB_NOTICE: io16(s, &m->code); ioz(s, 2); io32(s, &m->detail); break;
    case HUB_ENTER: io16(s, &m->hall); io16(s, &m->eflags); io_model(s, &m->model); break;
    case HUB_INSTANCE: io16(s, &m->hall); io8(s, &m->slot); io8(s, &m->count); io16(s, &m->hall_rev); ioz(s, 2); break;
    case HUB_LEAVE: case HUB_UNPUBLISH: io16(s, &m->reason); ioz(s, 2); break;
    case HUB_MODEL: io_model(s, &m->model); break;
    case HUB_ROSTER:
        n8 = (uint8_t)m->n; io8(s, &n8); m->n = n8; ioz(s, 3);
        if (m->n < 1 || m->n > HUB_ROSTER_MAX) { s->bad = 1; break; }
        for (i = 0; i < m->n; i++) {
            HubRosterEnt* e = &m->e.roster[i];
            io8(s, &e->slot); io8(s, &e->op); io8(s, &e->flags); io8(s, &e->plat); io16(s, &e->coop_ver); ioz(s, 2);
            iob(s, e->id, 16); ios(s, e->name, HUB_NAME_LEN); io_model(s, &e->model);
        }
        break;
    case HUB_POSE: io32(s, &m->time); io_pose(s, &m->pose); break;
    case HUB_POSES:
        io32(s, &m->time); n8 = (uint8_t)m->n; io8(s, &n8); m->n = n8; ioz(s, 3);
        if (m->n > HUB_POSES_MAX) { s->bad = 1; break; }
        for (i = 0; i < m->n; i++) { io8(s, &m->e.poses[i].slot); io8(s, &m->e.poses[i].age); io_pose(s, &m->e.poses[i].pose); }
        break;
    case HUB_HALLS_REQ: ioz(s, 4); break;
    case HUB_HALLS:
        n16 = (uint16_t)m->n; io16(s, &n16); m->n = n16; io16(s, &m->halls); io8(s, &m->capacity); io8(s, &m->hflags); ioz(s, 2);
        if (m->n > HUB_HALLS_MAX) { s->bad = 1; break; }
        for (i = 0; i < m->n; i++) { HubHallEnt* e = &m->e.hall_list[i]; io16(s, &e->hall); io8(s, &e->count); io8(s, &e->flags); }
        break;
    case HUB_PUBLISH:
        io16(s, &m->pub.coop_ver); io8(s, &m->pub.rdv_ver); io8(s, &m->pub.plat); ios(s, m->pub.build, HUB_BUILD_LEN);
        io_setup(s, &m->pub.setup); io8(s, &m->pub.used); io8(s, &m->pub.max); io8(s, &m->pub.state); io8(s, &m->pub.flags);
        break;
    case HUB_PUBLISHED: io32(s, &m->game_id); io16(s, &m->result); ioz(s, 2); break;
    case HUB_LIST_REQ: io32(s, &m->req); io16(s, &m->page); io16(s, &m->lflags); break;
    case HUB_LIST:
        io32(s, &m->req); io16(s, &m->page); io16(s, &m->pages); io16(s, &m->total);
        n8 = (uint8_t)m->n; io8(s, &n8); m->n = n8; ioz(s, 1);
        if (m->n > HUB_LIST_MAX) { s->bad = 1; break; }
        for (i = 0; i < m->n; i++) io_game(s, &m->e.games[i]);
        break;
    case HUB_PROPOSE: io32(s, &m->cid); io8(s, &m->kind); ioz(s, 3); io32(s, &m->game_id); iob(s, m->id, 16); break;
    case HUB_PROPOSAL_IN:
        io32(s, &m->pid); io8(s, &m->kind); io8(s, &m->plat); io8(s, &m->pflags); ioz(s, 1); ios(s, m->name, HUB_NAME_LEN);
        io_card(s, &m->card); io_setup(s, &m->setup);
        break;
    case HUB_REPLY: io32(s, &m->pid); io8(s, &m->answer); ioz(s, 3); break;
    case HUB_RESULT: io32(s, &m->cid); io32(s, &m->pid); io8(s, &m->answer); ioz(s, 3); io_card(s, &m->card); break;
    case HUB_CANCEL: io32(s, &m->cid); ioz(s, 4); break;
    case HUB_CLOSED: io32(s, &m->pid); io8(s, &m->answer); ioz(s, 3); break;
    case HUB_HANDOFF: case HUB_HANDOFF_IN: io32(s, &m->pid); ioz(s, 4); iob(s, m->blob, HUB_BLOB_LEN); break;
    default: s->bad = 1; break;   /* reserved (3.9) and unknown: not in v1 */
    }
}

/* body sizes of the fixed sealed types (-1: a list type, 0: none) */
static int body_size(int t)
{
    switch (t) {
    case HUB_WELCOME: return HUB_WELCOME_BODY;
    case HUB_KEEPALIVE: return HUB_KEEPALIVE_BODY;
    case HUB_BYE: return HUB_BYE_BODY;
    case HUB_FAIL: return HUB_FAIL_BODY;
    case HUB_NOTICE: return HUB_NOTICE_BODY;
    case HUB_ENTER: return HUB_ENTER_BODY;
    case HUB_INSTANCE: return HUB_INSTANCE_BODY;
    case HUB_LEAVE: return HUB_LEAVE_BODY;
    case HUB_MODEL: return HUB_MODEL_BODY;
    case HUB_POSE: return HUB_POSE_BODY;
    case HUB_HALLS_REQ: return HUB_HALLS_REQ_BODY;
    case HUB_PUBLISH: return HUB_PUBLISH_BODY;
    case HUB_UNPUBLISH: return HUB_UNPUBLISH_BODY;
    case HUB_PUBLISHED: return HUB_PUBLISHED_BODY;
    case HUB_LIST_REQ: return HUB_LIST_REQ_BODY;
    case HUB_PROPOSE: return HUB_PROPOSE_BODY;
    case HUB_PROPOSAL_IN: return HUB_PROPOSAL_IN_BODY;
    case HUB_REPLY: return HUB_REPLY_BODY;
    case HUB_RESULT: return HUB_RESULT_BODY;
    case HUB_CANCEL: return HUB_CANCEL_BODY;
    case HUB_CLOSED: return HUB_CLOSED_BODY;
    case HUB_HANDOFF: case HUB_HANDOFF_IN: return HUB_HANDOFF_BODY;
    case HUB_ROSTER: case HUB_POSES: case HUB_HALLS: case HUB_LIST: return -1;
    }
    return 0;
}

int hub_size(int t, int n)
{
    switch (t) {
    case HUB_HELLO: return HUB_HELLO_LEN;
    case HUB_CHALLENGE: return HUB_CHALLENGE_LEN;
    case HUB_AUTH: return HUB_AUTH_LEN;
    case HUB_ERROR: return HUB_ERROR_LEN;
    case HUB_ROSTER: return n >= 1 && n <= HUB_ROSTER_MAX ? HUB_OVER + HUB_ROSTER_HDR + n * HUB_ROSTER_ENT : 0;
    case HUB_POSES: return n >= 0 && n <= HUB_POSES_MAX ? HUB_OVER + HUB_POSES_HDR + n * HUB_POSES_ENT : 0;
    case HUB_HALLS: return n >= 0 && n <= HUB_HALLS_MAX ? HUB_OVER + HUB_HALLS_HDR + n * HUB_HALLS_ENT : 0;
    case HUB_LIST: return n >= 0 && n <= HUB_LIST_MAX ? HUB_OVER + HUB_LIST_HDR + n * HUB_GAME_LEN : 0;
    }
    return body_size(t) > 0 ? HUB_OVER + body_size(t) : 0;
}

int hub_reliable(int t)
{
    switch (t) {
    case HUB_NOTICE: case HUB_ENTER: case HUB_INSTANCE: case HUB_LEAVE: case HUB_MODEL: case HUB_ROSTER: case HUB_PUBLISH:
    case HUB_UNPUBLISH: case HUB_PUBLISHED: case HUB_PROPOSE: case HUB_PROPOSAL_IN: case HUB_REPLY: case HUB_RESULT:
    case HUB_CANCEL: case HUB_CLOSED: case HUB_HANDOFF: case HUB_HANDOFF_IN: return 1;
    }
    return 0;
}
int hub_reserved(int t) { return (t >= HUB_EMOTE && t <= HUB_CALL_IN) || t == HUB_REDIRECT; }

/* the size a list type's datagram must have, from its count byte(s) in the clear plaintext */
static int list_hdr(int t) { return t == HUB_ROSTER ? HUB_ROSTER_HDR : t == HUB_POSES ? HUB_POSES_HDR : t == HUB_HALLS ? HUB_HALLS_HDR : HUB_LIST_HDR; }
static int list_n(int t, const uint8_t* body)
{
    switch (t) {
    case HUB_ROSTER: return body[0];
    case HUB_POSES: return body[4];
    case HUB_HALLS: return body[0] | body[1] << 8;
    case HUB_LIST: return body[10];
    }
    return -1;
}

static void nonce_of(uint64_t ctr, uint32_t sid, int dir, uint8_t n[24])
{
    int i;
    memset(n, 0, 24);
    for (i = 0; i < 8; i++) n[i] = (uint8_t)(ctr >> (8 * i));
    for (i = 0; i < 4; i++) n[8 + i] = (uint8_t)(sid >> (8 * i));
    n[12] = (uint8_t)dir;
}

/* client-to-server flag fields: must be 0 (HUB.md 3.11) */
static int flags_ok(const HubMsg* m)
{
    switch (m->type) {
    case HUB_ENTER: return m->eflags == 0;
    case HUB_LIST_REQ: return m->lflags == 0;
    case HUB_PUBLISH: return m->pub.flags == 0;
    }
    return 1;
}

int hub_parse(const uint8_t* b, int n, HubMsg* m, const HubSeal* k)
{
    Io s = { (uint8_t*)b, 0, n, 1, 0 };
    uint32_t magic = 0;
    uint16_t ver = 0;
    uint8_t type = 0, flags = 0;
    memset(m, 0, sizeof(*m));
    if (n < HUB_HDR || n > HUB_DGRAM_MAX) return HUB_BAD_SIZE;
    io32(&s, &magic); io16(&s, &ver); io8(&s, &type); io8(&s, &flags);
    if (magic != HUB_MAGIC) return HUB_BAD_HDR;
    m->type = type;
    m->flags = flags;
    m->version = ver;
    if (type == HUB_ERROR) {   /* frozen layout: any version */
        uint16_t sv = 0;
        if (n != HUB_ERROR_LEN) return HUB_BAD_SIZE;
        io16(&s, &m->code); io16(&s, &sv); io32(&s, &m->detail); io32(&s, &m->nonce);
        m->version = sv;
        return m->code ? HUB_ERROR : HUB_BAD_FIELD;
    }
    if (ver != HUB_VERSION) return HUB_BAD_VERSION;
    switch (type) {
    case HUB_HELLO:
        if (n != HUB_HELLO_LEN) return HUB_BAD_SIZE;
        io32(&s, &m->nonce);
        return type;
    case HUB_CHALLENGE:
        if (n != HUB_CHALLENGE_LEN) return HUB_BAD_SIZE;
        io32(&s, &m->nonce); iob(&s, m->cookie, 16); iob(&s, m->epk, 32); io8(&s, &m->key_index); ioz(&s, 3); iob(&s, m->spk, 32);
        return m->key_index > 1 ? HUB_BAD_FIELD : type;
    case HUB_STATUS:
    case HUB_OPER:
        m->text = b + HUB_HDR;
        m->text_len = n - HUB_HDR;
        return type == HUB_OPER && m->text_len > HUB_OPER_MAX ? HUB_BAD_SIZE : type;
    case HUB_AUTH: {
        uint8_t plain[HUB_AUTH_BODY], nonce[24];
        Io p = { plain, 0, HUB_AUTH_BODY, 1, 0 };
        if (n != HUB_AUTH_LEN) return HUB_BAD_SIZE;
        iob(&s, m->cookie, 16); iob(&s, m->epk, 32); io32(&s, &m->nonce);
        if (!k) { m->sealed_only = 1; return type; }
        nonce_of(0, 0, 0, nonce);
        if (crypto_aead_unlock(plain, b + HUB_AUTH_AD + HUB_AUTH_BODY, k->key, nonce, b, HUB_AUTH_AD, b + HUB_AUTH_AD, HUB_AUTH_BODY))
            return HUB_BAD_SEAL;
        io_auth(&p, &m->auth);
        crypto_wipe(plain, sizeof(plain));
        if (p.bad || m->auth.flags) return HUB_BAD_FIELD;
        return type;
    }
    }
    if (type < HUB_KEEPALIVE && type != HUB_WELCOME) return HUB_BAD_TYPE;   /* 8..15: reserved */
    if (n < HUB_OVER) return HUB_BAD_SIZE;
    io32(&s, &m->sid); io64(&s, &m->ctr);
    {   /* a sealed frame */
        int bs = body_size(type), len = n - HUB_SEAL_HDR - HUB_TAG;
        uint8_t plain[HUB_DGRAM_MAX], nonce[24];
        Io p = { plain, 0, len, 1, 0 };
        if (!bs && !hub_reserved(type)) return HUB_BAD_TYPE;
        if (bs > 0 && n != HUB_OVER + bs) return HUB_BAD_SIZE;
        if (!k) { m->sealed_only = 1; return type; }
        nonce_of(m->ctr, m->sid, k->dir, nonce);
        if (crypto_aead_unlock(plain, b + n - HUB_TAG, k->key, nonce, b, HUB_SEAL_HDR, b + HUB_SEAL_HDR, len)) return HUB_BAD_SEAL;
        io32(&p, &m->rseq); io32(&p, &m->ack); io32(&p, &m->ack_bits);
        if (hub_reserved(type)) return type;   /* opened, the body not read: dropped by the receiver */
        if (bs < 0 && (len < HUB_INNER + list_hdr(type) || n != hub_size(type, list_n(type, plain + HUB_INNER)))) return HUB_BAD_SIZE;
        io_body(&p, m);
        if (p.bad) return p.bad == 2 || bs > 0 ? HUB_BAD_FIELD : HUB_BAD_SIZE;
        if (!flags_ok(m)) return HUB_BAD_FIELD;
        return type;
    }
}

int hub_build(uint8_t* b, int cap, const HubMsg* m0, const HubSeal* k)
{
    HubMsg m = *m0;   /* (io writes through non-const pointers; m is only read) */
    Io s = { b, 0, cap < HUB_DGRAM_MAX ? cap : HUB_DGRAM_MAX, 0, 0 };
    uint32_t magic = HUB_MAGIC;
    uint16_t ver = HUB_VERSION;
    uint8_t type = (uint8_t)m.type, flags = 0;
    if (m.type <= 0 || m.type >= HUB_TYPES) return 0;
    io32(&s, &magic); io16(&s, &ver); io8(&s, &type); io8(&s, &flags);
    switch (m.type) {
    case HUB_HELLO: io32(&s, &m.nonce); ioz(&s, HUB_HELLO_LEN - s.n); return s.bad ? 0 : s.n;
    case HUB_CHALLENGE:
        io32(&s, &m.nonce); iob(&s, m.cookie, 16); iob(&s, m.epk, 32); io8(&s, &m.key_index); ioz(&s, 3); iob(&s, m.spk, 32);
        return s.bad ? 0 : s.n;
    case HUB_ERROR: {
        uint16_t sv = HUB_VERSION;
        io16(&s, &m.code); io16(&s, &sv); io32(&s, &m.detail); io32(&s, &m.nonce); ioz(&s, 4);
        return s.bad ? 0 : s.n;
    }
    case HUB_STATUS: case HUB_OPER:
        if (m.text_len < 0 || (m.type == HUB_OPER && m.text_len > HUB_OPER_MAX)) return 0;
        iob(&s, (void*)m.text, m.text_len);
        return s.bad ? 0 : s.n;
    case HUB_AUTH: {
        uint8_t nonce[24];
        Io p;
        if (!k) return 0;
        iob(&s, m.cookie, 16); iob(&s, m.epk, 32); io32(&s, &m.nonce); ioz(&s, 4);
        if (s.bad || s.cap < HUB_AUTH_LEN) return 0;
        p = (Io){ b + HUB_AUTH_AD, 0, HUB_AUTH_BODY, 0, 0 };
        io_auth(&p, &m.auth);
        nonce_of(0, 0, 0, nonce);
        crypto_aead_lock(b + HUB_AUTH_AD, b + HUB_AUTH_AD + HUB_AUTH_BODY, k->key, nonce, b, HUB_AUTH_AD, b + HUB_AUTH_AD, HUB_AUTH_BODY);
        return HUB_AUTH_LEN;
    }
    }
    if (body_size(m.type) == 0) return 0;   /* reserved and unknown types are not built in v1 */
    {
        int want = hub_size(m.type, m.n), len;
        uint8_t nonce[24];
        uint32_t sid = k ? k->sid : 0;
        uint64_t ctr = k ? k->ctr : 0;
        Io p;
        if (!want || want > s.cap) return 0;
        io32(&s, &sid); io64(&s, &ctr);
        len = want - HUB_SEAL_HDR - HUB_TAG;
        p = (Io){ b + HUB_SEAL_HDR, 0, len, 0, 0 };
        io32(&p, &m.rseq); io32(&p, &m.ack); io32(&p, &m.ack_bits);
        io_body(&p, &m);
        if (p.bad || p.n != len) return 0;
        if (!k) { memset(b + want - HUB_TAG, 0, HUB_TAG); return want; }
        nonce_of(ctr, sid, k->dir, nonce);
        crypto_aead_lock(b + HUB_SEAL_HDR, b + HUB_SEAL_HDR + len, k->key, nonce, b, HUB_SEAL_HDR, b + HUB_SEAL_HDR, len);
        return want;
    }
}

void hub_seal_frame(uint8_t* b, int n, const HubSeal* k, uint32_t ack, uint32_t ack_bits)
{
    uint8_t nonce[24];
    uint32_t sid = k->sid;
    uint64_t ctr = k->ctr;
    Io s = { b, 8, n, 0, 0 };
    int len = n - HUB_SEAL_HDR - HUB_TAG;
    io32(&s, &sid); io64(&s, &ctr);
    s.n += 4;   /* rseq stays */
    io32(&s, &ack); io32(&s, &ack_bits);
    nonce_of(ctr, sid, k->dir, nonce);
    crypto_aead_lock(b + HUB_SEAL_HDR, b + HUB_SEAL_HDR + len, k->key, nonce, b, HUB_SEAL_HDR, b + HUB_SEAL_HDR, len);
}

/* ---------------------------------------------------------------- validation */
static int all_in(const char* s, int max, const char* set)
{
    int n = (int)strlen(s);
    if (n < 1 || n > max) return 0;
    for (; *s; s++)
        if (!strchr(set, *s)) return 0;
    return 1;
}
#define ALNUM "0123456789abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"

int hub_name_ok(const char* s)
{
    int n = (int)strnlen(s, HUB_NAME_LEN);
    if (n >= HUB_NAME_LEN || !all_in(s, HUB_NAME_LEN - 1, ALNUM " -_.!?'()+")) return 0;
    return s[0] != ' ' && s[n - 1] != ' ' && !strstr(s, "  ");
}
int hub_build_ok(const char* s) { return strnlen(s, HUB_BUILD_LEN) < HUB_BUILD_LEN && all_in(s, HUB_BUILD_LEN - 1, ALNUM ".-+"); }

int hub_model_ok(const HubModel* m)
{
    int keyed = m->kind == 2 || m->kind == 3;
    if (m->kind > 3 || strnlen(m->key, HUB_KEY_LEN) >= HUB_KEY_LEN) return 0;
    if (keyed) return all_in(m->key, HUB_KEY_LEN - 1, ALNUM ":/_-.()+ ") && (m->kind == 2 || m->num == 0);
    if (m->key[0]) return 0;
    return m->kind == 0 ? m->num == 0 : m->num >= 1 && m->num <= 6;
}

int hub_setup_ok(const HubSetup* s)
{
    return s->game_type <= 1 && s->difficulty <= 2 && s->start <= 1 && s->extra <= 8 && s->rando <= 3 && s->cast <= 1;
}

/* ---------------------------------------------------------------- identity, cards, keys */
void hub_identity(const uint8_t seed[32], uint8_t sk[64], uint8_t pk[32])
{
    uint8_t s[32];
    memcpy(s, seed, 32);
    crypto_eddsa_key_pair(sk, pk, s);   /* (wipes s) */
}

void hub_id_of(const uint8_t ipk[32], uint8_t id[16])
{
    uint8_t m[15 + 32], h[32];
    memcpy(m, "recvx hub id v1", 15);
    memcpy(m + 15, ipk, 32);
    crypto_blake2b(h, 32, m, sizeof(m));
    memcpy(id, h, 16);
}

void hub_id_suffix(const uint8_t id[16], char out[5])
{
    uint32_t v = (uint32_t)id[0] << 16 | (uint32_t)id[1] << 8 | id[2];   /* the top 20 of these 24 bits */
    int i;
    for (i = 0; i < 4; i++) out[i] = RDV_CODE_CHARS[(v >> (19 - 5 * i)) & 31];
    out[4] = 0;
}

void hub_id_hex(const uint8_t id[16], char out[33])
{
    static const char h[] = "0123456789abcdef";
    int i;
    for (i = 0; i < 16; i++) { out[2 * i] = h[id[i] >> 4]; out[2 * i + 1] = h[id[i] & 15]; }
    out[32] = 0;
}

int hub_id_parse(const char* s, uint8_t id[16])
{
    int i;
    for (i = 0; i < 32; i++) {
        int c = s[i], v = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (v < 0) return 0;
        if (i & 1) id[i / 2] |= (uint8_t)v; else id[i / 2] = (uint8_t)(v << 4);
    }
    return s[32] == 0;
}

static void card_msg(const uint8_t hpk[32], uint8_t m[17 + 32])
{
    memcpy(m, "recvx hub card v1", 17);
    memcpy(m + 17, hpk, 32);
}

void hub_card_make(HubCard* c, const uint8_t sk[64], const uint8_t ipk[32], const uint8_t hpk[32])
{
    uint8_t m[49];
    hub_id_of(ipk, c->id);
    memcpy(c->ipk, ipk, 32);
    memcpy(c->hpk, hpk, 32);
    card_msg(hpk, m);
    crypto_eddsa_sign(c->sig, sk, m, sizeof(m));
}

int hub_card_check(const HubCard* c)
{
    uint8_t m[49], id[16];
    hub_id_of(c->ipk, id);
    if (crypto_verify16(id, c->id)) return 0;
    card_msg(c->hpk, m);
    return crypto_eddsa_check(c->sig, c->ipk, m, sizeof(m)) == 0;
}

/* the hello signature's message: label, cookie, client eph pk, server eph pk, server static pk,
   AUTH body bytes 0..163 */
#define HELLO_MSG (18 + 16 + 32 + 32 + 32 + HUB_AUTH_SIGNED)
static void hello_msg(const HubMsg* m, const uint8_t s_eph_pk[32], const uint8_t s_static_pk[32], uint8_t out[HELLO_MSG])
{
    HubAuthBody a = m->auth;
    uint8_t body[HUB_AUTH_BODY];
    Io p = { body, 0, HUB_AUTH_BODY, 0, 0 };
    io_auth(&p, &a);
    memcpy(out, "recvx hub hello v1", 18);
    memcpy(out + 18, m->cookie, 16);
    memcpy(out + 34, m->epk, 32);
    memcpy(out + 66, s_eph_pk, 32);
    memcpy(out + 98, s_static_pk, 32);
    memcpy(out + 130, body, HUB_AUTH_SIGNED);
}

void hub_auth_sign(HubMsg* m, const uint8_t sk[64], const uint8_t s_eph_pk[32], const uint8_t s_static_pk[32])
{
    uint8_t c[49], h[HELLO_MSG];
    card_msg(m->auth.hpk, c);
    crypto_eddsa_sign(m->auth.card_sig, sk, c, sizeof(c));
    hello_msg(m, s_eph_pk, s_static_pk, h);
    crypto_eddsa_sign(m->auth.hello_sig, sk, h, sizeof(h));
}

int hub_auth_check(const HubMsg* m, const uint8_t s_eph_pk[32], const uint8_t s_static_pk[32])
{
    uint8_t c[49], h[HELLO_MSG];
    card_msg(m->auth.hpk, c);
    if (crypto_eddsa_check(m->auth.card_sig, m->auth.ipk, c, sizeof(c))) return 0;
    hello_msg(m, s_eph_pk, s_static_pk, h);
    return crypto_eddsa_check(m->auth.hello_sig, m->auth.ipk, h, sizeof(h)) == 0;
}

/* K = BLAKE2b-512("recvx hub v1" | es | ee | c_eph_pk | s_eph_pk | s_static_pk | cookie) */
static int derive(HubKeys* k, uint8_t es[32], uint8_t ee[32], const uint8_t c_eph_pk[32], const uint8_t s_eph_pk[32],
                  const uint8_t s_static_pk[32], const uint8_t cookie[16])
{
    static const uint8_t zero[32];
    uint8_t K[64];
    crypto_blake2b_ctx c;
    int ok = crypto_verify32(es, zero) && crypto_verify32(ee, zero);   /* a low-order key: no secret at all */
    crypto_blake2b_init(&c, 64);
    crypto_blake2b_update(&c, (const uint8_t*)"recvx hub v1", 12);
    crypto_blake2b_update(&c, es, 32);
    crypto_blake2b_update(&c, ee, 32);
    crypto_blake2b_update(&c, c_eph_pk, 32);
    crypto_blake2b_update(&c, s_eph_pk, 32);
    crypto_blake2b_update(&c, s_static_pk, 32);
    crypto_blake2b_update(&c, cookie, 16);
    crypto_blake2b_final(&c, K);
    memcpy(k->cs, K, 32);
    memcpy(k->sc, K + 32, 32);
    crypto_wipe(K, 64);
    crypto_wipe(es, 32);
    crypto_wipe(ee, 32);
    if (!ok) crypto_wipe(k, sizeof(*k));
    return ok;
}

int hub_client_keys(HubKeys* k, const uint8_t c_eph_sk[32], const uint8_t c_eph_pk[32], const uint8_t s_static_pk[32],
                    const uint8_t s_eph_pk[32], const uint8_t cookie[16])
{
    uint8_t es[32], ee[32];
    crypto_x25519(es, c_eph_sk, s_static_pk);
    crypto_x25519(ee, c_eph_sk, s_eph_pk);
    return derive(k, es, ee, c_eph_pk, s_eph_pk, s_static_pk, cookie);
}

int hub_server_keys(HubKeys* k, const uint8_t s_static_sk[32], const uint8_t s_static_pk[32], const uint8_t s_eph_sk[32],
                    const uint8_t s_eph_pk[32], const uint8_t c_eph_pk[32], const uint8_t cookie[16])
{
    uint8_t es[32], ee[32];
    crypto_x25519(es, s_static_sk, c_eph_pk);
    crypto_x25519(ee, s_eph_sk, c_eph_pk);
    return derive(k, es, ee, c_eph_pk, s_eph_pk, s_static_pk, cookie);
}

/* ---------------------------------------------------------------- handoff
   k = BLAKE2b-256 keyed with X25519(own handoff sk, peer handoff pk) over
   "recvx hub handoff v1" | host ID | guest ID | host hpk | guest hpk | pid */
static int handoff_key(uint8_t k[32], const uint8_t my_hsk[32], const HubCard* host, const HubCard* guest, uint32_t pid)
{
    static const uint8_t zero[32];
    uint8_t ss[32], peer_is_guest[32], my_pk[32], m[20 + 16 + 16 + 32 + 32 + 4];
    int i, ok;
    crypto_x25519_public_key(my_pk, my_hsk);
    memcpy(peer_is_guest, crypto_verify32(my_pk, host->hpk) ? host->hpk : guest->hpk, 32);   /* the other side's key */
    crypto_x25519(ss, my_hsk, peer_is_guest);
    ok = crypto_verify32(ss, zero) != 0;
    memcpy(m, "recvx hub handoff v1", 20);
    memcpy(m + 20, host->id, 16);
    memcpy(m + 36, guest->id, 16);
    memcpy(m + 52, host->hpk, 32);
    memcpy(m + 84, guest->hpk, 32);
    for (i = 0; i < 4; i++) m[116 + i] = (uint8_t)(pid >> (8 * i));
    crypto_blake2b_keyed(k, 32, ss, 32, m, sizeof(m));
    crypto_wipe(ss, 32);
    crypto_wipe(my_pk, 32);
    if (!ok) crypto_wipe(k, 32);
    return ok;
}

static void io_handoff(Io* s, HubHandoff* h)
{
    char code[8];
    memcpy(code, h->code, 8);
    io8(s, &h->kind); io8(s, &h->flags); io8(s, &h->rdv_ver); ioz(s, 1); io16(s, &h->coop_ver); ioz(s, 2);
    iob(s, code, 8);
    if (s->rd) { memcpy(h->code, code, 8); h->code[8] = 0; }
    ios(s, h->password, HUB_PW_LEN);
}

int hub_handoff_seal(uint8_t blob[HUB_BLOB_LEN], const HubHandoff* h0, const uint8_t my_hsk[32], const HubCard* host,
                     const HubCard* guest, uint32_t pid)
{
    HubHandoff h = *h0;
    uint8_t k[32], plain[HUB_HANDOFF_PLAIN], ad[4];
    Io p = { plain, 0, HUB_HANDOFF_PLAIN, 0, 0 };
    int i;
    memset(blob, 0, HUB_BLOB_LEN);
    if (!handoff_key(k, my_hsk, host, guest, pid) || !rdv_random(blob, 24)) { crypto_wipe(k, 32); memset(blob, 0, HUB_BLOB_LEN); return 0; }
    io_handoff(&p, &h);
    for (i = 0; i < 4; i++) ad[i] = (uint8_t)(pid >> (8 * i));
    crypto_aead_lock(blob + 24, blob + 24 + HUB_HANDOFF_PLAIN, k, blob, ad, 4, plain, HUB_HANDOFF_PLAIN);
    crypto_wipe(k, 32);
    crypto_wipe(plain, sizeof(plain));
    crypto_wipe(&h, sizeof(h));
    return 1;
}

int hub_handoff_open(HubHandoff* h, const uint8_t blob[HUB_BLOB_LEN], const uint8_t my_hsk[32], const HubCard* host,
                     const HubCard* guest, uint32_t pid)
{
    uint8_t k[32], plain[HUB_HANDOFF_PLAIN], ad[4];
    Io p = { plain, 0, HUB_HANDOFF_PLAIN, 1, 0 };
    char norm[RDV_CODE_LEN + 1];
    int i, ok;
    memset(h, 0, sizeof(*h));
    for (i = 0; i < 4; i++) ad[i] = (uint8_t)(pid >> (8 * i));
    ok = handoff_key(k, my_hsk, host, guest, pid) &&
         !crypto_aead_unlock(plain, blob + 24 + HUB_HANDOFF_PLAIN, k, blob, ad, 4, blob + 24, HUB_HANDOFF_PLAIN);
    crypto_wipe(k, 32);
    if (ok) io_handoff(&p, h);
    crypto_wipe(plain, sizeof(plain));
    ok = ok && !p.bad && h->kind == 1 && !(h->flags & ~HUB_PW_FLAG) && rdv_code_norm(h->code, norm) && !strcmp(norm, h->code);
    for (i = 0; ok && h->password[i]; i++)
        if (h->password[i] < 32 || h->password[i] > 126) ok = 0;
    if (!ok) crypto_wipe(h, sizeof(*h));
    return ok;
}

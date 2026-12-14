/* Co-op hub protocol (docs/HUB.md section 3): the messages between a game and the hub server
   (pc/hub, recvx-hub), the handshake, the sealed frames, identities, cards and the end-to-end
   sealed handoff. Pure functions, no sockets, no clock: the hub, the game's hub client and the
   tests share them. Every integer little-endian and packed by hand byte by byte (no struct is
   copied raw, no pointer or size_t on the wire), so i686, x86_64, arm64, Windows and Android
   agree. The HUB_*_LEN constants are the layouts of HUB.md 3.x; the _Static_asserts below check
   each against the sum of its fields. */
#ifndef RECVX_HUB_PROTO_H
#define RECVX_HUB_PROTO_H
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

#define HUB_MAGIC 0x48585643u           /* "CVXH" */
#define HUB_VERSION 1
#define HUB_DEFAULT_PORT 48400
#define HUB_DGRAM_MAX 1200              /* as RDV_DGRAM_MAX: never fragmented on a 1280-byte MTU */

/* frame layouts (bytes) */
#define HUB_HDR 8                       /* magic 4, version 2, type 1, flags 1 */
#define HUB_SEAL_HDR 20                 /* + sid 4 + counter 8 (the AD of a sealed frame) */
#define HUB_TAG 16                      /* Poly1305 */
#define HUB_INNER 12                    /* rseq 4, ack 4, ack_bits 4 (the start of every sealed plaintext) */
#define HUB_OVER (HUB_SEAL_HDR + HUB_INNER + HUB_TAG)   /* 48: a sealed datagram is HUB_OVER + body */
#define HUB_HELLO_LEN 128
#define HUB_CHALLENGE_LEN (HUB_HDR + 4 + 16 + 32 + 1 + 3 + 32)   /* + the static pk the client needs for es (M1b) */
#define HUB_AUTH_AD 64                  /* the clear part of AUTH: header, cookie, client eph pk, nonce, zero */
#define HUB_AUTH_BODY (32 + 32 + 64 + 16 + 2 + 1 + 1 + 1 + 1 + 2 + 12 + 64)
#define HUB_AUTH_SIGNED 164             /* the AUTH body bytes the hello signature covers */
#define HUB_AUTH_LEN (HUB_AUTH_AD + HUB_AUTH_BODY + HUB_TAG)
#define HUB_ERROR_LEN (HUB_HDR + 2 + 2 + 4 + 4 + 4)
#define HUB_TEXT_MAX (HUB_DGRAM_MAX - HUB_HDR)   /* STATUS answers */
#define HUB_OPER_MAX 200                /* OPER request text */

/* field records */
#define HUB_NAME_LEN 16                 /* name: 1..15 bytes + NUL */
#define HUB_BUILD_LEN 12                /* build: 1..11 bytes + NUL */
#define HUB_KEY_LEN 44                  /* model key: 1..43 bytes + NUL */
#define HUB_MODEL_LEN (1 + 1 + 2 + HUB_KEY_LEN)
#define HUB_POSE_LEN (2 + 2 + 2 + 2 + 2 + 2 + 1 + 1 + 2)
#define HUB_SETUP_LEN (1 + 1 + 1 + 1 + 4 + 4 + 1 + 1 + 1 + 1 + 4 + 4)
#define HUB_CARD_LEN (16 + 32 + 32 + 64)
#define HUB_ROSTER_ENT (1 + 1 + 1 + 1 + 2 + 2 + 16 + HUB_NAME_LEN + HUB_MODEL_LEN)
#define HUB_POSES_ENT (1 + 1 + HUB_POSE_LEN)
#define HUB_HALLS_ENT (2 + 1 + 1)
#define HUB_GAME_LEN (4 + 16 + HUB_NAME_LEN + 2 + 1 + 1 + HUB_BUILD_LEN + HUB_SETUP_LEN + 1 + 1 + 1 + 1 + 2 + 1 + 5)
#define HUB_BLOB_LEN (24 + 80 + HUB_TAG)    /* handoff: nonce, ciphertext, tag */
#define HUB_HANDOFF_PLAIN (1 + 1 + 1 + 1 + 2 + 2 + 8 + 64)
#define HUB_PW_LEN 64                   /* handoff password: <= 63 bytes + NUL */

/* body sizes (after HUB_INNER) */
#define HUB_WELCOME_BODY (16 + HUB_BUILD_LEN + 1 + 1 + 1 + 1 + 1 + 1 + 2)
#define HUB_KEEPALIVE_BODY 8
#define HUB_BYE_BODY 8
#define HUB_FAIL_BODY 8
#define HUB_NOTICE_BODY 8
#define HUB_ENTER_BODY (2 + 2 + HUB_MODEL_LEN)
#define HUB_INSTANCE_BODY (2 + 1 + 1 + 2 + 2)
#define HUB_LEAVE_BODY 4
#define HUB_MODEL_BODY HUB_MODEL_LEN
#define HUB_ROSTER_HDR 4
#define HUB_ROSTER_MAX 12
#define HUB_POSE_BODY (4 + HUB_POSE_LEN)
#define HUB_POSES_HDR 8
#define HUB_POSES_MAX 32
#define HUB_HALLS_REQ_BODY 4
#define HUB_HALLS_HDR 8
#define HUB_HALLS_MAX 256
#define HUB_PUBLISH_BODY (2 + 1 + 1 + HUB_BUILD_LEN + HUB_SETUP_LEN + 1 + 1 + 1 + 1)
#define HUB_UNPUBLISH_BODY 4
#define HUB_PUBLISHED_BODY 8
#define HUB_LIST_REQ_BODY 8
#define HUB_LIST_HDR 12
#define HUB_LIST_MAX 12
#define HUB_PROPOSE_BODY (4 + 1 + 3 + 4 + 16)
#define HUB_PROPOSAL_IN_BODY (4 + 1 + 1 + 1 + 1 + HUB_NAME_LEN + HUB_CARD_LEN + HUB_SETUP_LEN)
#define HUB_REPLY_BODY 8
#define HUB_RESULT_BODY (4 + 4 + 1 + 3 + HUB_CARD_LEN)
#define HUB_CANCEL_BODY 8
#define HUB_CLOSED_BODY 8
#define HUB_HANDOFF_BODY (4 + 4 + HUB_BLOB_LEN)

_Static_assert(HUB_CHALLENGE_LEN == 96 && HUB_CHALLENGE_LEN <= HUB_HELLO_LEN, "CHALLENGE is 96 bytes, not larger than HELLO (HUB.md 3.3)");
_Static_assert(HUB_AUTH_BODY == 228 && HUB_AUTH_LEN == 308, "AUTH is 308 bytes, its body 228 (HUB.md 3.3)");
_Static_assert(HUB_AUTH_SIGNED == HUB_AUTH_BODY - 64, "the hello signature covers the body before it");
_Static_assert(HUB_ERROR_LEN == 24, "ERROR is 24 bytes, frozen (HUB.md 3.3)");
_Static_assert(HUB_OVER == 48, "a sealed datagram is 48 + body (HUB.md 3.5)");
_Static_assert(HUB_WELCOME_BODY == 36 && HUB_OVER + HUB_WELCOME_BODY == 84, "WELCOME is 84 bytes (HUB.md 3.3)");
_Static_assert(HUB_MODEL_LEN == 48 && HUB_POSE_LEN == 16 && HUB_SETUP_LEN == 24 && HUB_CARD_LEN == 144, "records (HUB.md 3.4, 3.6, 3.7)");
_Static_assert(HUB_ROSTER_ENT == 88 && HUB_POSES_ENT == 18 && HUB_GAME_LEN == 88, "list entries (HUB.md 3.6, 3.7)");
_Static_assert(HUB_ENTER_BODY == 52 && HUB_INSTANCE_BODY == 8 && HUB_POSE_BODY == 20, "presence (HUB.md 3.6)");
_Static_assert(HUB_PUBLISH_BODY == 44 && HUB_PROPOSE_BODY == 28 && HUB_PROPOSAL_IN_BODY == 192 && HUB_RESULT_BODY == 156,
               "list and proposals (HUB.md 3.7, 3.8)");
_Static_assert(HUB_BLOB_LEN == 120 && HUB_HANDOFF_PLAIN == 80 && HUB_HANDOFF_BODY == 128, "handoff (HUB.md 3.8)");
_Static_assert(HUB_OVER + HUB_ROSTER_HDR + HUB_ROSTER_MAX * HUB_ROSTER_ENT <= HUB_DGRAM_MAX, "ROSTER fits a datagram");
_Static_assert(HUB_OVER + HUB_POSES_HDR + HUB_POSES_MAX * HUB_POSES_ENT <= HUB_DGRAM_MAX, "POSES fits a datagram");
_Static_assert(HUB_OVER + HUB_HALLS_HDR + HUB_HALLS_MAX * HUB_HALLS_ENT == 1080, "HALLS at 256 halls: 1080 bytes (HUB.md 3.6)");
_Static_assert(HUB_OVER + HUB_LIST_HDR + HUB_LIST_MAX * HUB_GAME_LEN <= HUB_DGRAM_MAX, "LIST fits a datagram");

/* message types (HUB.md 3.2). 8-15, 42-47, 52-55, 57-63 reserved; 48-51 and 56 laid out for later (3.9) */
enum {
    HUB_HELLO = 1, HUB_CHALLENGE = 2, HUB_AUTH = 3, HUB_WELCOME = 4, HUB_ERROR = 5, HUB_STATUS = 6, HUB_OPER = 7,
    HUB_KEEPALIVE = 16, HUB_BYE, HUB_FAIL, HUB_NOTICE, HUB_ENTER, HUB_INSTANCE, HUB_LEAVE, HUB_MODEL, HUB_ROSTER,
    HUB_POSE, HUB_POSES, HUB_HALLS_REQ, HUB_HALLS, HUB_PUBLISH, HUB_UNPUBLISH, HUB_PUBLISHED, HUB_LIST_REQ, HUB_LIST,
    HUB_PROPOSE, HUB_PROPOSAL_IN, HUB_REPLY, HUB_RESULT, HUB_CANCEL, HUB_CLOSED, HUB_HANDOFF, HUB_HANDOFF_IN,
    HUB_EMOTE = 48, HUB_EMOTE_IN, HUB_CALL, HUB_CALL_IN, HUB_REDIRECT = 56, HUB_TYPES = 64
};
/* which of them are reliable (HUB.md 3.2 column R; 3.5) */
int hub_reliable(int type);
int hub_reserved(int type);              /* 48-51, 56: laid out, not used in v1 (dropped and counted) */

/* error codes (ERROR, FAIL, PUBLISHED result; HUB.md 3.10) */
enum { HUB_E_VERSION = 1, HUB_E_COOKIE, HUB_E_BANNED, HUB_E_FULL, HUB_E_RATE, HUB_E_SESSION, HUB_E_NAME, HUB_E_NO_GAME,
       HUB_E_NOT_YOURS, HUB_E_RESTRICTED, HUB_E_TOO_MANY, HUB_E_HALL, HUB_E_AUTH, HUB_E_HALL_FULL, HUB_E_HALLS_FULL };
/* proposal answers and CLOSED reasons (HUB.md 3.8) */
enum { HUB_A_ACCEPT = 1, HUB_A_DECLINE, HUB_A_BUSY, HUB_A_TIMEOUT, HUB_A_CANCELLED, HUB_A_GONE, HUB_A_FULL,
       HUB_A_INCOMPATIBLE, HUB_A_RESTRICTED, HUB_A_SERVER };
enum { HUB_K_JOIN = 1, HUB_K_INVITE = 2 };                      /* proposal kinds */
enum { HUB_B_NORMAL = 0, HUB_B_BANNED, HUB_B_KICKED, HUB_B_TIMEOUT, HUB_B_SHUTDOWN };   /* BYE reasons */
enum { HUB_N_SHUTDOWN = 1, HUB_N_RESTRICTED = 3, HUB_N_HALL_CLOSING = 4 };            /* NOTICE codes (100..199 reserved) */
enum { HUB_WF_RESTRICTED = 1 };                                  /* WELCOME flags */
enum { HUB_RF_HIDDEN = 1, HUB_RF_HOSTING = 2, HUB_RF_BUSY = 4 }; /* ROSTER entry flags */
enum { HUB_RO_SET = 1, HUB_RO_REMOVED = 2 };                     /* ROSTER entry op */
enum { HUB_PF_MOVING = 1, HUB_PF_RUNNING = 2, HUB_PF_STAIRS = 4, HUB_PF_MENU = 8, HUB_PF_ALL = 15 };   /* HubPose.flags */
enum { HUB_HF_FULL = 1, HUB_HF_CLOSING = 2 };                    /* HALLS entry flags; HALLS header flag 1: a new hall can open */
#define HUB_HALL_AUTO 0
#define HUB_HALL_NEW 0xFFFF
#define HUB_MOTION_MAX 512
#define HUB_PW_FLAG 1                   /* handoff flags: a password */

/* parse results */
enum { HUB_BAD_SIZE = -1, HUB_BAD_HDR = -2, HUB_BAD_VERSION = -3, HUB_BAD_TYPE = -4, HUB_BAD_FIELD = -5, HUB_BAD_SEAL = -6 };

/* ---------------------------------------------------------------- records */
typedef struct HubModel { uint8_t kind; uint16_t num; char key[HUB_KEY_LEN]; } HubModel;   /* kind 0 Claire, 1 look, 2 catalogue, 3 import */
typedef struct HubPose { int16_t x, y, z; uint16_t ay, motion, frame; uint8_t flags, emote; uint16_t seq; } HubPose;   /* x y z in 1/16 unit */
typedef struct HubSetup {
    uint8_t game_type, difficulty, start, changes;
    uint32_t opts, opts2;
    uint8_t extra, rando, cast;
    uint32_t seed_hash;
} HubSetup;
typedef struct HubCard { uint8_t id[16], ipk[32], hpk[32], sig[64]; } HubCard;   /* ID, identity pk, handoff pk, card signature */
typedef struct HubRosterEnt { uint8_t slot, op, flags, plat; uint16_t coop_ver; uint8_t id[16]; char name[HUB_NAME_LEN]; HubModel model; } HubRosterEnt;
typedef struct HubPosesEnt { uint8_t slot, age; HubPose pose; } HubPosesEnt;
typedef struct HubHallEnt { uint16_t hall; uint8_t count, flags; } HubHallEnt;
typedef struct HubPublish {
    uint16_t coop_ver; uint8_t rdv_ver, plat; char build[HUB_BUILD_LEN];
    HubSetup setup;
    uint8_t used, max, state, flags;
} HubPublish;
typedef struct HubGame {
    uint32_t game_id; uint8_t host[16]; char name[HUB_NAME_LEN];
    uint16_t coop_ver; uint8_t rdv_ver, plat; char build[HUB_BUILD_LEN];
    HubSetup setup;
    uint8_t used, max, state, flags;
    uint16_t age; uint8_t region;
} HubGame;
typedef struct HubAuthBody {
    uint8_t ipk[32], hpk[32], card_sig[64];
    char name[HUB_NAME_LEN];
    uint16_t coop_ver; uint8_t rdv_ver, plat, caps, flags;
    char build[HUB_BUILD_LEN];
    uint8_t hello_sig[64];
} HubAuthBody;
/* the room the handoff names (HUB.md 3.8; the plaintext of the blob) */
typedef struct HubHandoff { uint8_t kind, flags, rdv_ver; uint16_t coop_ver; char code[9]; char password[HUB_PW_LEN]; } HubHandoff;

/* one message, every type. The fields a type does not use stay zero. */
typedef struct HubMsg {
    int type, flags;                    /* flags: the header byte */
    int version;                        /* ERROR: the sender's HUB_VERSION; a parsed header's version */
    /* sealed frames */
    uint32_t sid; uint64_t ctr;
    uint32_t rseq, ack, ack_bits;
    int sealed_only;                    /* hub_parse without a key: only sid/ctr (and AUTH's clear part) were read */
    /* handshake */
    uint32_t nonce;                     /* HELLO, CHALLENGE, AUTH, ERROR: client_nonce */
    uint8_t cookie[16], epk[32];        /* CHALLENGE: server eph pk; AUTH: client eph pk */
    uint8_t key_index;                  /* CHALLENGE: the static key index */
    uint8_t spk[32];                    /* CHALLENGE: the server's static pk of that index (the client compares it with
                                           the pinned key when one is pinned for the index; a Custom hub's is taken as offered) */
    HubAuthBody auth;
    /* plain fields shared by several types */
    uint16_t code, reason;              /* ERROR / FAIL / NOTICE code; BYE / LEAVE / UNPUBLISH reason */
    uint32_t detail;                    /* ERROR detail, FAIL ref, NOTICE arg, BYE seconds */
    uint32_t time, echo;                /* KEEPALIVE; POSE / POSES time */
    uint8_t id[16];                     /* WELCOME: your ID; PROPOSE: the target */
    char build[HUB_BUILD_LEN];          /* WELCOME: server build */
    uint8_t region, pose_hz, poses_hz, ghosts_k, players_per_hall, wflags;   /* WELCOME */
    uint16_t hall; uint16_t eflags;     /* ENTER (hall, flags); INSTANCE hall */
    uint8_t slot, count; uint16_t hall_rev;   /* INSTANCE */
    HubModel model;                     /* ENTER, MODEL */
    HubPose pose;                       /* POSE */
    int n;                              /* entries in roster / poses / halls / games */
    uint16_t halls; uint8_t capacity, hflags;   /* HALLS */
    HubPublish pub;                     /* PUBLISH */
    uint32_t game_id; uint16_t result;  /* PUBLISHED; PROPOSE game_id */
    uint32_t req; uint16_t page, pages, total, lflags;   /* LIST_REQ / LIST */
    uint32_t cid, pid; uint8_t kind, answer, plat, pflags;   /* proposals; CLOSED reason in `answer` */
    char name[HUB_NAME_LEN];            /* PROPOSAL_IN: the proposer */
    HubCard card;                       /* PROPOSAL_IN, RESULT */
    HubSetup setup;                     /* PROPOSAL_IN */
    uint8_t blob[HUB_BLOB_LEN];         /* HANDOFF, HANDOFF_IN */
    const uint8_t* text; int text_len;  /* STATUS, OPER (points into the datagram) */
    union {
        HubRosterEnt roster[HUB_ROSTER_MAX];
        HubPosesEnt poses[HUB_POSES_MAX];
        HubHallEnt hall_list[HUB_HALLS_MAX];
        HubGame games[HUB_LIST_MAX];
    } e;
} HubMsg;

/* the keys of one sealed direction: key, session id, direction (0 c->s, 1 s->c) */
typedef struct HubSeal { const uint8_t* key; uint32_t sid; uint64_t ctr; int dir; } HubSeal;

/* Parse a datagram: the type, or HUB_BAD_*. Clear types (HELLO, CHALLENGE, ERROR, STATUS, OPER)
   need no key. Sealed types (WELCOME, 16 and up) and AUTH: with k NULL only the clear part is
   read (sid and counter; AUTH's cookie, eph pk and nonce) and m->sealed_only is 1, so the
   receiver can find the session (or derive the keys); with k (its key and dir; sid and ctr are
   taken from the frame) the frame is opened and the body parsed: HUB_BAD_SEAL when it does not
   open. Sizes are exact per type; strings must end in NUL; counts in range; client-to-server
   flag fields must be 0 (pose flags are not checked here: the server clears unknown bits). The
   replay window is the caller's (rdv_replayed). ERROR parses whatever HUB_VERSION it carries. */
int hub_parse(const uint8_t* b, int n, HubMsg* m, const HubSeal* k);
/* Build one: the length (<= HUB_DGRAM_MAX), 0 when it does not fit `cap` or the message is
   malformed (n out of range). Sealed types and AUTH need k (key, sid, ctr, dir). A sealed type
   with k NULL gives the plaintext frame (sid, counter and tag zero) for hub_seal_frame: what a
   sender keeps of a reliable message to resend it under a new counter. */
int hub_build(uint8_t* b, int cap, const HubMsg* m, const HubSeal* k);
/* seal a plaintext frame of hub_build(k NULL) in place: writes sid and counter (k), the current
   acknowledgements (the frame keeps its rseq) and the tag. Seals a copy when the original must
   be kept for another resend. */
void hub_seal_frame(uint8_t* b, int n, const HubSeal* k, uint32_t ack, uint32_t ack_bits);
/* the exact size of a type's datagram (n entries for the list types); 0 unknown */
int hub_size(int type, int n);

/* ---------------------------------------------------------------- validation (HUB.md 3.1, 3.6, 3.7, 3.11) */
int hub_name_ok(const char* s);          /* 1..15 of A-Z a-z 0-9 space - _ . ! ? ' ( ) +, no lead/trail/double space */
int hub_build_ok(const char* s);         /* 1..11 of 0-9 a-z A-Z . - + */
int hub_model_ok(const HubModel* m);     /* kind 0..3, num in range, key characters/length as the kind needs */
int hub_setup_ok(const HubSetup* s);     /* enumerations in range */

/* ---------------------------------------------------------------- identity, keys, cards (HUB.md 3.3, 3.4) */
/* identity key pair from the 32-byte seed in recvx.ini (seed is not changed; sk: wipe after use) */
void hub_identity(const uint8_t seed[32], uint8_t sk[64], uint8_t pk[32]);
void hub_id_of(const uint8_t ipk[32], uint8_t id[16]);   /* BLAKE2b-256("recvx hub id v1" | pk)[0..16) */
void hub_id_suffix(const uint8_t id[16], char out[5]);   /* "#XXXX" without the '#': the ID's first 20 bits in RDV_CODE_CHARS */
void hub_id_hex(const uint8_t id[16], char out[33]);
int hub_id_parse(const char* hex, uint8_t id[16]);       /* 32 hex digits: 1 */
void hub_card_make(HubCard* c, const uint8_t sk[64], const uint8_t ipk[32], const uint8_t hpk[32]);
int hub_card_check(const HubCard* c);                     /* 1: ID = hash(ipk) and the signature is valid */
/* fill m->auth's card signature and hello signature (AUTH, HUB.md 3.3); m->cookie, m->epk and the
   rest of m->auth must be set */
void hub_auth_sign(HubMsg* m, const uint8_t sk[64], const uint8_t s_eph_pk[32], const uint8_t s_static_pk[32]);
/* the server's check of both signatures (1: both valid) */
int hub_auth_check(const HubMsg* m, const uint8_t s_eph_pk[32], const uint8_t s_static_pk[32]);

/* the session keys of the handshake (k_cs: client to server, k_sc: server to client). 0 (keys
   wiped): a zero X25519 result (a low-order key) */
typedef struct HubKeys { uint8_t cs[32], sc[32]; } HubKeys;
int hub_client_keys(HubKeys* k, const uint8_t c_eph_sk[32], const uint8_t c_eph_pk[32], const uint8_t s_static_pk[32],
                    const uint8_t s_eph_pk[32], const uint8_t cookie[16]);
int hub_server_keys(HubKeys* k, const uint8_t s_static_sk[32], const uint8_t s_static_pk[32], const uint8_t s_eph_sk[32],
                    const uint8_t s_eph_pk[32], const uint8_t c_eph_pk[32], const uint8_t cookie[16]);

/* ---------------------------------------------------------------- handoff (HUB.md 3.8) */
/* host side: seal h for the guest into blob (fresh random nonce). 0: no randomness or a zero
   shared secret (blob zeroed) */
int hub_handoff_seal(uint8_t blob[HUB_BLOB_LEN], const HubHandoff* h, const uint8_t my_hsk[32], const HubCard* host,
                     const HubCard* guest, uint32_t pid);
/* guest side: 1 when the blob opens with these cards and pid and its content is well-formed
   (kind 1, a room code, a printable password); the caller still compares the versions */
int hub_handoff_open(HubHandoff* h, const uint8_t blob[HUB_BLOB_LEN], const uint8_t my_hsk[32], const HubCard* host,
                     const HubCard* guest, uint32_t pid);

/* official hubs' static public keys (HUB.md 3.3), by the hub's key index: the two lines of its key_file
   (one in use, the other the next for a rotation). Filled in a release commit from the server manager's
   "Export pins" (docs/SERVER.md); all zero until then. */
extern const uint8_t HUB_EU_PK[2][32], HUB_US_PK[2][32];
/* 1 when a CHALLENGE's static key `spk` of index `index` may be used with this pin table: the index must
   have a non-zero pin equal to spk (an empty slot is refused, so an impostor cannot pick the index nobody
   pinned). A table of all zeros refuses every key: a build without pins never trusts an official hub's
   name (fail closed; CI's release job refuses a tag with zero pins) */
int hub_pin_ok(const uint8_t tab[2][32], int index, const uint8_t spk[32]);

#ifdef __cplusplus
}
#endif
#endif

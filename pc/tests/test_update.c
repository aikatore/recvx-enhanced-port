/* update check (pc/src/net/update.h): the URL, the server's answer, the version comparison */
#include "../src/net/update.h"

static int fails;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)

static int url(const char* u, const char* host, int port, const char* path)
{
    char h[128], p[256];
    int po;
    if (!upd_parse_url(u, h, sizeof(h), &po, p, sizeof(p))) return 0;
    return !strcmp(h, host) && po == port && !strcmp(p, path);
}

static int resp(const char* r, const char* want)   /* want NULL: refused */
{
    char v[32] = "x";
    int ok = upd_parse_response(r, (int)strlen(r), v, sizeof(v));
    return want ? ok && !strcmp(v, want) : !ok;
}

#define DIG "sha256:3de1aa22ba31a459fd9d0ac38a7f73b3b1ac9203bbdb6055a3481f352d7a3816"
/* every build's archive (package.sh's names; Android: CI's APK); the one this build uses is UPD_PLATFORM + UPD_TAIL */
static const struct { const char *plat, *tail; } archs[] = {
    {"-linux-i686", ".tar.gz"}, {"-linux-x86_64", ".tar.gz"}, {"-linux-arm64", ".tar.gz"},
    {"-windows-x86", ".zip"}, {"-windows-x64", ".zip"}, {"-windows-arm64", ".zip"},
    {"-android-arm64_experimental", ".apk"}, {"-macos-arm64", ".dmg"}, {"-ios-arm64", ".ipa"},
};
#define NARCH (int)(sizeof(archs) / sizeof(archs[0]))

/* a release v0.9.0 with every build's archive (size 1000 * (i + 1)), each also as -debug (size 1), and the server's;
   each build picks exactly its own */
static void per_arch(void)
{
    static char list[16384];
    int i, n = snprintf(list, sizeof(list), "[{\"tag_name\":\"v0.9.0\",\"draft\":false,\"assets\":[");
    for (i = 0; i < NARCH; i++) {
        const char* f = "{\"name\":\"recvx-enhanced-port-0.9.0%s%s%s\",\"size\":%d,\"digest\":\"" DIG "\","
                        "\"browser_download_url\":\"https://github.com/aikatore/recvx-enhanced-port/releases/download/v0.9.0/x\"},";
        n += snprintf(list + n, sizeof(list) - n, f, archs[i].plat, "-debug", archs[i].tail, 1);
        n += snprintf(list + n, sizeof(list) - n, f, archs[i].plat, "", archs[i].tail, 1000 * (i + 1));
    }
    n += snprintf(list + n, sizeof(list) - n, "{\"name\":\"recvx-server-0.9.0-linux-x86_64.tar.gz\",\"size\":7,\"digest\":\"" DIG "\","
                  "\"browser_download_url\":\"https://github.com/aikatore/recvx-enhanced-port/releases/download/v0.9.0/s\"}]}]");
    CHECK(n < (int)sizeof(list));
    for (i = 0; i < NARCH; i++) {
        char v[32];
        BrdlAsset a;
        CHECK(upd_pick_release(list, n, archs[i].plat, archs[i].tail, 0, v, sizeof(v), &a) && !strcmp(v, "v0.9.0") &&
              a.url[0] && a.size == 1000 * (i + 1));
    }
}

/* this build's name: by the compile target, and in the table above */
static void this_build(void)
{
    int i, found = 0;
#if defined(__ANDROID__)
    CHECK(!strcmp(UPD_PLATFORM UPD_TAIL, "-android-arm64_experimental.apk"));
#elif defined(__APPLE__)
    CHECK(!strcmp(UPD_PLATFORM UPD_TAIL, "-macos-arm64.dmg"));
#elif defined(_WIN32) && defined(__aarch64__)
    CHECK(!strcmp(UPD_PLATFORM UPD_TAIL, "-windows-arm64.zip"));
#elif defined(_WIN32) && defined(__x86_64__)
    CHECK(!strcmp(UPD_PLATFORM UPD_TAIL, "-windows-x64.zip"));
#elif defined(_WIN32)
    CHECK(!strcmp(UPD_PLATFORM UPD_TAIL, "-windows-x86.zip"));
#elif defined(__aarch64__)
    CHECK(!strcmp(UPD_PLATFORM UPD_TAIL, "-linux-arm64.tar.gz"));
#elif defined(__x86_64__)
    CHECK(!strcmp(UPD_PLATFORM UPD_TAIL, "-linux-x86_64.tar.gz"));
#else
    CHECK(!strcmp(UPD_PLATFORM UPD_TAIL, "-linux-i686.tar.gz"));
#endif
    for (i = 0; i < NARCH; i++) found += !strcmp(archs[i].plat, UPD_PLATFORM) && !strcmp(archs[i].tail, UPD_TAIL);
    CHECK(found == 1);
}

static char* slurp(const char* root, const char* rel)
{
    char path[1024];
    FILE* f;
    char* s = NULL;
    long n;
    snprintf(path, sizeof(path), "%s/%s", root, rel);
    if (!(f = fopen(path, "rb"))) return NULL;
    if (fseek(f, 0, SEEK_END) == 0 && (n = ftell(f)) > 0 && fseek(f, 0, SEEK_SET) == 0 && (s = malloc((size_t)n + 1))) {
        n = (long)fread(s, 1, (size_t)n, f);
        s[n] = 0;
    }
    fclose(f);
    return s;
}

/* the table above == the archives pc/tools/package.sh makes (`linux_pkg "$2" ARCH`, `windows_pkg "$2" ARCH`) and the
   APK name of .github/workflows/build.yml */
static void package_names(const char* root)
{
    char *pkg = slurp(root, "pc/tools/package.sh"), *ci = slurp(root, ".github/workflows/build.yml");
    int i, n = 0;
    CHECK(pkg && ci);
    if (!pkg || !ci) { free(pkg); free(ci); return; }
    CHECK(strstr(pkg, "n=recvx-enhanced-port-$ver-linux-$2;") && strstr(pkg, "tgz \"$n\"\n"));   /* .tar.gz */
    CHECK(strstr(pkg, "n=recvx-enhanced-port-$ver-windows-$2;") && strstr(pkg, "zip -qrX \"$out/$n.zip\" \"$n\""));
    for (i = 0; i < 2; i++) {
        const char* key = i ? "windows_pkg \"$2\" " : "linux_pkg \"$2\" ";
        const char* p;
        for (p = strstr(pkg, key); p; p = strstr(p + 1, key)) {
            char arch[32], name[64];
            int j, hit = 0;
            if (sscanf(p + strlen(key), "%31[a-z0-9_]", arch) != 1) continue;
            snprintf(name, sizeof(name), "-%s-%s", i ? "windows" : "linux", arch);
            for (j = 0; j < NARCH; j++) hit += !strcmp(archs[j].plat, name) && !strcmp(archs[j].tail, i ? ".zip" : ".tar.gz");
            if (!hit) printf("FAIL package.sh makes %s, the updater has no such name\n", name);
            CHECK(hit == 1);
            n++;
        }
    }
    CHECK(n == NARCH - 3);   /* every desktop name of the table is made, Android is CI's, macOS and iOS package_macos.sh's and package_ios.sh's */
    CHECK(strstr(ci, "recvx-enhanced-port-$ver-android-arm64_experimental.apk") != NULL);
    {   /* the desktop archives CI releases: its package.sh option and the archive that option makes */
        static const char* const rel[][2] = {
            {"--linux) linux_pkg \"$2\" i686 ", "package.sh dist --linux build"},
            {"--windows) windows_pkg \"$2\" x86 ", "package.sh dist --windows build"},
            {"--linux64) linux_pkg \"$2\" x86_64 ", "package.sh dist --linux64 build"},
            {"--windows64) windows_pkg \"$2\" x64 ", "package.sh dist --windows64 build"},
            {"--linuxarm64) linux_pkg \"$2\" arm64 ", "package.sh dist --linuxarm64 build"},
        };
        for (i = 0; i < (int)(sizeof(rel) / sizeof(rel[0])); i++) {
            if (!strstr(pkg, rel[i][0]) || !strstr(ci, rel[i][1])) printf("FAIL CI archive: %s / %s\n", rel[i][0], rel[i][1]);
            CHECK(strstr(pkg, rel[i][0]) && strstr(ci, rel[i][1]));
        }
    }
    free(pkg);
    free(ci);
}

int main(int argc, char** argv)
{
    char h[8], p[8];
    int po;
    unsigned n[3];
    /* URL */
    CHECK(url(RECVX_UPDATE_URL, "85.214.181.87", 1979, "/"));
    CHECK(url("http://updates.example.org", "updates.example.org", 80, "/"));
    CHECK(url("http://a-b.example:8080/v/latest.txt", "a-b.example", 8080, "/v/latest.txt"));
    CHECK(!url("https://example.org/", "", 0, ""));
    CHECK(!url("ftp://example.org/", "", 0, ""));
    CHECK(!url("http://", "", 0, ""));
    CHECK(!url("http://:80/", "", 0, ""));
    CHECK(!url("http://host:0/", "", 0, ""));
    CHECK(!url("http://host:65536/", "", 0, ""));
    CHECK(!url("http://host:/", "", 0, ""));
    CHECK(!url("http://host:12x/", "", 0, ""));
    CHECK(!url("http://user@host/", "", 0, ""));
    CHECK(!url("http://host/a b", "", 0, ""));
    CHECK(!url("http://host/a\r\nX: y", "", 0, ""));
    CHECK(!upd_parse_url("http://toolonghost/", h, sizeof(h), &po, p, sizeof(p)));
    CHECK(!upd_parse_url("http://h/longer-path", h, sizeof(h), &po, p, sizeof(p)));
    /* versions */
    CHECK(upd_parse_version("v0.6.9", n) && n[0] == 0 && n[1] == 6 && n[2] == 9);
    CHECK(upd_parse_version("v10.20.300", n) && n[0] == 10 && n[1] == 20 && n[2] == 300);
    CHECK(upd_parse_version("v0.7.0-rc1", n) && n[1] == 7);
    CHECK(upd_parse_version("v1.0.0+build.5", n));
    CHECK(!upd_parse_version("0.6.9", n));
    CHECK(!upd_parse_version("v0.6", n));
    CHECK(!upd_parse_version("v0.6.", n));
    CHECK(!upd_parse_version("v0..9", n));
    CHECK(!upd_parse_version("v0.6.9.1", n));
    CHECK(!upd_parse_version("v0.6.9 beta", n));
    CHECK(!upd_parse_version("v0.6.9-<script>", n));
    CHECK(!upd_parse_version("v0.6.9-abcdefghijklmnopq", n));   /* suffix too long */
    CHECK(!upd_parse_version("v1234567890.0.0", n));
    CHECK(!upd_parse_version("", n));
    /* comparison */
    CHECK(upd_newer("v0.7.0", "v0.6.9"));
    CHECK(upd_newer("v0.6.10", "v0.6.9"));
    CHECK(upd_newer("v1.0.0", "v0.99.99"));
    CHECK(!upd_newer("v0.6.9", "v0.6.9"));
    CHECK(!upd_newer("v0.6.9", "v0.6.10"));
    CHECK(!upd_newer("v0.6.8", "v0.6.9"));
    CHECK(!upd_newer("v0.7.0-rc1", "v0.7.0"));
    CHECK(!upd_newer("unknown", "v0.6.9"));
    CHECK(!upd_newer("v0.7.0", "garbage"));
    /* answers */
    CHECK(resp("HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\n\r\nv0.6.9", "v0.6.9"));
    CHECK(resp("HTTP/1.0 200\r\n\r\nv0.6.9\n", "v0.6.9"));
    CHECK(resp("HTTP/1.1 200 OK\nServer: x\n\n  v0.7.0-rc1 \r\n\r\n", "v0.7.0-rc1"));
    CHECK(resp("HTTP/1.0 404 Not Found\r\n\r\nv0.6.9", NULL));
    CHECK(resp("HTTP/1.0 2000 OK\r\n\r\nv0.6.9", NULL));
    CHECK(resp("HTTP/1.0 301 Moved\r\nLocation: https://x/\r\n\r\n", NULL));
    CHECK(resp("HTTP/1.0 200 OK\r\nContent-Type: text/html\r\n\r\n<html><body>v0.6.9</body></html>", NULL));
    CHECK(resp("HTTP/1.0 200 OK\r\n\r\n", NULL));
    CHECK(resp("HTTP/1.0 200 OK\r\nContent-Type: text/plain\r\n", NULL));   /* cut before the body */
    CHECK(resp("HTTP/1.0 200 OK\r\n\r\nv0.6.9\nv0.7.0", NULL));
    CHECK(resp("SSH-2.0-OpenSSH_9.6\r\n", NULL));
    CHECK(resp("v0.6.9", NULL));
    CHECK(resp("", NULL));
    {
        static const char nul[] = "HTTP/1.0 200 OK\r\n\r\nv0.6\0.9";
        char v[32];
        CHECK(!upd_parse_response(nul, (int)sizeof(nul) - 1, v, sizeof(v)));
    }
    {
        char big[5000], v[8];
        memset(big, 'v', sizeof(big));
        memcpy(big, "HTTP/1.0 200 OK\r\n\r\n", 19);
        CHECK(!upd_parse_response(big, (int)sizeof(big), v, sizeof(v)));
        CHECK(!upd_parse_response("HTTP/1.0 200 OK\r\n\r\nv10.20.30", 28, v, sizeof(v)));   /* longer than ver's room */
    }
    /* GitHub's release list: the highest non-draft version, its archive for the platform (not -debug, not the server) */
    {
#define AS(n, sz) "{\"name\":\"" n "\",\"size\":" #sz ",\"digest\":\"" DIG "\",\"uploader\":{\"login\":\"x\"}," \
                  "\"browser_download_url\":\"https://github.com/aikatore/recvx-enhanced-port/releases/download/" n "\"}"
#define REL(tag, draft, assets) "{\"tag_name\":\"" tag "\",\"draft\":" draft ",\"prerelease\":true,\"body\":\"a \\\"b\\\"\",\"assets\":[" assets "]}"
        static const char list[] = "[" REL("v0.7.2", "true", AS("recvx-enhanced-port-0.7.2-linux-i686.tar.gz", 5)) ","   /* a draft */
            REL("v0.6.11", "false", AS("recvx-enhanced-port-0.6.11-linux-i686.tar.gz", 6)) ","                           /* a later fix of an older line */
            REL("v0.7.1", "false", AS("recvx-enhanced-port-0.7.1-linux-i686-debug.tar.gz", 16) "," AS("recvx-server-0.7.1-linux-x86_64.tar.gz", 5) ","
                AS("recvx-enhanced-port-0.7.1-linux-i686.tar.gz", 3786735) "," AS("recvx-enhanced-port-0.7.1-windows-x86.zip", 3869834)) ","
            REL("nightly", "false", "") "," REL("v0.7.0", "false", "") "]";
        char v[32];
        BrdlAsset a;
        CHECK(upd_pick_release(list, (int)strlen(list), "-linux-i686", ".tar.gz", 0, v, sizeof(v), &a) && !strcmp(v, "v0.7.1"));
        CHECK(a.size == 3786735 && !strcmp(a.digest, DIG) && strstr(a.url, "/recvx-enhanced-port-0.7.1-linux-i686.tar.gz"));
        CHECK(upd_pick_release(list, (int)strlen(list), "-windows-x86", ".zip", 0, v, sizeof(v), &a) && a.size == 3869834);
        CHECK(upd_pick_release(list, (int)strlen(list), "-macos", ".zip", 0, v, sizeof(v), &a) && !strcmp(v, "v0.7.1") && !a.url[0]);   /* no archive */
        CHECK(!upd_pick_release(list, (int)strlen(list) - 1, "-linux-i686", ".tar.gz", 0, v, sizeof(v), &a));   /* cut */
        CHECK(!upd_pick_release("{\"message\":\"API rate limit exceeded\"}", 37, "-linux-i686", ".tar.gz", 0, v, sizeof(v), &a));
        CHECK(!upd_pick_release("[]", 2, "-linux-i686", ".tar.gz", 0, v, sizeof(v), &a));
        CHECK(!upd_pick_release("[" REL("nightly", "false", "") "]", (int)strlen("[" REL("nightly", "false", "") "]"), "-linux-i686", ".tar.gz", 0, v, sizeof(v), &a));
        CHECK(!upd_pick_release("<html>", 6, "-linux-i686", ".tar.gz", 0, v, sizeof(v), &a));
        {   /* a bad digest: the version, no archive */
            static const char bad[] = "[{\"tag_name\":\"v0.8.0\",\"draft\":false,\"assets\":[{\"name\":\"recvx-enhanced-port-0.8.0-linux-i686.tar.gz\","
                                      "\"size\":5,\"digest\":\"sha256:XYZ\",\"browser_download_url\":\"https://github.com/a\"}]}]";
            CHECK(upd_pick_release(bad, (int)strlen(bad), "-linux-i686", ".tar.gz", 0, v, sizeof(v), &a) && !strcmp(v, "v0.8.0") && !a.url[0]);
        }
    }
    per_arch();
    this_build();
    if (argc > 1) package_names(argv[1]);
    /* the archive's files that are installed */
    CHECK(upd_installable("recvx") && upd_installable("recvx.exe") && upd_installable("LICENSE") && upd_installable("CHANGELOG.md"));
    CHECK(upd_installable("recomplauncher.json"));
    CHECK(upd_installable("librecvx_biorand.so") && upd_installable("recvx_biorand.dll"));   /* (native BioRand's generator module, package.sh) */   /* (package.sh: RecompLauncher's file, kept current by our updater too) */
    CHECK(upd_installable("docs/USER_GUIDE.md") && upd_installable("mods/README.txt") && upd_installable("mods/textures/README.txt"));
    CHECK(!upd_installable("recvx.ini") && !upd_installable("save/recvx.ini") && !upd_installable("save/card0/x"));
    CHECK(!upd_installable("mods/biorand/x.dat") && !upd_installable("mods/textures/hd.png") && !upd_installable("mods/enemies.ini"));
    CHECK(!upd_installable("../recvx") && !upd_installable("docs/../../x") && !upd_installable("docs/./x") && !upd_installable("docs//x"));
    CHECK(!upd_installable("") && !upd_installable("docs\\x") && !upd_installable("C:/x") && !upd_installable("other/x"));
    if (fails) { printf("%d failed\n", fails); return 1; }
    printf("update: all passed\n");
    return 0;
}

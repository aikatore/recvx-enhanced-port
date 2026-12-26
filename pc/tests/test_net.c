/* Co-op networking (pc/src/net): hosting on a port another socket holds fails as "in use" and
   leaves nothing open; the port mapping can be started and stopped again after its worker has
   finished (it used to free its job while still current: the next stop wrote into freed memory).
   No traffic: automatic mapping off. */
#include "../src/net/net.h"
#include <SDL3/SDL.h>
#include <stdio.h>
#include <string.h>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
#endif
#define CHECK(x) do { if (!(x)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #x); return 1; } } while (0)

void host_log(const char* fmt, ...) { (void)fmt; }

int main(void)
{
    struct sockaddr_in a;
    socklen_t al = sizeof(a);
    PortmapStatus st;
    int s, port, k;
    CHECK(net_open(0) == 1);   /* also starts Winsock */
    net_close();
    s = (int)socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    memset(&a, 0, sizeof(a));
    a.sin_family = AF_INET;
    CHECK(bind(s, (struct sockaddr*)&a, sizeof(a)) == 0 && getsockname(s, (struct sockaddr*)&a, &al) == 0);
    port = ntohs(a.sin_port);
    CHECK(net_open(port) == NET_IN_USE);
    CHECK(net_recv(&(NetAddr){ 0 }, &k, sizeof(k)) == -1);   /* nothing left open */
    CHECK(net_open(0) == 1);   /* a retry on another port */
    {   /* arrival time: a datagram to ourselves read 50 ms after it came is stamped when it came (the socket's first
           may not be: net_rx_exact says so, and the second is) */
        NetAddr me;
        char b[8];
        uint64_t sent = 0, age = 0;
        CHECK(net_resolve("127.0.0.1", net_local_port(), &me));
        for (k = 0; k < 2; k++) {
            sent = net_us();
            CHECK(net_send(&me, "ping", 4));
            SDL_Delay(50);
            CHECK(net_recv(&me, b, sizeof(b)) == 4);
            age = net_us() - net_rx_us();
            printf("net: arrival %.2f ms after sending, read %.2f ms later%s\n", (net_rx_us() - sent) / 1000.0, age / 1000.0, net_rx_exact() ? "" : " (not exact)");
            if (net_rx_exact()) break;
        }
        CHECK(net_rx_exact() && net_rx_us() >= sent && age >= 45000 && age < 1000000);
        /* a datagram bigger than the buffer does not stop the read loop (Windows: WSAEMSGSIZE is
           skipped; elsewhere it comes truncated): the one behind it is read */
        {
            static char big[1500];
            int got = 0;
            CHECK(net_send(&me, big, sizeof(big)) && net_send(&me, "pong", 4));
            SDL_Delay(20);
            for (k = 0; k < 2 && !got; k++) got = net_recv(&me, b, sizeof(b)) == 4 && !memcmp(b, "pong", 4);
            CHECK(got);
        }
#ifndef _WIN32
        {   /* the system took the socket away (iOS, the app in the background): the next read opens one on the same port */
            int was = net_local_port(), fd;
            for (fd = 3; fd < 256; fd++) {
                al = sizeof(a);
                if (!getsockname(fd, (struct sockaddr*)&a, &al) && ntohs(a.sin_port) == was) close(fd);
            }
            CHECK(!net_local_port() && net_recv(&me, b, sizeof(b)) == -1 && net_local_port() == was);
            CHECK(net_send(&me, "back", 4));
            SDL_Delay(20);
            CHECK(net_recv(&me, b, sizeof(b)) == 4 && !memcmp(b, "back", 4));
        }
#endif
    }
    net_close();
    for (k = 0; k < 3; k++) {   /* start, let the worker finish, stop: its job must be gone */
        int ms;
        portmap_start(port, 0);
        for (ms = 0; ms < 3000; ms += 10) {
            portmap_status(&st);
            if (st.msg[0]) break;
            SDL_Delay(10);
        }
        CHECK(st.msg[0] && st.state == PM_OFF);
        SDL_Delay(50);
        portmap_stop();
        portmap_status(&st);
        CHECK(!st.msg[0]);
    }
    {   /* Hide IP addresses: addresses and the given host names masked, ports, codes and versions kept */
        const char* hosts[] = { "my.host.example:7140#ABCD-EFGH", "K7QM-3XRA", "localhost:1", NULL };
        char o[200], t[8];
        CHECK(!strcmp(net_mask_addrs("connected to 192.168.1.20:7140, ping 5 ms", NULL, NULL, o, sizeof(o)), "connected to xxx.xxx.xxx.xxx:7140, ping 5 ms"));
        CHECK(!strcmp(net_mask_addrs("LAN 10.0.0.2:7140   PUBLIC 84.1.2.3:7140   CODE K7QM-3XRA", hosts, NULL, o, sizeof(o)),
                      "LAN xxx.xxx.xxx.xxx:7140   PUBLIC xxx.xxx.xxx.xxx:7140   CODE K7QM-3XRA"));
        CHECK(!strcmp(net_mask_addrs("looking up the host my.host.example", hosts, NULL, o, sizeof(o)), "looking up the host xxx.xxx.xxx.xxx"));
        CHECK(!strcmp(net_mask_addrs("my.host.example:7140#ABCD-EFGH", hosts, NULL, o, sizeof(o)), "xxx.xxx.xxx.xxx:7140#ABCD-EFGH"));
        CHECK(!strcmp(net_mask_addrs("localhost:1 version 0.6.4 room 1234.5", hosts, NULL, o, sizeof(o)), "localhost:1 version 0.6.4 room 1234.5"));
        CHECK(!strcmp(net_mask_addrs("1.2.3.4", NULL, NULL, t, sizeof(t)), "xxx.xxx"));   /* cut to the buffer */
        {   /* the co-op server is kept by name, alone; a numeric one (a home's, self-hosted) masked as any; the partner's addresses masked */
            const char* keep[] = { "eu.cvxenhanced.de", "5.6.7.8:7141", "my-server.example:7141", NULL };
            CHECK(!strcmp(net_mask_addrs("No reply from co-op server eu.cvxenhanced.de. Peer 9.9.9.9:7140", hosts, keep, o, sizeof(o)),
                          "No reply from co-op server eu.cvxenhanced.de. Peer xxx.xxx.xxx.xxx:7140"));
            CHECK(!strcmp(net_mask_addrs("server 5.6.7.8:7141 peer 5.6.7.80:7140 15.6.7.8", NULL, keep, o, sizeof(o)),
                          "server xxx.xxx.xxx.xxx:7141 peer xxx.xxx.xxx.xxx:7140 xxx.xxx.xxx.xxx"));
            CHECK(!strcmp(net_mask_addrs("Contacting co-op server my-server.example:7141...", NULL, keep, o, sizeof(o)),
                          "Contacting co-op server my-server.example:7141..."));
            CHECK(!strcmp(net_mask_addrs("eu.cvxenhanced.de:7141", NULL, keep, t, sizeof(t)), "eu.cvxe"));   /* cut to the buffer */
            CHECK(net_numeric_host("5.6.7.8:7141") && net_numeric_host("5.6.") && !net_numeric_host("eu.cvxenhanced.de") && !net_numeric_host("")
                  && !net_numeric_host("5.6.7.8a"));
        }
    }
    printf("net: ok\n");
    return 0;
}

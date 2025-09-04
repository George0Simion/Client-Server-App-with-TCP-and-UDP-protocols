#include <stdio.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/select.h>
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <unistd.h>
#include <poll.h>
#include "protocols.h"
#include <stdlib.h>

#define MAX_SEGMENTS  64   /* enough for MAX_TOPIC/#levels */

/* recursive helper */
static bool matchTopicLevels(char **filterParts, int numFilterParts, char **topicParts, int numTopicParts, int filterIndex, int topicIndex)
{
    // if we’ve used up all filter parts -> we match only if topic is also done.
    if (filterIndex == numFilterParts) {
        return (topicIndex == numTopicParts);
    }

    // * matches zero or more topic parts
    if (strcmp(filterParts[filterIndex], "*") == 0) {
        for (int skip = topicIndex; skip <= numTopicParts; ++skip) {
            if (matchTopicLevels(filterParts, numFilterParts, topicParts, numTopicParts, filterIndex + 1, skip)) {
                return true;
            }
        }
        return false;
    }

    // if we still have filter parts but no more topic parts -> fail
    if (topicIndex == numTopicParts) {
        return false;
    }

    // + exactly one topic part
    if (strcmp(filterParts[filterIndex], "+") == 0) {
        return matchTopicLevels(filterParts, numFilterParts, topicParts, numTopicParts, filterIndex+1, topicIndex + 1);
    }

    // must match exactly
    if (strcmp(filterParts[filterIndex], topicParts[topicIndex]) != 0) {
        return false;
    }

    // advance both pointers and continue
    return matchTopicLevels(filterParts, numFilterParts, topicParts, numTopicParts, filterIndex + 1, topicIndex + 1);
}

bool topic_match(const char *filter, const char *topic)
{
    // make writable copies by /
    char filterBuf[MAX_TOPIC + 1], topicBuf[MAX_TOPIC + 1];
    strncpy(filterBuf, filter, MAX_TOPIC)[MAX_TOPIC] = '\0';
    strncpy(topicBuf, topic, MAX_TOPIC)[MAX_TOPIC] = '\0';

    // split into arrays
    char *filterParts[MAX_SEGMENTS];
    char *topicParts[MAX_SEGMENTS];
    int  filterCount = 0, topicCount = 0;
    char *saveptr;

    // use strtok_r() to split the strings into parts
    for (char *p = strtok_r(filterBuf, "/", &saveptr); p && filterCount < MAX_SEGMENTS; p = strtok_r(NULL, "/", &saveptr)) {
        filterParts[filterCount++] = p;
    }

    for (char *p = strtok_r(topicBuf, "/", &saveptr); p && topicCount < MAX_SEGMENTS; p = strtok_r(NULL, "/", &saveptr)) {
        topicParts[topicCount++] = p;
    }

    // recursive matching
    return matchTopicLevels(filterParts, filterCount, topicParts, topicCount, 0, 0);
}

int main(int argc, char *argv[]) {
    DIE(argc != 2, "Usage: %s <port>\n");
    int ret;

    /* disable buffering */
    ret = setvbuf(stdout, NULL, _IONBF, BUFSIZ);
    DIE(ret, "setvbuf");

    uint16_t port = atoi(argv[1]);

    /* create socket */
    int udp_sockfd = socket(AF_INET, SOCK_DGRAM, 0);
    DIE(udp_sockfd < 0, "socket_udp");

    int tcp_sockfd = socket(AF_INET, SOCK_STREAM, 0);
    DIE(tcp_sockfd < 0, "socket_tcp");

    /* disable naggle */
    int opt = 1;
    ret = setsockopt(tcp_sockfd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));
    DIE(ret, "setsockopt");

    /* make socket reusable */
    ret = setsockopt(udp_sockfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    DIE(ret < 0, "setsockopt(SO_REUSEADDR) udp");
    ret = setsockopt(tcp_sockfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
    DIE(ret < 0, "setsockopt(SO_REUSEADDR) tcp");

    /* creating the server address */
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);

    ret = bind(udp_sockfd, (struct sockaddr *)&addr, sizeof(addr));
    DIE(ret, "bind_udp");

    ret = bind(tcp_sockfd, (struct sockaddr *)&addr, sizeof(addr));
    DIE(ret, "bind_tcp");

    ret = listen(tcp_sockfd, 32);
    DIE(ret, "listen");

    /* create the epoll */
    struct pollfd fds[32];
    int nfds = 3;

    fds[0].fd = STDIN_FILENO;
    fds[0].events = POLLIN;

    fds[1].fd = tcp_sockfd;
    fds[1].events = POLLIN;

    fds[2].fd = udp_sockfd;
    fds[2].events = POLLIN;

    /* create the clients array */
    struct client *clients = calloc(1, sizeof(struct client));
    int client_count = 0;

    while (1) {
        ret = poll(fds, nfds, -1);
        DIE(ret < 0, "poll");

        /* notif from stdin */
        if (fds[0].revents & POLLIN) {
            /* the server can only get the exit command from stdin */
            char buffer[10];
            fgets(buffer, sizeof(buffer), stdin);

            /* all the clients must get shut */
            if (strncmp(buffer, "exit", 4) == 0) {
                for (int i = 1; i < nfds; i++) {
                    close(fds[i].fd);
                }
                break;
            }
        }

        /* notif from tcp socket */
        if (fds[1].revents & POLLIN) {
            struct sockaddr_in client_addr;
            socklen_t addr_len = sizeof(client_addr);
            int client_sockfd = accept(tcp_sockfd, (struct sockaddr*)&client_addr, &addr_len);
            DIE(client_sockfd < 0, "accept");

            /* disable naggle */
            ret = setsockopt(client_sockfd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));
            DIE(ret, "setsockopt");

            /* make socket reusable */
            ret = setsockopt(client_sockfd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));
            DIE(ret, "setsockopt");

            /* get the client id */ 
            char client_id[MAX_ID + 1] = {0};
            ret = recv(client_sockfd, client_id, MAX_ID, 0);
            DIE(ret < 0, "recv");
            client_id[MAX_ID] = '\0';

            /* search for the client */
            int slot = -1;
            for (int i = 0; i < client_count; i++) {
                if (strcmp(clients[i].id, client_id) == 0) {
                    slot = i;
                    break;
                }
            }

            if (slot != -1) {
                /* client was found -> check if online or not */

                if (clients[slot].connected) {
                    /* client with the id is still online */
                    printf("Client %s already connected.\n", client_id);
                    close(client_sockfd);
                    continue;

                } else {
                    /* client not online -> make it online */
                    clients[slot].connected = true;
                    clients[slot].fd = client_sockfd;

                    fds[slot + 3].fd = client_sockfd;
                    fds[slot + 3].events = POLLIN;
                    fds[slot + 3].revents = 0;

                    printf("New client %s connected from %s:%hu.\n",
                        client_id,
                        inet_ntoa(client_addr.sin_addr),
                        ntohs(client_addr.sin_port));
                }

            } else {
                /* new client */
                clients = realloc(clients, (client_count + 1) * sizeof(struct client));
                DIE(clients == NULL, "realloc");

                slot = client_count;

                clients[slot].fd = client_sockfd;
                clients[slot].addr = client_addr;
                clients[slot].nr_subs = 0;
                strcpy(clients[slot].id, client_id);
                clients[slot].connected = true;
                client_count++;

                fds[nfds].fd = client_sockfd;
                fds[nfds].events = POLLIN;
                fds[nfds].revents = 0;
                nfds++;

                printf("New client %s connected from %s:%hu.\n",
                    client_id,
                    inet_ntoa(client_addr.sin_addr),
                    ntohs(client_addr.sin_port));
            }
        }


        /* notif from udp socket */
        if (fds[2].revents & POLLIN) {
            struct sockaddr_in client_addr;
            socklen_t addr_len = sizeof(client_addr);
            char buffer[1600] = {0};

            /* receive the message */
            ret = recvfrom(udp_sockfd, buffer, sizeof(buffer), 0, (struct sockaddr *)&client_addr, &addr_len);
            DIE(ret < 0, "recvfrom");

            struct udp_pkt *udp_pkt = (struct udp_pkt *)buffer;

            /* create the message to send to the tcp clients */
            struct message msg;
            memset(&msg, 0, sizeof(msg));
            strcpy(msg.ip, inet_ntoa(client_addr.sin_addr));
            msg.port = client_addr.sin_port;
            msg.type = udp_pkt->type;
            memset(msg.payload, 0, sizeof(msg.payload));
            memcpy(msg.payload, udp_pkt->payload, sizeof(udp_pkt->payload));
            memset(msg.topic, 0, sizeof(msg.topic));
            strcpy(msg.topic, udp_pkt->topic);
            msg.topic[MAX_TOPIC] = '\0';

            /* send the message to all the tcp clients */
            for (int i = 0; i < client_count; i++) {
                bool sent = false;
                for (int j = 0; j < clients[i].nr_subs && !sent; j++) {
                    if (topic_match(clients[i].topics[j], udp_pkt->topic) && clients[i].connected) {
                        /* send the message to the client */
                        struct tcp_pkt tcp_pkt;
                        memset(&tcp_pkt, 0, sizeof(tcp_pkt));
                        tcp_pkt.len = sizeof(msg);
                        tcp_pkt.type = udp_pkt->type;
                        memset(tcp_pkt.payload, 0, sizeof(tcp_pkt.payload));
                        memcpy(tcp_pkt.payload, &msg, sizeof(msg));

                        ret = send(clients[i].fd, &tcp_pkt, sizeof(struct tcp_pkt), 0);
                        DIE(ret < 0, "send");

                        sent = true;
                    }
                }
            }
        }

        /* notif from tcp clients */
        for (int i = 3; i < nfds; i++) {
            if (fds[i].revents & POLLIN) {
                int client_sockfd = fds[i].fd;
                struct udp_pkt pkt;
                int client_index = i - 3;

                ret = recv(client_sockfd, &pkt, sizeof(pkt), 0);

                if (ret <= 0) {
                    /* client disconnected */
                    printf("Client %s disconnected.\n", clients[client_index].id);

                    close(client_sockfd);
                    clients[client_index].connected = false;

                    /* removing the fd from the list */
                    fds[i].fd = -1;

                    continue;
                }

                if (pkt.type == 1) {
                    /* subscribe */
                    /* add topic if not already present */

                    int found = 0;
                    for (int j = 0; j < clients[client_index].nr_subs; j++) {
                        if (strcmp(clients[client_index].topics[j], pkt.topic) == 0) {
                            found = 1;
                            break;
                        }
                    }

                    if (!found) {
                        clients[client_index].topics = realloc(clients[client_index].topics, (clients[client_index].nr_subs + 1) * MAX_TOPIC);
                        strcpy(clients[client_index].topics[clients[client_index].nr_subs], pkt.topic);
                        clients[client_index].nr_subs++;
                    }

                } else if (pkt.type == 2) {
                    /* unsubscribe */

                    for (int j = 0; j < clients[client_index].nr_subs; j++) {
                        if (strncmp(clients[client_index].topics[j], pkt.topic, sizeof(pkt.topic)) == 0) {
                            strcpy(clients[client_index].topics[j], clients[client_index].topics[clients[client_index].nr_subs - 1]);
                            clients[client_index].topics = realloc(clients[client_index].topics, (clients[client_index].nr_subs - 1) * MAX_TOPIC);
                            clients[client_index].nr_subs--;
                            break;
                        }
                    }

                }
            }
        }
    }

    /* free the clients */
    for (int i = 0; i < client_count; i++) {
        free(clients[i].topics);
    }
    free(clients);

    fflush(stdout);
    close(udp_sockfd);
    close(tcp_sockfd);

    return 0;
}
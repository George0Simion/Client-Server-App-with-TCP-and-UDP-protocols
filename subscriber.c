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

int main(int argc, char *argv[]) {
    DIE(argc != 4, "Usage: %s <ID_CLIENT> <IP_SERVER> <PORT_SERVER>\n");

    int ret;
    char *id_client = argv[1];
    char *ip_server = argv[2];
    uint16_t port_server = atoi(argv[3]);

    /* disable buffering */
    ret = setvbuf(stdout, NULL, _IONBF, BUFSIZ);
    DIE(ret, "setvbuf");

    /* create socket */
    int sockfd = socket(AF_INET, SOCK_STREAM, 0);
    DIE(sockfd < 0, "socket");

    /* disable nagle */
    int opt = 1;
    ret = setsockopt(sockfd, IPPROTO_TCP, TCP_NODELAY, &opt, sizeof(opt));
    DIE(ret, "setsockopt");

    /* creating the epoll */
    struct pollfd fds[2];
    fds[0].fd = STDIN_FILENO;
    fds[0].events = POLLIN;

    fds[1].fd = sockfd;
    fds[1].events = POLLIN;

    /* connect to server */
    struct sockaddr_in addr;
    memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port_server);
    inet_aton(ip_server, &addr.sin_addr);

    ret = connect(sockfd, (struct sockaddr *)&addr, sizeof(addr));
    DIE(ret, "connect");

    ret = send(sockfd, id_client, strlen(id_client), 0);
    DIE(ret < 0, "send");

    while (1) {
        ret = poll(fds, 2, -1);

        /* command from stdin */
        if (fds[0].revents & POLLIN) {  
            char buffer[1500];
            fgets(buffer, sizeof(buffer), stdin);

            if (strncmp(buffer, "exit", 4) == 0) {
                /* exit */
                break;
            }

            if (strncmp(buffer, "subscribe", 9) == 0) {
                /* subscribe to topic */
                char *topic = strtok(buffer + 10, " \n");

                struct udp_pkt pkt = {0};
                strcpy(pkt.topic, topic);
                pkt.type = 1; // 1 = subscribe

                ret = send(sockfd, &pkt, sizeof(pkt), 0);
                DIE(ret < 0, "send");

                printf("Subscribed to topic %s\n", topic);
            }

            if (strncmp(buffer, "unsubscribe", 11) == 0) {
                /* unsubscribe from topic */
                char *topic = strtok(buffer + 12, " \n");

                struct udp_pkt pkt = {0};
                strncpy(pkt.topic, topic, MAX_TOPIC);
                pkt.type = 2;  // 2 = unsubscribe

                ret = send(sockfd, &pkt, sizeof(pkt), 0);
                DIE(ret < 0, "send");

                printf("Unsubscribed from topic %s\n", topic);
            }
        }
        
        /* notifications from the server */
        if (fds[1].revents & POLLIN) {
            struct tcp_pkt pkt;

            ret = recv(sockfd, &pkt, sizeof(pkt), 0);
            if (ret == 0) {
                break;
            }
            DIE(ret < 0, "recv");

            /* extracting the message */
            struct message *msg = (struct message *)pkt.payload;

            /* parsing the message */
            switch (msg->type) {
                case 0: {  /* INT */
                    bool is_neg;
                    uint32_t net_int;
                    int32_t host_int;

                    memcpy(&is_neg, &msg->payload[0], 1);
                    memcpy(&net_int, &msg->payload[1], sizeof(net_int));
                    host_int = (int32_t)ntohl(net_int);

                    if (is_neg) {
                        host_int = -host_int;
                    }

                    printf("%s:%hu - %s - INT - %d\n", msg->ip, ntohs(msg->port), msg->topic, host_int);
                    
                    break;
                }

                case 1: {  /* SHORT_REAL */
                    uint16_t net_short;
                    unsigned short host_short;
                    memcpy(&net_short, msg->payload, sizeof(net_short));
                    host_short = ntohs(net_short);

                    if (host_short % 100 == 0) {
                        /* no fractional part */
                        printf("%s:%hu - %s - SHORT_REAL - %u\n", msg->ip, ntohs(msg->port), msg->topic, host_short / 100);

                    } else {
                        /* two decimal places */
                        printf("%s:%hu - %s - SHORT_REAL - %.2f\n", msg->ip, ntohs(msg->port), msg->topic, host_short / 100.0);
                    }
                    
                    break;
                }

                case 2: {  /* FLOAT */
                    bool neg_flag;
                    uint32_t net_float;
                    uint8_t pow10;
                    double host_float;

                    memcpy(&neg_flag, &msg->payload[0], 1);
                    memcpy(&net_float, &msg->payload[1], sizeof(net_float));
                    pow10 = msg->payload[5];
                    host_float = (double)ntohl(net_float);

                    for (uint8_t i = 0; i < pow10; i++){
                        host_float /= 10.0;
                    }

                    if (neg_flag) {
                        host_float = -host_float;
                    }

                    printf("%s:%hu - %s - FLOAT - %.*f\n", msg->ip, ntohs(msg->port), msg->topic, pow10, host_float);

                    break;
                }

                case 3: {  /* STRING */
                    printf("%s:%hu - %s - STRING - %s\n", msg->ip, ntohs(msg->port), msg->topic, (char*)msg->payload);

                    break;
                }

                default:
                    /* unknown type */
                    break;
            }
        }
    }

    close(sockfd);
    return 0;
}
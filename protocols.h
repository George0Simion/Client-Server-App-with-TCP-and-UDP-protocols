#ifndef _PROTOCOLS_H
#define _PROTOCOLS_H

#include <stdio.h>
#include <stdlib.h>
#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#define MAX_TOPIC 50
#define MAX_PAYLOAD 1500
#define MAX_ID 10

#define DIE(assertion, call_description)                                       \
  do {                                                                         \
    if (assertion) {                                                           \
      fprintf(stderr, "(%s, %d): ", __FILE__, __LINE__);                       \
      perror(call_description);                                                \
      exit(EXIT_FAILURE);                                                      \
    }                                                                          \
  } while (0)

struct message {
    char topic[MAX_TOPIC]; // topic name
    char ip[16]; // client ip
    uint16_t port; // client port
    uint8_t type; // message type
    unsigned char payload[MAX_PAYLOAD]; // message payload
};

/* struct fro tcp packets */
struct tcp_pkt {
    uint16_t len; // length of the message
    unsigned char payload[sizeof(struct message)]; // message payload
    uint8_t type; // message type
};

/* struct for udp packets */
struct udp_pkt {
    char topic[MAX_TOPIC]; // topic name
    uint8_t type; // message type
    unsigned char payload[MAX_PAYLOAD]; // message payload
};

struct client {
    char id[MAX_ID];
    uint32_t fd;
    struct sockaddr_in addr;
    uint8_t nr_subs;
    bool connected;
    char (*topics)[MAX_TOPIC];
};

#endif
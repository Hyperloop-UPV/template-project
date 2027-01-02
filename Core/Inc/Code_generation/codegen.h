#ifndef CODEGEN_H
#define CODEGEN_H

#include "viclib.h"
#include <ctype.h>

typedef struct {
    char **items;
    size_t count;
    size_t capacity;
} StringList;

typedef enum {
    // default to none when didn't parse anything, so error
    MeasurementKind_None = 0,
    MeasurementKind_Uint8,
    MeasurementKind_Uint16,
    MeasurementKind_Uint32,
    MeasurementKind_Uint64,
    MeasurementKind_Sint8,
    MeasurementKind_Sint16,
    MeasurementKind_Sint32,
    MeasurementKind_Sint64,
    MeasurementKind_Float32,
    MeasurementKind_Float64,
    MeasurementKind_Bool,
    MeasurementKind_Enum,
} MeasurementKind;

typedef enum {
    // default to none when didn't parse anything, so error
    ProtectionKind_None = 0,
    ProtectionKind_Equal,
    ProtectionKind_NotEqual,
    ProtectionKind_Range,
    ProtectionKind_Below,
    ProtectionKind_Above,
} ProtectionKind;

typedef struct {
    ProtectionKind kind;
    double value[2];
    // time in us
    int64_t time;
    bool shouldFault;
} Protection;

typedef struct {
    uint16_t id;
    char *alias;
    char *name;
    MeasurementKind kind;
    StringList enumValues;
    struct {
        Protection items[8];
        size_t count;
    } protections;
} Measurement;

typedef struct {
    Measurement *items;
    size_t count;
    size_t capacity;
} MeasurementList;

// used for both packets and orders
// an order is just a packet with "type": "order" instead of "data"
typedef struct {
    uint16_t id;
    char *name;
    // period in us
    int64_t period;
    // orders don't require variables, packets do
    // hashmap too to keep some relation to measurements instead of using a linear search?
    // probably not needed idk
    StringList variables;
    char *socket;
} Packet;

typedef struct {
    Packet *items;
    size_t count;
    size_t capacity;
} PacketList;

typedef struct {
    char *type;
    char *name;
    char *remote_ip;
    uint16_t port;
} Socket;

typedef struct {
    Socket *items;
    size_t count;
    size_t capacity;
} SocketList;

typedef struct {
    memory_arena *arena;

    // boards.json
    uint16_t board_id;
    char *board_ip;
    char *board_mac;

    vl_file_paths measurements_files;
    vl_file_paths packets_files;
    vl_file_paths sockets_files;

    // general_info.json
    uint16_t tcp_client_port;
    uint16_t tcp_server_port;
    uint16_t udp_port;
    uint16_t sntp_port;
    uint16_t tftp_port;

    struct {
        uint16_t info;
        uint16_t warning;
        uint16_t fault;
        uint16_t panic;

        uint16_t state_space;
        uint16_t remove_state_order;
        uint16_t add_state_order;
        uint16_t blcu_ack;
    } message_ids;

    MeasurementList measurements;
    PacketList packets;
    PacketList orders;
    SocketList sockets;
} Codegen_Data;

const char *MeasurementKindToString(Measurement *meas);
const char *ProtectionKindToString(ProtectionKind kind);

#endif // CODEGEN_H
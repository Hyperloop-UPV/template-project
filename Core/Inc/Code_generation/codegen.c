// 64 MB
#define VICLIB_TEMP_SIZE (64*1024*1024)
#define VICLIB_IMPLEMENTATION
#include "viclib.h"
#include <ctype.h>

/*
Usage: argv[0] <board_name>
*/
void Usage(const char *program)
{
    printf("Usage: %s <board_name>\n"
           "board_name being a board to search for in JSON_ADE", program);
}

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

char* FindBoardJson(const char *board, string_builder *sb)
{
    if(!SbReadEntireFile("boards.json", sb)) {
        fprintf(stderr, "[ERROR] Could not read file %s\n", "boards.json");
        return 0;
    }

    fprintf(stderr,
        "[DEBUG] Read from file %s:\n"
        "%.*s",
        "boards.json",
        (int)sb->count, sb->items
    );

    vl_serialize_context ctx = GetDeserializeContext(SerializeType_JSON, .buffer = sb->items, .buffer_size = sb->count);

    VL_ObjectBegin(&ctx);
    view attr = {0};
    view boardView = ViewFromCstr(board);
    while(VL_AttributeNameView(&ctx, &attr)) {
        if(ViewEq(attr, boardView)) {
            char *file;
            if(!VL_SerializeOpString(&ctx, &file)) {
                fprintf(stderr, "[ERROR] Missing the value for key \""VIEW_FMT"\" in file %s\n", VIEW_ARG(attr), "boards.json");
                return 0;
            }
            sb->count = 0;
            return file;
        } else {
            view file;
            if(!VL_SerializeOpView(&ctx, &file)) {
                fprintf(stderr, "[ERROR] Missing the value for key \""VIEW_FMT"\" in file %s\n", VIEW_ARG(attr), "boards.json");
                return 0;
            }
        }

        attr.count = 0;
    }

    sb->count = 0;
    return 0;
}

// checks if it's a valid C variable name
bool CheckIdentifier(char *identifier)
{
    if(!identifier || identifier[0] == '\0') {
        return false;
    }

    bool ok = (identifier[0] == '_') ||
        (identifier[0] >= 'a' && identifier[0] <= 'z') ||
        (identifier[0] >= 'A' && identifier[0] <= 'Z');

    for(identifier++; ok && *identifier; identifier++) {
        ok = (identifier[0] == '_') ||
             (identifier[0] >= 'a' && identifier[0] <= 'z') ||
             (identifier[0] >= 'A' && identifier[0] <= 'Z') ||
             (identifier[0] >= '0' && identifier[0] <= '9');
    }

    return ok;
}

// Ada_Case
char *MakeAdaCase(const char *identifier)
{
    if(!identifier || (identifier[0] == '\0')) {
        return 0;
    }

    size_t idLen = strlen(identifier);

    // every single character gets an '_' after + '\0'
    char *result = VL_TempAlloc(idLen * 2 + 1, .Alignment = 1);

    size_t out = 0;
    bool atWordStart = true;

    for(size_t i = 0; i < idLen; i++) {
        uint8_t c = (uint8_t)identifier[i];
        uint8_t prev = (i > 0) ? (uint8_t)identifier[i - 1] : 0;
        uint8_t next = (i + 1 < idLen) ? (uint8_t)identifier[i + 1] : 0;

        if(c == '_') {
            if(out > 0 && result[out - 1] != '_') {
                result[out++] = '_';
            }
            atWordStart = true;
            continue;
        }

        bool newWord = false;

        if(i > 0 && prev != '_') {
            if(isupper(c) && (islower(prev) || isdigit(prev))) {
                // someCase -> Some_Case
                newWord = true;
            } else if(isupper(c) && isupper(prev) && islower(next)) {
                // HTTPServer -> Http_Server
                newWord = true;
            }
        }

        if(newWord) {
            if(out > 0 && result[out - 1] != '_') {
                result[out++] = '_';
            }
            atWordStart = true;
        }

        if(atWordStart) {
            result[out++] = (char)toupper(c);
        } else {
            result[out++] = (char)tolower(c);
        }

        atWordStart = false;
    }

    result[out] = '\0';
    return result;
}

const char *MeasurementKindToString(Measurement *meas)
{
    switch(meas->kind) {
        case MeasurementKind_Uint8: return "uint8_t";
        case MeasurementKind_Uint16: return "uint16_t";
        case MeasurementKind_Uint32: return "uint32_t";
        case MeasurementKind_Uint64: return "uint64_t";
        case MeasurementKind_Sint8: return "int8_t";
        case MeasurementKind_Sint16: return "int16_t";
        case MeasurementKind_Sint32: return "int32_t";
        case MeasurementKind_Sint64: return "int64_t";
        case MeasurementKind_Float32: return "float";
        case MeasurementKind_Float64: return "double";
        case MeasurementKind_Bool: return "bool";
        case MeasurementKind_Enum: return MakeAdaCase(meas->alias);
        case MeasurementKind_None: return "unknown_type";
    }
    return "unknown_type";
}

const char *ProtectionKindToString(ProtectionKind kind)
{
    switch(kind) {
        case ProtectionKind_Equal: return "equals";
        case ProtectionKind_NotEqual: return "not_equals";
        case ProtectionKind_Range: return "range";
        case ProtectionKind_Below: return "below";
        case ProtectionKind_Above: return "above";
        case ProtectionKind_None: return "unknown_type";
    }
    return "unknown_type";
}

bool ParseGeneralInfoJSON(Codegen_Data *data, char *file, string_builder *sb)
{
    if(!SbReadEntireFile(file, sb)) {
        fprintf(stderr, "[ERROR] Could not read file %s\n", file);
        return false;
    }

    vl_serialize_context ctx = GetDeserializeContext(SerializeType_JSON, .buffer = sb->items, .buffer_size = sb->count);

    VL_ObjectBegin(&ctx);
    view attr = {0};
    view viewVal;
    int64_t intVal;

    while(VL_AttributeNameView(&ctx, &attr)) {
        if(ViewEq(attr, VIEW_STATIC("ports"))) {
            VL_ObjectBegin(&ctx);
            attr.count = 0;
            while(VL_AttributeNameView(&ctx, &attr)) {
                if(ViewEq(attr, VIEW_STATIC("TCP_CLIENT"))) {
                    if(!VL_SerializeOpInt(&ctx, &intVal)) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 65535] for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }
                    
                    if(intVal > 0xFFFF) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 65535] for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }

                    data->tcp_client_port = (uint16_t)intVal;
                } else if(ViewEq(attr, VIEW_STATIC("TCP_SERVER"))) {
                    if(!VL_SerializeOpInt(&ctx, &intVal)) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 65535] for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }
                    
                    if(intVal > 0xFFFF) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 65535] for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }

                    data->tcp_server_port = (uint16_t)intVal;
                } else if(ViewEq(attr, VIEW_STATIC("UDP"))) {
                    if(!VL_SerializeOpInt(&ctx, &intVal)) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 65535] for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }
                    
                    if(intVal > 0xFFFF) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 65535] for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }

                    data->udp_port = (uint16_t)intVal;
                } else if(ViewEq(attr, VIEW_STATIC("SNTP"))) {
                    if(!VL_SerializeOpInt(&ctx, &intVal)) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 65535] for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }
                    
                    if(intVal > 0xFFFF) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 65535] for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }

                    data->sntp_port = (uint16_t)intVal;
                } else if(ViewEq(attr, VIEW_STATIC("TFTP"))) {
                    if(!VL_SerializeOpInt(&ctx, &intVal)) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 65535] for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }
                    
                    if(intVal > 0xFFFF) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 65535] for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }

                    data->tftp_port = (uint16_t)intVal;
                } else {
                    VL_Log(VL_INFO, "Ignored unknown attribute " VIEW_FMT, VIEW_ARG(attr));
                }

                attr.count = 0;
            }

            VL_ObjectEnd(&ctx);
        } else if(ViewEq(attr, VIEW_STATIC("addresses"))) {
            // ignore...
            VL_ObjectBegin(&ctx);
            VL_AttributeNameView(&ctx, &attr);
            VL_SerializeOpView(&ctx, &viewVal);
            VL_ObjectEnd(&ctx);
        } else if(ViewEq(attr, VIEW_STATIC("message_ids"))) {
            VL_ObjectBegin(&ctx);
            attr.count = 0;
            while(VL_AttributeNameView(&ctx, &attr)) {
                if(ViewEq(attr, VIEW_STATIC("info"))) {
                    if(!VL_SerializeOpInt(&ctx, &intVal)) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 65535] for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }
                    
                    if(intVal >= 8192) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }

                    data->message_ids.info = (uint16_t)intVal;
                } else if(ViewEq(attr, VIEW_STATIC("warning"))) {
                    if(!VL_SerializeOpInt(&ctx, &intVal)) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }
                    
                    if(intVal >= 8192) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }

                    data->message_ids.warning = (uint16_t)intVal;
                } else if(ViewEq(attr, VIEW_STATIC("fault"))) {
                    if(!VL_SerializeOpInt(&ctx, &intVal)) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }
                    
                    if(intVal >= 8192) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }

                    data->message_ids.fault = (uint16_t)intVal;
                } else if(ViewEq(attr, VIEW_STATIC("panic"))) {
                    if(!VL_SerializeOpInt(&ctx, &intVal)) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }
                    
                    if(intVal >= 8192) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }

                    data->message_ids.panic = (uint16_t)intVal;
                } else if(ViewEq(attr, VIEW_STATIC("state_space"))) {
                    if(!VL_SerializeOpInt(&ctx, &intVal)) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }
                    
                    if(intVal >= 8192) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }

                    data->message_ids.state_space = (uint16_t)intVal;
                } else if(ViewEq(attr, VIEW_STATIC("remove_state_order"))) {
                    if(!VL_SerializeOpInt(&ctx, &intVal)) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }
                    
                    if(intVal >= 8192) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }

                    data->message_ids.remove_state_order = (uint16_t)intVal;
                } else if(ViewEq(attr, VIEW_STATIC("add_state_order"))) {
                    if(!VL_SerializeOpInt(&ctx, &intVal)) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }
                    
                    if(intVal >= 8192) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }

                    data->message_ids.add_state_order = (uint16_t)intVal;
                } else if(ViewEq(attr, VIEW_STATIC("blcu_ack"))) {
                    if(!VL_SerializeOpInt(&ctx, &intVal)) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }
                    
                    if(intVal >= 8192) {
                        fprintf(stderr, "[ERROR] Expected integer value in range [0, 8192) for key \""VIEW_FMT"\" in ports in file %s\n", VIEW_ARG(attr), file);
                        return false;
                    }

                    data->message_ids.blcu_ack = (uint16_t)intVal;
                } else {
                    VL_Log(VL_INFO, "Ignored unknown attribute " VIEW_FMT, VIEW_ARG(attr));
                }

                attr.count = 0;
            }

            VL_ObjectEnd(&ctx);
        } else if(ViewEq(attr, VIEW_STATIC("protectionTypes"))) {
            // don't care but need to parse just in case it's above
            VL_ObjectBegin(&ctx);
            while(VL_AttributeNameView(&ctx, &attr)) {
                // equal, range and below have 2 attributes
                VL_ObjectBegin(&ctx);
                while(VL_AttributeNameView(&ctx, &attr)) {
                    if(ViewEq(attr, VIEW_STATIC("range"))) {
                        bool b;
                        VL_SerializeOpBool(&ctx, &b);
                    } else {
                        VL_SerializeOpView(&ctx, &viewVal);
                    }
                    attr.count = 0;
                }
                VL_ObjectEnd(&ctx);
                attr.count = 0;
            }
            VL_ObjectEnd(&ctx);
        } else if(ViewEq(attr, VIEW_STATIC("units"))) {
            // don't care but need to parse just in case it's above
            // addresses is an object with backend string
            // units are all strings
            VL_ObjectBegin(&ctx);
            while(VL_AttributeNameView(&ctx, &attr)) {
                VL_SerializeOpView(&ctx, &viewVal);
                attr.count = 0;
            }
            VL_ObjectEnd(&ctx);
        } else {
            VL_Log(VL_INFO, "Ignored unknown attribute " VIEW_FMT, VIEW_ARG(attr));
        }

        attr.count = 0;
    }

    sb->count = 0;
    return true;
}

bool ParseBoardJson(Codegen_Data *data, char *file, string_builder *sb)
{
    if(!SbReadEntireFile(file, sb)) {
        return false;
    }

    vl_serialize_context ctx = GetDeserializeContext(SerializeType_JSON, .buffer = sb->items, .buffer_size = sb->count);

    VL_ObjectBegin(&ctx);
    view attr = {0};
    view viewVal;
    int64_t intVal;

    while(VL_AttributeNameView(&ctx, &attr)) {
        if(ViewEq(attr, VIEW_STATIC("board_id"))) {
            if(!VL_SerializeOpInt(&ctx, &intVal)) {
                fprintf(stderr, "[ERROR] Expected integer value for key \""VIEW_FMT"\" in file %s\n", VIEW_ARG(attr), file);
                return false;
            }

            data->board_id = (uint16_t)intVal;
        } else if(ViewEq(attr, VIEW_STATIC("board_ip"))) {
            if(!VL_SerializeOpView(&ctx, &viewVal)) {
                fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in file %s\n", VIEW_ARG(attr), file);
                return false;
            }

            data->board_ip = Arena_strndup(data->arena, viewVal.items, viewVal.count);
        } else if(ViewEq(attr, VIEW_STATIC("mac"))) {
            if(!VL_SerializeOpView(&ctx, &viewVal)) {
                fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in file %s\n", VIEW_ARG(attr), file);
                return false;
            }

            data->board_mac = Arena_strndup(data->arena, viewVal.items, viewVal.count);
        } else if(ViewEq(attr, VIEW_STATIC("measurements"))) {
            VL_ArrayBegin(&ctx, "measurement");
            while(VL_SerializeOpView(&ctx, &viewVal)) {
                char *val = Arena_strndup(data->arena, viewVal.items, viewVal.count);
                DaAppend(&data->measurements_files, val);
            }
            VL_ArrayEnd(&ctx);
        } else if(ViewEq(attr, VIEW_STATIC("packets"))) {
            VL_ArrayBegin(&ctx, "packet");
            while(VL_SerializeOpView(&ctx, &viewVal)) {
                char *val = Arena_strndup(data->arena, viewVal.items, viewVal.count);
                DaAppend(&data->packets_files, val);
            }
            VL_ArrayEnd(&ctx);
        } else if(ViewEq(attr, VIEW_STATIC("sockets"))) {
            VL_ArrayBegin(&ctx, "socket");
            while(VL_SerializeOpView(&ctx, &viewVal)) {
                char *val = Arena_strndup(data->arena, viewVal.items, viewVal.count);
                DaAppend(&data->sockets_files, val);
            }
            VL_ArrayEnd(&ctx);
        } else {
            VL_Log(VL_INFO, "Ignored unknown attribute " VIEW_FMT, VIEW_ARG(attr));
        }
        attr.count = 0;
    }

    sb->count = 0;
    return true;
}

bool ParseProtectionsForMeasurement(Measurement *meas, vl_serialize_context *ctx, int measIdx, const char *file)
{
    view attr = {0};
    view viewVal = {0};

    if(!VL_ArrayBegin(ctx)) {
        fprintf(stderr, "[ERROR] Expected \"protections\" in elem %d of array in file %s to be an array\n", measIdx, file);
        return false;
    }

    int protIdx = 0;
    for(; VL_ObjectBegin(ctx); protIdx++) {
        if(protIdx >= (int)VL_ArrayLen(meas->protections.items)) {
            fprintf(stderr, "[ERROR] Too many protections in elem %d of array in file %s. Maximum is %d\n",
                measIdx, file, (int)VL_ArrayLen(meas->protections.items)
            );
            return false;
        }

        Protection *prot = meas->protections.items + protIdx;
        bool foundFirstValue = false;
        bool foundSecondValue = false;

        attr.count = 0;
        while(VL_AttributeNameView(ctx, &attr)) {
            if(ViewEq(attr, VIEW_STATIC("type"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in elem %d of protections array in measurement %d in file %s\n", VIEW_ARG(attr), protIdx, measIdx, file);
                    return false;
                }

                if(ViewEq(viewVal, VIEW_STATIC("Equal"))) {
                    prot->kind = ProtectionKind_Equal;
                } else if(ViewEq(viewVal, VIEW_STATIC("NotEqual"))) {
                    prot->kind = ProtectionKind_NotEqual;
                }else if(ViewEq(viewVal, VIEW_STATIC("Range"))) {
                    prot->kind = ProtectionKind_Range;
                } else if(ViewEq(viewVal, VIEW_STATIC("Below"))) {
                    prot->kind = ProtectionKind_Below;
                } else if(ViewEq(viewVal, VIEW_STATIC("Above"))) {
                    prot->kind = ProtectionKind_Above;
                } else {
                    fprintf(stderr, "[ERROR] Unknown protection type '" VIEW_FMT "' in protection %d of measurement %d in file %s\n", VIEW_ARG(viewVal), protIdx, measIdx, file);
                    return false;
                }
            } else if(ViewEq(attr, VIEW_STATIC("value"))) {
                if(!VL_ArrayBegin(ctx)) {
                    fprintf(stderr, "[ERROR] Expected array of numeric values for key 'value' in elem %d of protections array in measurement %d in file %s\n", protIdx, measIdx, file);
                    return false;
                }

                if(!VL_SerializeOpFloat(ctx, &prot->value[0])) {
                    fprintf(stderr, "[ERROR] Expected a numeric value in array for key 'value' in elem %d of protections array in measurement %d in file %s\n", protIdx, measIdx, file);
                    return false;
                }
                foundFirstValue = true;

                // second value is optional, depending on type (not optional with range)
                foundSecondValue = VL_SerializeOpFloat(ctx, &prot->value[1]);

                VL_ArrayEnd(ctx);
            } else if(ViewEq(attr, VIEW_STATIC("fault"))) {
                if(!VL_SerializeOpBool(ctx, &prot->shouldFault)) {
                    fprintf(stderr, "[ERROR] Expected a boolean value for 'fault' in protection %d in elem %d of array in file %s\n",
                        protIdx, measIdx, file
                    );
                    return false;
                }
            } else if(ViewEq(attr, VIEW_STATIC("time"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected a string value for 'time' of format '<num><unit>', unit being 'us', 'ms' or 's' in protection %d in elem %d of array in file %s\n",
                        protIdx, measIdx, file
                    );
                    return false;
                }

                double timeNoUnits;
                if(ViewParseF64(viewVal, &timeNoUnits, &viewVal) != PARSE_FAIL) {
                    fprintf(stderr, "[ERROR] Expected a string value for 'time' of format '<num><unit>', unit being 'us', 'ms' or 's' in protection %d in elem %d of array in file %s\n",
                        protIdx, measIdx, file
                    );
                    return false;
                }

                if(ViewEq(viewVal, VIEW_STATIC("us"))) {
                    prot->time = (int64_t)timeNoUnits;
                } else if(ViewEq(viewVal, VIEW_STATIC("ms"))) {
                    prot->time = (int64_t)(timeNoUnits * 1000.0);
                } else if(ViewEq(viewVal, VIEW_STATIC("s"))) {
                    prot->time = (int64_t)(timeNoUnits * 1000000.0);
                } else {
                    fprintf(stderr, "[ERROR] Unknown time unit '" VIEW_FMT "' for 'time' attribute in protection %d in elem %d of array in file %s\n",
                        VIEW_ARG(viewVal), protIdx, measIdx, file
                    );
                    return false;
                }
            } else {
                VL_Log(VL_INFO, "Ignoring unknown attribute '"VIEW_FMT"'", VIEW_ARG(attr));
            }

            attr.count = 0;
        }

        bool fail = false;

        if(prot->kind == ProtectionKind_None) {
            fprintf(stderr, "[ERROR] expected a 'type' field for elem %d of protections array in measurement %d in file %s\n",
                protIdx, measIdx, file
            );
            fail = true;
        }

        if(!foundFirstValue) {
            fprintf(stderr, "[ERROR] Expected a 'value' field for elem %d of protections array in measurement %d in file %s\n",
                protIdx, measIdx, file
            );
            fail = true;
        }

        if((prot->kind == ProtectionKind_Range) && !foundSecondValue) {
            fprintf(stderr, "[ERROR] Expected 2 values in 'value' array for elem %d of protections array in measurement %d in file %s\n",
                protIdx, measIdx, file
            );
            fail = true;
        }

        if(fail) {
            return false;
        }

        VL_ObjectEnd(ctx);
    }
    meas->protections.count = protIdx;

    VL_ArrayEnd(ctx);

    return true;
}

bool ParseMeasurementJSON(Codegen_Data *data, vl_serialize_context *ctx, const char *file)
{
    VL_ArrayBegin(ctx, "measurement");

    view attr = {0};
    view viewVal;
    int64_t intVal;

    for(int idx = 0; VL_ObjectBegin(ctx); idx++) {
        Measurement meas = {0};

        while(VL_AttributeNameView(ctx, &attr)) {
            if(ViewEq(attr, VIEW_STATIC("id"))) {
                if(!VL_SerializeOpInt(ctx, &intVal)) {
                    fprintf(stderr, "[ERROR] Expected integer value for key \""VIEW_FMT"\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                meas.id = (uint16_t)intVal;
            } else if(ViewEq(attr, VIEW_STATIC("alias"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                meas.alias = Arena_strndup(data->arena, viewVal.items, viewVal.count);
            } else if(ViewEq(attr, VIEW_STATIC("name"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                meas.name = Arena_strndup(data->arena, viewVal.items, viewVal.count);
            } else if(ViewEq(attr, VIEW_STATIC("type"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                if(ViewEq(viewVal, VIEW_STATIC("uint8"))) {
                    meas.kind = MeasurementKind_Uint8;
                } else if(ViewEq(viewVal, VIEW_STATIC("uint16"))) {
                    meas.kind = MeasurementKind_Uint16;
                } else if(ViewEq(viewVal, VIEW_STATIC("uint32"))) {
                    meas.kind = MeasurementKind_Uint32;
                } else if(ViewEq(viewVal, VIEW_STATIC("uint64"))) {
                    meas.kind = MeasurementKind_Uint64;
                } else if(ViewEq(viewVal, VIEW_STATIC("int8"))) {
                    meas.kind = MeasurementKind_Sint8;
                } else if(ViewEq(viewVal, VIEW_STATIC("int16"))) {
                    meas.kind = MeasurementKind_Sint16;
                } else if(ViewEq(viewVal, VIEW_STATIC("int32"))) {
                    meas.kind = MeasurementKind_Sint32;
                } else if(ViewEq(viewVal, VIEW_STATIC("int64"))) {
                    meas.kind = MeasurementKind_Sint64;
                } else if(ViewEq(viewVal, VIEW_STATIC("float32"))) {
                    meas.kind = MeasurementKind_Float32;
                } else if(ViewEq(viewVal, VIEW_STATIC("float64"))) {
                    meas.kind = MeasurementKind_Float64;
                } else if(ViewEq(viewVal, VIEW_STATIC("bool"))) {
                    meas.kind = MeasurementKind_Bool;
                } else if(ViewEq(viewVal, VIEW_STATIC("enum"))) {
                    meas.kind = MeasurementKind_Enum;
                } else {
                    fprintf(stderr, "[ERROR] Unknown type for measurement '"VIEW_FMT"' in elem %d of array in file %s\n", VIEW_ARG(viewVal), idx, file);
                    return false;
                }
            } else if(ViewEq(attr, VIEW_STATIC("enumValues"))) {
                VL_ArrayBegin(ctx);

                while(VL_SerializeOpView(ctx, &viewVal)) {
                    char *val = Arena_strndup(data->arena, viewVal.items, viewVal.count);
                    DaAppend(&meas.enumValues, val);
                }

                VL_ArrayEnd(ctx);
            } else if(ViewEq(attr, VIEW_STATIC("protections"))) {
                if(!ParseProtectionsForMeasurement(&meas, ctx, idx, file)) {
                    return false;
                }
            } else {
                VL_Log(VL_INFO, "Ignored unknown attribute " VIEW_FMT, VIEW_ARG(attr));
            }

            attr.count = 0;
        }

        if(meas.id >= 8192) {
            fprintf(stderr, "[ERROR] Wrong id for measurement %d in file %s, must be in range [0, 8192)\n", idx, file);
            return false;
        }

        if(!CheckIdentifier(meas.alias)) {
            fprintf(stderr, "[ERROR] Invalid alias '%s' for measurement with id %d in file %s, must be an alphanumeric string starting without a number\n", meas.alias, meas.id, file);
            return false;
        }

        if(meas.kind == MeasurementKind_None) {
            fprintf(stderr, "[ERROR] Expected a measurement type for measurement %d in file %s\n", meas.id, file);
            return false;
        }

        if(meas.kind == MeasurementKind_Enum) {
            if(meas.enumValues.count == 0) {
                fprintf(stderr, "[ERROR] Expected enumValues to have at least one enum value when type is \"enum\" for measurement with id %d in file %s\n", meas.id, file);
                return false;
            }

            for(size_t pIdx = 0; pIdx < meas.protections.count; pIdx++) {
                Protection *prot = meas.protections.items + pIdx;
                if((prot->kind != ProtectionKind_Equal) && (prot->kind != ProtectionKind_NotEqual)) {
                    fprintf(stderr, "[ERROR] Invalid protection kind in protection %d of measurement with id %d in file %s. Expected Equals or NotEquals for enums\n",
                        (int)pIdx, meas.id, file
                    );
                }
            }
        }

        DaAppend(&data->measurements, meas);
        VL_ObjectEnd(ctx);
        attr.count = 0;
    }

    return true;
}

bool ParsePacketJSON(Codegen_Data *data, vl_serialize_context *ctx, const char *file)
{
    VL_ArrayBegin(ctx, "packet");

    view attr = {0};
    view viewVal;
    int64_t intVal;

    for(int idx = 0; VL_ObjectBegin(ctx); idx++) {
        Packet pack = {0};
        // 0 -> undefined, 1 -> data, 2 -> order
        int kind = 0;
        double multiplier = 0.0;
        double period = 0.0;

        while(VL_AttributeNameView(ctx, &attr)) {
            if(ViewEq(attr, VIEW_STATIC("id"))) {
                if(!VL_SerializeOpInt(ctx, &intVal)) {
                    fprintf(stderr, "[ERROR] Expected integer value for key \""VIEW_FMT"\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                pack.id = (uint16_t)intVal;
            } else if(ViewEq(attr, VIEW_STATIC("name"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                pack.name = Arena_strndup(data->arena, viewVal.items, viewVal.count);
            } else if(ViewEq(attr, VIEW_STATIC("type"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                if(ViewEq(viewVal, VIEW_STATIC("data"))) {
                    kind = 1;
                } else if(ViewEq(viewVal, VIEW_STATIC("order"))) {
                    kind = 2;
                } else {
                    fprintf(stderr, "[ERROR] Unknown type for packet '"VIEW_FMT"' in elem %d of array in file %s\n", VIEW_ARG(viewVal), idx, file);
                    return false;
                }
            } else if(ViewEq(attr, VIEW_STATIC("variables"))) {
                VL_ArrayBegin(ctx);

                while(VL_SerializeOpView(ctx, &viewVal)) {
                    char *val = Arena_strndup(data->arena, viewVal.items, viewVal.count);
                    DaAppend(&pack.variables, val);
                }

                VL_ArrayEnd(ctx);
            } else if(ViewEq(attr, VIEW_STATIC("period_type"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                if(ViewEq(viewVal, VIEW_STATIC("us"))) {
                    multiplier = 1.0;
                } else if(ViewEq(viewVal, VIEW_STATIC("ms"))) {
                    multiplier = 1000.0;
                } else {
                    fprintf(stderr, "[ERROR] Unknown period_type for packet '"VIEW_FMT"' in elem %d of array in file %s\n", VIEW_ARG(viewVal), idx, file);
                    return false;
                }
            } else if(ViewEq(attr, VIEW_STATIC("period"))) {
                if(!VL_SerializeOpFloat(ctx, &period)) {
                    fprintf(stderr, "[ERROR] Expected numeric value for key \""VIEW_FMT"\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }
            } else {
                VL_Log(VL_INFO, "Ignored unknown attribute " VIEW_FMT, VIEW_ARG(attr));
            }

            attr.count = 0;
        }

        if(pack.id >= 8192) {
            fprintf(stderr, "[ERROR] Wrong id for packet %d in file %s, must be in range [0, 8192)\n", idx, file);
            return false;
        }
        
        if(kind == 1) {
            if(pack.variables.count == 0) {
                fprintf(stderr, "[ERROR] Need at least one variable for packet %d in file %s\n", idx, file);
                return false;
            }

            DaAppend(&data->packets, pack);
        } else if(kind == 2) {
            if(period != 0.0 || multiplier != 0.0) {
                fprintf(stderr, "[ERROR] Not sending an order with a period so why specify it? order %d in file %s\n", idx, file);
                return false;
            }

            DaAppend(&data->orders, pack);
        } else {
            fprintf(stderr, "[ERROR] Expected type for packet %d in file %s, must be \"data\" or \"order\"\n", idx, file);
            return false;
        }
        
        VL_ObjectEnd(ctx);
        attr.count = 0;
    }

    return true;
}

bool ParseSocketJSON(Codegen_Data *data, vl_serialize_context *ctx, const char *file)
{
    VL_ArrayBegin(ctx, "socket");

    view attr = {0};
    view viewVal;
    int64_t intVal;

    for(int idx = 0; VL_ObjectBegin(ctx); idx++) {
        Socket sock = {0};

        while(VL_AttributeNameView(ctx, &attr)) {
            if(ViewEq(attr, VIEW_STATIC("name"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                sock.name = Arena_strndup(data->arena, viewVal.items, viewVal.count);
            } else if(ViewEq(attr, VIEW_STATIC("type"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                sock.type = Arena_strndup(data->arena, viewVal.items, viewVal.count);

                if(ViewEq(viewVal, VIEW_STATIC("DatagramSocket"))) {}
                else if(ViewEq(viewVal, VIEW_STATIC("ServerSocket"))) {}
                else {
                    fprintf(stderr, "[ERROR] Unknown type for socket '"VIEW_FMT"' in elem %d of array in file %s\n", VIEW_ARG(viewVal), idx, file);
                    return false;
                }
            } else if(ViewEq(attr, VIEW_STATIC("port"))) {
                if(!VL_SerializeOpInt(ctx, &intVal)) {
                    fprintf(stderr, "[ERROR] Expected numeric value for key \""VIEW_FMT"\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                sock.port = (uint16_t)intVal;
            } else if(ViewEq(attr, VIEW_STATIC("remote_ip"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                sock.remote_ip = Arena_strndup(data->arena, viewVal.items, viewVal.count);
            } else {
                VL_Log(VL_INFO, "Ignored unknown attribute " VIEW_FMT, VIEW_ARG(attr));
            }

            attr.count = 0;
        }

        if(!sock.type || !sock.name || sock.port == 0) {
            fprintf(stderr, "[ERROR] Expected socket type, name and port in elem %d of array in %s\n", idx, file);
            return false;
        }

        DaAppend(&data->sockets, sock);
        VL_ObjectEnd(ctx);
        attr.count = 0;
    }

    return true;
}

bool ParseMeasurements(Codegen_Data *data, string_builder *sb)
{
    for(size_t i = 0; i < data->measurements_files.count; i++) {
        const char *file = data->measurements_files.items[i];
        if(!SbReadEntireFile(file, sb)) {
            fprintf(stderr, "[ERROR] Could not read file: %s\n", file);
            return false;
        }

        vl_serialize_context ctx = GetDeserializeContext(SerializeType_JSON, .buffer = sb->items, .buffer_size = sb->count);

        if(!ParseMeasurementJSON(data, &ctx, file)) {
            return false;
        }

        sb->count = 0;
    }
    return true;
}

bool ParsePackets(Codegen_Data *data, string_builder *sb)
{
    for(size_t i = 0; i < data->packets_files.count; i++) {
        const char *file = data->packets_files.items[i];
        if(!SbReadEntireFile(file, sb)) {
            fprintf(stderr, "[ERROR] Could not read file: %s\n", file);
            return false;
        }

        vl_serialize_context ctx = GetDeserializeContext(SerializeType_JSON, .buffer = sb->items, .buffer_size = sb->count);

        if(!ParsePacketJSON(data, &ctx, file)) {
            return false;
        }

        sb->count = 0;
    }
    return true;
}

bool ParseSockets(Codegen_Data *data, string_builder *sb)
{
    for(size_t i = 0; i < data->sockets_files.count; i++) {
        const char *file = data->sockets_files.items[i];
        if(!SbReadEntireFile(file, sb)) {
            fprintf(stderr, "[ERROR] Could not read file: %s\n", file);
            return false;
        }

        vl_serialize_context ctx = GetDeserializeContext(SerializeType_JSON, .buffer = sb->items, .buffer_size = sb->count);

        if(!ParseSocketJSON(data, &ctx, file)) {
            return false;
        }

        sb->count = 0;
    }
    return true;
}

bool FindPacketMeasurements(Codegen_Data *data, Packet *pack, MeasurementList *result)
{
    result->count = 0;
    for(size_t measIdx = 0; measIdx < pack->variables.count; measIdx++) {
        char *name = pack->variables.items[measIdx];
        Measurement *meas = 0;
        for(size_t searchIdx = 0; searchIdx < data->measurements.count; searchIdx++) {
            // search value
            Measurement *sv = data->measurements.items + searchIdx;
            if(!strcmp(name, sv->alias)) {
                meas = sv;
                break;
            }
        }

        if(!meas) {
            fprintf(stderr, "[ERROR] Couldn't find measurement %s in measurements array from packet with id %d\n", name, pack->id);
            return false;
        }

        DaAppend(result, *meas);
    }
    return true;
}

// packMeas is used as a backing temporary buffer
bool GeneratePacketStructs(Codegen_Data *data, string_builder *sb, PacketList packets, MeasurementList *packMeas, bool packed, const char *suffix)
{
    for(size_t packIdx = 0; packIdx < packets.count; packIdx++) {
        Packet *pack = packets.items + packIdx;
        if(!FindPacketMeasurements(data, pack, packMeas)) {
            return false;
        }

        if(packMeas->count > 0) {
            // TODO: packet name should be checked in case it's not a valid identifier
            //       (when parsing)
            SbAppendf(sb,
                "  struct %s%s%s {\n",
                packed ? "__attribute__((packed))" : "",
                MakeAdaCase(pack->name),
                suffix
            );
            for(size_t measIdx = 0; measIdx < packMeas->count; measIdx++) {
                Measurement *meas = packMeas->items + measIdx;
                SbAppendf(sb, "    %s %s;\n", MeasurementKindToString(meas), meas->alias);
            }
            SbAppendCstr(sb, "  };\n\n");
        }
    }

    packMeas->count = 0;
    return true;
}

void GenerateCopyFromFakeToReal(Codegen_Data *data, string_builder *sb, Packet *pack, MeasurementList *packMeas, const char *indent)
{
    const char *realname = temp_sprintf("_packet_%s_data_real", pack->name);
    const char *fakename = temp_sprintf("packet_%s_data", pack->name);

    FindPacketMeasurements(data, pack, packMeas);
    for(size_t k = 0; k < packMeas->count; k++) {
        Measurement *meas = packMeas->items + k;
        SbAppendf(sb,
            "%s%s.%s = %s.%s;\n",
            indent,
            realname, meas->alias, fakename, meas->alias
        );
    }
}

bool GenerateCode(Codegen_Data *data, string_builder *sb)
{
    // Comms.cpp

    SbAppendCstr(sb,
        "#include \"ST-LIB.hpp\"\n"
        "\n"
        "/* AUTOGENERATED CODE, DO NOT MODIFY */\n"
        "\n"
    );

    SbAppendf(sb, "const uint16_t MaxTypesPackets = %d;\n", (int)data->packets.count);
    SbAppendf(sb, "Packet *Packet::PacketPtrWarehouse[%d];\n", (int)data->packets.count);
    SbAppendf(sb, "const uint16_t MaxNumOrders = %d;\n", (int)data->orders.count);
    SbAppendf(sb, "Order *Order::OrderPtrWarehouse[%d];\n", (int)data->orders.count);
    SbAppendf(sb, "const uint16_t MaxNumSockets = %d;\n", (int)data->sockets.count);
    SbAppendf(sb, "OrderProtocol* OrderProtocol::sockets[%d];\n", (int)data->sockets.count);
    SbAppendCstr(sb, "\n");

    vl_platform_error err = WriteEntireFile("../Communications/Comms.cpp", sb->items, sb->count);
    if(err != VL_ERROR_NO_ERROR) {
        fprintf(stderr, "[ERROR] Could not write file 'Communications/Comms.cpp': %d\n", err);
        return false;
    }

    sb->count = 0;

    // Comms.hpp

    SbAppendCstr(sb,
        "#include \"ST-LIB.hpp\"\n"
        "\n"
        "/* AUTOGENERATED CODE, DO NOT MODIFY */\n"
        "\n"
    );

    SbAppendf(sb, "#define BOARD_IP_ADDRESS  \"%s\"\n", data->board_ip);
    SbAppendf(sb, "#define BOARD_MAC_ADDRESS \"%s\"\n", data->board_mac);
    SbAppendCstr(sb, "\n");

    SbAppendCstr(sb,
        "struct Comms {\n"
    );

    /////////////////////////////
    // Data structures
    /////////////////////////////

    // enums
    for(size_t i = 0; i < data->measurements.count; i++) {
        Measurement *meas = data->measurements.items + i;
        if(meas->kind == MeasurementKind_Enum) {
            SbAppendf(sb, "  enum class %s: uint8_t {\n", MakeAdaCase(meas->alias));
            for(size_t enumIdx = 0; enumIdx < meas->enumValues.count; enumIdx++) {
                // TODO: enumValues items should be checked in case they are not valid identifiers
                //       (when parsing)
                SbAppendf(sb, "    %s,\n", meas->enumValues.items[enumIdx]);
            }
            SbAppendCstr(sb, "  };\n\n");
        }
    }

    // packets
    MeasurementList packMeas = {0};
    if(!GeneratePacketStructs(data, sb, data->packets, &packMeas, false, "")) {
        return false;
    }
    // TODO: Packets are copied from 'fake' packets to real ones when sending the data
    //       'fake' packets are used for checking protections which require aligned access
    //       when the backend has support for implicitly aligned packets, this will change
    //       there will be no more '_Real' packets since all packets will be implicitly aligned
    //       and not packed with __attribute__((packed))
    if(!GeneratePacketStructs(data, sb, data->packets, &packMeas, true, "_Real")) {
        return false;
    }
    // NOTE: orders can be packed, that's fine, it will make order protections slower but
    //       we don't really care about that much since they are only ran each time an order is
    //       recieved from backend which is very little
    if(!GeneratePacketStructs(data, sb, data->orders, &packMeas, true, "")) {
        return false;
    }

    /////////////////////////////
    // Attributes/variables
    /////////////////////////////

    // packets
    SbAppendCstr(sb, "\n");
    for(size_t i = 0; i < data->packets.count; i++) {
        Packet *pack = data->packets.items + i;
        SbAppendf(sb, "  inline static %s packet_%s_data{};\n", MakeAdaCase(pack->name), pack->name);
    }

    // TODO: Packets are copied from 'fake' packets to real ones when sending the data
    //       'fake' packets are used for checking protections which require aligned access
    //       when the backend has support for implicitly aligned packets, this will change
    //       there will be no more '_Real' packets since all packets will be implicitly aligned
    //       and not packed with __attribute__((packed))
    if(data->packets.count > 0) {
        SbAppendCstr(sb,
            "\n"
            "  // These are private structs only used when sending...\n"
            "  // The current API expects a this packet to be copied from the non '_real' version\n"
            "  // when sending, but only then since protections use the non '_real' version\n"
            "  // This will be changed when the backend supports implicitly aligned packets\n"
        );
    }

    for(size_t i = 0; i < data->packets.count; i++) {
        Packet *pack = data->packets.items + i;
        SbAppendf(sb, "  inline static %s _packet_%s_data_real{};\n", MakeAdaCase(pack->name), pack->name);
    }

    SbAppendCstr(sb, "\n");
    for(size_t i = 0; i < data->packets.count; i++) {
        Packet *pack = data->packets.items + i;
        SbAppendf(sb, "  inline static Packet packet_%s{};\n", pack->name);
    }

    // orders
    SbAppendCstr(sb, "\n");
    for(size_t i = 0; i < data->orders.count; i++) {
        Packet *order = data->orders.items + i;
        if(order->variables.count > 0) {
            SbAppendf(sb, "  inline static %s order_%s_data{};\n", MakeAdaCase(order->name), order->name);
        }
    }
    SbAppendCstr(sb, "\n");
    for(size_t i = 0; i < data->orders.count; i++) {
        Packet *order = data->orders.items + i;
        SbAppendf(sb, "  inline static Order order_%s{};\n", order->name);
    }

    // sockets
    SbAppendCstr(sb, "\n");
    for(size_t i = 0; i < data->sockets.count; i++) {
        Socket *sock = data->sockets.items + i;
        SbAppendf(sb, "  inline static %s *%s{};\n", sock->type, sock->name);
    }
    SbAppendCstr(sb, "\n");

    struct {
        // period + count
        int (*items)[2];
        size_t count;
        size_t capacity;
    } period_count = {0};

    // periods for round robin

    for(size_t i = 0; i < data->packets.count; i++) {
        Packet *pack = data->packets.items + i;
        
        bool found = false;
        for(size_t j = 0; j < period_count.count; j++) {
            int *n = period_count.items[j];
            if(pack->period == n[0]) {
                period_count.items[j][1]++;
                found = true;
                break;
            }
        }

        if(!found) {
            //DaAppend(&period_count, {pack->period, 1});
            if(period_count.count == period_count.capacity) {
                period_count.capacity = period_count.capacity ? period_count.capacity * 2 : VL_DA_INIT_CAP;
                period_count.items = realloc(period_count.items, period_count.capacity * sizeof(*period_count.items));
            }
            period_count.items[period_count.count][0] = pack->period;
            period_count.items[period_count.count][1] = 1;
            period_count.count++;
        }
    }

    // round robin packets

    bool did_anything = false;
    for(size_t i = 0; i < period_count.count; i++) {
        if((period_count.items[i][0] > 0) && (period_count.items[i][1] > 1)) {
            did_anything = true;
            SbAppendf(sb, "  inline static rr_packets_%d_idx = 0;\n", (int)i);
        }
    }
    if(did_anything) {
        SbAppendCstr(sb, "\n");
    }
    for(size_t i = 0; i < period_count.count; i++) {
        if((period_count.items[i][0] > 0) && (period_count.items[i][1] > 1)) {
            SbAppendf(sb, "  inline static Packet *rr_packets_%d[%d] = {\n", (int)i, period_count.items[i][1]);

            for(size_t j = 0; j < data->packets.count; j++) {
                Packet *pack = data->packets.items + j;
                if(period_count.items[i][0] == pack->period) {
                    SbAppendf(sb, "    &packet_%s,\n", pack->name);
                }
            }

            SbAppendCstr(sb, "};\n");
        }
    }

    // order callback flags
    for(size_t i = 0; i < data->orders.count; i++) {
        Packet *order = data->orders.items + i;
        SbAppendf(sb, "  inline static bool %s_flag{false};\n", order->name);
    }
    if(data->orders.count > 0) SbAppendCstr(sb, "\n");

    /////////////////////////////
    // functions/methods
    /////////////////////////////

    // packet copy helper
    if(data->packets.count > 0) {
        SbAppendCstr(sb,
            "  // Helpers to copy, they are needed because:\n"
            "  // The current API expects a this packet to be copied from the non '_real' version\n"
            "  // when sending, but only then since protections use the non '_real' version\n"
            "  // This will be changed when the backend supports implicitly aligned packets\n"
            "\n"
        );
    }

    for(size_t i = 0; i < data->packets.count; i++) {
        Packet *pack = data->packets.items + i;
        SbAppendf(sb,
            "  static void copy_packet_%s()\n"
            "  {\n",
            pack->name
        );

        GenerateCopyFromFakeToReal(
            data, sb, pack, &packMeas,
            "    " // indentation
        );

        SbAppendCstr(sb,
            "  }\n\n"
        );
    }

    // order callbacks
    for(size_t i = 0; i < data->orders.count; i++) {
        Packet *order = data->orders.items + i;
        // TODO: order protections...
        SbAppendf(sb,
            "  static void %s_cb()\n"
            "  {\n"
            "    %s_flag = true;\n"
            "  }\n",
            order->name,
            order->name
        );
    }
    if(data->orders.count > 0) SbAppendCstr(sb, "\n");

    SbAppendCstr(sb,
        "  static bool init(void)\n"
        "  {\n"
        "    bool ok = true;\n"
    );

    if(data->packets.count > 0) {
        SbAppendCstr(sb,
            "    // _packet_..._real is a private struct only used when sending\n"
            "    // The current API expects a this packet to be copied from the non '_real' version\n"
            "    // when sending, but only then since protections use the non '_real' version\n"
            "    // This will be changed when the backend supports implicitly aligned packets\n"
        );
    }

    for(size_t i = 0; i < data->packets.count; i++) {
        Packet *pack = data->packets.items + i;

        SbAppendf(sb,
            "    ok = ok && packet_%s.init(%u, &_packet_%s_data_real, sizeof(_packet_%s_data_real));\n",
            pack->name,
            pack->id,
            pack->name,
            pack->name
        );
    }

    SbAppendCstr(sb, "\n");

    for(size_t i = 0; i < data->orders.count; i++) {
        Packet *order = data->orders.items + i;
        if(order->variables.count > 0) {
            SbAppendf(sb,
                "    ok = ok && order_%s.init(%u, &%s_cb, &order_%s_data, sizeof(order_%s_data));\n",
                order->name,
                order->id,
                order->name,
                order->name,
                order->name
            );
        } else {
            SbAppendf(sb,
                "    ok = ok && order_%s.init(%u);\n",
                order->name,
                order->id
            );
        }
    }

    SbAppendCstr(sb,
        "    return ok;\n"
        "  }\n"
    );

    SbAppendCstr(sb, "\n"
        "  static void start(void)\n"
        "  {\n"
    );

    char *datagramsocket = "";
    for(size_t i = 0; i < data->sockets.count; i++) {
        Socket *sock = data->sockets.items + i;
        if(!strcmp(sock->type, "DatagramSocket")) {
            datagramsocket = sock->name;

            SbAppendf(sb,
                "    %s = new %s(\"%s\", %d, \"%s\", %d);\n",
                sock->name, sock->type,
                data->board_ip, sock->port, sock->remote_ip, sock->port
            );
        } else {
            SbAppendf(sb,
                "    %s = new %s(\"%s\", %d);\n",
                sock->name, sock->type,
                data->board_ip, sock->port
            );
        }
    }

    // Scheduler tasks

    for(size_t i = 0; i < period_count.count; i++) {
        if(period_count.items[i][0] == 0) {
            continue;
        }

        if(period_count.items[i][1] > 1) {
            int period = period_count.items[i][0];
            int count = period_count.items[i][1];

            SbAppendf(sb,
                "    Scheduler::register_task(%d, []{\n",
                period / count
            );

            SbAppendCstr(sb,
                "      // This copy is needed because:\n"
                "      // The current API expects a this packet to be copied from the non '_real' version\n"
                "      // when sending, but only then since protections use the non '_real' version\n"
                "      // This will be changed when the backend supports implicitly aligned packets\n"
            );
            SbAppendf(sb,
                "      switch(rr_packets_%d_idx) {\n",
                (int)i
            );

            int j = 0;
            for(size_t pIdx = 0; pIdx < data->packets.count; pIdx++) {
                Packet *pack = data->packets.items + pIdx;
                if(period_count.items[i][0] == pack->period) {
                    SbAppendf(sb,
                        "      case %d: {\n"
                        "        copy_packet_%s();\n"
                        "      } break;\n",
                        j,
                        pack->name
                    );

                    j++;
                }
            }

            // end of switch case
            SbAppendCstr(sb,
                "      }\n"
            );

            SbAppendf(sb,
                "      %s->send_packet(*rr_packets_%d[rr_packets_%d_idx]);\n"
                "      rr_packets_%d_idx = (rr_packets_%d_idx + 1) %% %d;\n"
                "    });\n",
                datagramsocket, (int)i, (int)i,
                (int)i, (int)i, count
            );
        } else {
            for(size_t j = 0; j < data->packets.count; j++) {
                Packet *pack = data->packets.items + j;
                if(period_count.items[i][0] == pack->period) {
                    SbAppendf(sb,
                        "    Scheduler::register_task(" S64_Fmt ", []{\n"
                        "      // This copy is needed because:\n"
                        "      // The current API expects a this packet to be copied from the non '_real' version\n"
                        "      // when sending, but only then since protections use the non '_real' version\n"
                        "      // This will be changed when the backend supports implicitly aligned packets\n"
                        "      copy_packet_%s();\n"
                        "      %s->send_packet(%s);\n"
                        "    });\n",
                        pack->period,
                        pack->name,
                        datagramsocket, pack->name
                    );
                }
            }
        }
    }

    SbAppendCstr(sb, "  }\n");

    SbAppendCstr(sb, "};\n");

    /////////////////////////////
    // Protections
    ////////////////////////////

    MeasurementList protectionMeasurements = {0};

    for(size_t packIdx = 0; packIdx < data->packets.count; packIdx++) {
        Packet *pack = data->packets.items + packIdx;
        FindPacketMeasurements(data, pack, &packMeas);

        bool firstProtection = true;
        for(size_t measIdx = 0; measIdx < packMeas.count; measIdx++) {
            Measurement *meas = packMeas.items + measIdx;
            if(meas->protections.count == 0) {
                continue;
            }

            if(firstProtection) {
                SbAppendCstr(sb, "\n");
            }

            DaAppend(&protectionMeasurements, *meas);

            SbAppendf(sb,
                "inline constexpr auto %s_protection = Protections::protection<%d, Comms::packet_%s_data.%s>(\n",
                meas->alias, meas->id, pack->name, meas->alias
            );

            for(size_t protIdx = 0; protIdx < meas->protections.count; protIdx++) {
                Protection *prot = meas->protections.items + protIdx;

                SbAppendf(sb, "  Protections::Rules::%s", ProtectionKindToString(prot->kind));
                if(prot->shouldFault) {
                    SbAppendCstr(sb, "_warning");
                }

                const char *format;
                switch(meas->kind) {
                    case MeasurementKind_Bool:
                    case MeasurementKind_Uint8:
                    case MeasurementKind_Uint16:
                    case MeasurementKind_Uint32:
                    case MeasurementKind_Uint64: {
                        format = U64_Fmt;
                    } break;

                    case MeasurementKind_Sint8:
                    case MeasurementKind_Sint16:
                    case MeasurementKind_Sint32:
                    case MeasurementKind_Sint64: {
                        format = S64_Fmt;
                    } break;

                    case MeasurementKind_Float32: {
                        format = "%f";
                    } break;
                    case MeasurementKind_Float64: {
                        format = "%lf";
                    } break;

                    default: format = "";
                }

                SbAppendCstr(sb, "(");
                if(meas->kind != MeasurementKind_Enum) {
                    SbAppendf(sb, format, prot->value[0]);
                    if(prot->kind == ProtectionKind_Range) {
                        SbAppendCstr(sb, ", ");
                        SbAppendf(sb, format, prot->value[1]);
                    }
                } else {
                    char **enumVals = meas->enumValues.items;
                    char *enumName = MakeAdaCase(meas->alias);
                    SbAppendf(sb, "Comms::%s::%s", enumName, enumVals[(int)prot->value[0]]);
                    if(prot->kind == ProtectionKind_Range) {
                        SbAppendCstr(sb, ", ");
                        SbAppendf(sb, "Comms::%s::%s", enumName, enumVals[(int)prot->value[1]]);
                    }
                }
                if(prot->time > 0) {
                    SbAppendf(sb, ", %f", (float)prot->time / 1000000.0f);
                }
                SbAppendCstr(sb, ")");
                if((protIdx + 1) < meas->protections.count) {
                    SbAppendCstr(sb, ",");
                }
                SbAppendCstr(sb, "\n");
            }

            SbAppendCstr(sb, ");\n");
        }
    }
    SbAppendCstr(sb, "\n");

    if(protectionMeasurements.count > 0) {
        SbAppendCstr(sb,
            "#define protection_defs \\\n"
        );

        for(size_t i = 0; i < protectionMeasurements.count; i++) {
            Measurement *meas = protectionMeasurements.items + i;
            SbAppendf(sb, "  %s_protection", meas->alias);
            if((i + 1) < protectionMeasurements.count) {
                SbAppendCstr(sb, ", \\\n");
            }
        }

        SbAppendCstr(sb, "\n");
    }

    err = WriteEntireFile("../Communications/Comms.hpp", sb->items, sb->count);
    if(err != VL_ERROR_NO_ERROR) {
        fprintf(stderr, "[ERROR] Could not write file 'Communications/Comms.hpp': %d\n", err);
        return false;
    }

    SbFree(packMeas);
    SbFree(protectionMeasurements);
    return true;
}

int main(int argc, char **argv)
{
    if(argc < 2) {
        Usage(argv[0]);
        return 1;
    }

    string_builder backing = {0};

    const char *adj_path = "ADJ";
    if(!VL_FileExists(adj_path)) {
        adj_path = "JSON_ADE";
    }
    if(!VL_FileExists(adj_path)) {
        fprintf(stderr, "[ERROR] Could not find adj in 'ADJ' or 'JSON_ADE' directories\n");
    }

    const char *starting_dir = VL_temp_GetCurrentDir();
    fprintf(stderr, "[DEBUG] Current directory: %s\n", starting_dir);

    fprintf(stderr, "[DEBUG] Changing directory to %s\n", adj_path);
    if(!VL_SetCurrentDir(adj_path)) {
        fprintf(stderr, "[ERROR] Could not change directory to %s\n", adj_path);
        return 1;
    }

    char *file = FindBoardJson(argv[1], &backing);
    if(!file) {
        fprintf(stderr, "[ERROR] Could not find board '%s' json file\n", argv[1]);
        return 1;
    }

    Codegen_Data data = {0};
    // pretty big arena allocated in globals to keep all strings
    data.arena = &arenaTemp;

    fprintf(stderr, "[CODEGEN] Parsing general_info.json...\n");

    if(!ParseGeneralInfoJSON(&data, "general_info.json", &backing)) {
        return 1;
    }

    fprintf(stderr, "[CODEGEN] Parsing %s...\n", file);

    if(!ParseBoardJson(&data, file, &backing)) {
        return 1;
    }

    char *dir = VL_temp_DirName(file);
    if(!VL_SetCurrentDir(dir)) {
        fprintf(stderr, "[ERROR] Could not change directory to %s\n", dir);
        return 1;
    }

    free(file);

    fprintf(stderr, "[CODEGEN] Parsing measurements...\n");

    if(!ParseMeasurements(&data, &backing)) {
        return 1;
    }

    fprintf(stderr, "[CODEGEN] Parsing packets...\n");

    if(!ParsePackets(&data, &backing)) {
        return 1;
    }

    fprintf(stderr, "[CODEGEN] Parsing sockets...\n");

    if(!ParseSockets(&data, &backing)) {
        return 1;
    }

    // done parsing
    // now code generation...
    VL_SetCurrentDir(starting_dir);

    fprintf(stderr, "[CODEGEN] Generating Comms.hpp and Comms.cpp...\n");

    if(!GenerateCode(&data, &backing)) {
        return 1;
    }

    // test json:
    // https://github.com/Hyperloop-UPV/adj/blob/mensajes-test/boards/TEST/TEST.json
    // viclib docs:
    // https://github.com/victor-Lopez25/viclib

#ifdef FREE_STUFF
    SbFree(backing);
    DaFree(data.measurements_files);
    DaFree(data.packets_files);
    DaFree(data.sockets_files);

    for(size_t i = 0; i < data.measurements.count; i++) {
        Measurement *meas = data.measurements.items + i;
        if(meas->enumValues.items) {
            DaFree(meas->enumValues);
        }
    }
    DaFree(data.measurements);

    for(size_t i = 0; i < data.packets.count; i++) {
        Packet *pack = data.packets.items + i;
        if(pack->variables.items) {
            DaFree(pack->variables);
        }
    }
    DaFree(data.packets);

    for(size_t i = 0; i < data.orders.count; i++) {
        Packet *pack = data.orders.items + i;
        if(pack->variables.items) {
            DaFree(pack->variables);
        }
    }
    DaFree(data.orders);

    DaFree(data.sockets);
#else
    // let it leak :)
#endif
    return 0;
}

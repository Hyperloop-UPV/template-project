#define VICLIB_IMPLEMENTATION
#include "viclib.h"

/*
Usage: argv[0] <board_name>
*/
void Usage(const char *program)
{
    printf("Usage: %s <board_name>\n"
           "board_name being a board to search for in JSON_ADE", program);
}

typedef enum {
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

typedef struct {
    char **items;
    size_t count;
    size_t capacity;
} StringList;

typedef struct {
    uint16_t id;
    char *alias;
    char *name;
    MeasurementKind kind;
    StringList enumValues;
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
    memory_arena arena;

    char *board_ip;
    char *board_mac;

    vl_file_paths measurements_files;
    vl_file_paths packets_files;
    vl_file_paths sockets_files;

    MeasurementList measurements;
    PacketList packets;
    PacketList orders;
    SocketList sockets;
} Codegen_Data;

char* FindBoardJson(const char *board, string_builder *sb)
{
    if(!SbReadEntireFile("JSON_ADE/boards.json", sb)) {
        return false;
    }

    vl_serialize_context ctx = GetDeserializeContext(SerializeType_JSON, .buffer = sb.items, .buffer_size = sb.count);

    VL_ObjectBegin(&ctx);
    view attr = {0};
    view boardView = ViewFromCstr(board);
    while(VL_AttributeNameView(&ctx, &attr)) {
        if(ViewEq(attr, boardView)) {
            char *file;
            if(!VL_SerializeOpString(&ctx, &file)) {
                fprintf(stderr, "Missing the value for key \""VIEW_FMT"\" in file %s\n", VIEW_ARG(attr), "JSON_ADE/boards.json");
                return 0;
            }
            return file;
        } else {
            view file;
            if(!VL_SerializeOpView(&ctx, &file)) {
                fprintf(stderr, "Missing the value for key \""VIEW_FMT"\" in file %s\n", VIEW_ARG(attr), "JSON_ADE/boards.json");
                return 0;
            }
        }

        attr.count = 0;
    }

    sb->count = 0;
    return true;
}

// checks if it's a valid C variable name
bool CheckIdentifier(char *identifier)
{
    bool ok = (identifier[0] >= '_') ||
        (identifier[0] >= 'a' && identifier[0] <= 'z') ||
        (identifier[0] >= 'A' && identifier[0] <= 'Z');

    for(identifier++; ok && identifier; identifier++) {
        ok = (identifier[0] >= '_') ||
             (identifier[0] >= 'a' && identifier[0] <= 'z') ||
             (identifier[0] >= 'A' && identifier[0] <= 'Z') ||
             (identifier[0] >= '0' && identifier[0] <= '9');
    }

    return ok;
}

bool ParseBoardJson(Codegen_Data *data, char *file, string_builder *sb)
{
    if(!SbReadEntireFile("JSON_ADE/boards.json", sb)) {
        return false;
    }

    vl_serialize_context ctx = GetDeserializeContext(SerializeType_JSON, .buffer = sb.items, .buffer_size = sb.count);

    VL_ObjectBegin(&ctx);
    view attr = {0};
    view viewVal;

    while(VL_AttributeNameView(&ctx, &attr)) {
        if(ViewEq(attr, VIEW_STATIC("board_ip"))) {
            if(!VL_SerializeOpView(&ctx, &viewVal)) {
                fprintf(stderr, "Expected string value for key \"" VIEW_FMT "\" in file %s\n", VIEW_ARG(attr), file);
                return false;
            }

            data->board_ip = Arena_strndup(&data->arena, viewVal.items, viewVal.count);
        } else if(ViewEq(attr, VIEW_STATIC("mac"))) {
            if(!VL_SerializeOpView(&ctx, &viewVal)) {
                fprintf(stderr, "Expected string value for key \"" VIEW_FMT "\" in file %s\n", VIEW_ARG(attr), file);
                return false;
            }

            data->board_mac = Arena_strndup(&data->arena, viewVal.items, viewVal.count);
        } else if(ViewEq(attr, VIEW_STATIC("measurements"))) {
            VL_ArrayBegin(&ctx, "measurement");
            while(VL_SerializeOpView(&ctx, &viewVal)) {
                char *val = Arena_strndup(&data->arena, viewVal.items, viewVal.count);
                DaAppend(&data->measurements_files, val);
            }
            VL_ArrayEnd(&ctx);
        } else if(ViewEq(attr, VIEW_STATIC("packets"))) {
            VL_ArrayBegin(&ctx, "packet");
            while(VL_SerializeOpView(&ctx, &viewVal)) {
                char *val = Arena_strndup(&data->arena, viewVal.items, viewVal.count);
                DaAppend(&data->packets_files, val);
            }
            VL_ArrayEnd(&ctx);
        } else if(ViewEq(attr, VIEW_STATIC("sockets"))) {
            VL_ArrayBegin(&ctx, "socket");
            while(VL_SerializeOpView(&ctx, &viewVal)) {
                char *val = Arena_strndup(&data->arena, viewVal.items, viewVal.count);
                DaAppend(&data->sockets_files, val);
            }
            VL_ArrayEnd(&ctx);
        } else {
            VL_Log(VL_INFO, "Ignored attribute " VIEW_FMT, VIEW_ARG(attr));
        }
        attr.count = 0;
    }

    sb->count = 0;
    return true;
}

bool ParseMeasurementJSON(Codegen_Data *data, vl_serialize_context *ctx, char *file)
{
    VL_ArrayBegin(ctx, "measurement");

    view attr = {0};
    view viewVal
    int64_t intVal;

    for(int idx = 0; VL_ObjectBegin(ctx); idx++) {
        Measurement meas = {0};

        while(VL_AttributeNameView(ctx, &attr)) {
            if(ViewEq(attr, VIEW_STATIC("id"))) {
                if(!VL_SerializeOpInt(ctx, &intVal)) {
                    fprintf(stderr, "Expected integer value for key \""VIEW_FMT"\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                meas.id = (uint16_t)intVal;
            } else if(ViewEq(attr, VIEW_STATIC("alias"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                meas.alias = Arena_strndup(&data->arena, viewVal.items, viewVal.count);
            } else if(ViewEq(attr, VIEW_STATIC("name"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                meas.name = Arena_strndup(&data->arena, viewVal.items, viewVal.count);
            } else if(ViewEq(attr, VIEW_STATIC("type"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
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
                    fprintf(stderr, "Unknown type for measurement '"VIEW_FMT"' in elem %d of array in file %s\n");
                    return false;
                }
            } else if(ViewEq(attr, VIEW_STATIC("enumValues"))) {
                VL_ArrayBegin(ctx);

                while(VL_SerializeOpView(ctx, &viewVal)) {
                    char *val = Arena_strndup(&data->arena, viewVal.items, viewVal.count);
                    DaAppend(&meas.enumValues, val);
                }

                VL_ArrayEnd(ctx);
            } else {
                VL_Log(VL_INFO, "Ignored attribute " VIEW_FMT, VIEW_ARG(attr));
            }

            attr.count = 0;
        }

        if(meas.id >= 8192) {
            fprintf(stderr, "Wrong id for measurement %d in file %s, must be in range [0, 8192)\n", idx, file);
            return false;
        }

        if(!CheckIdentifier(meas.alias)) {
            fprintf(stderr, "Invalid alias for measurement %d in file %s, must be an alphanumeric string starting without a number\n");
            return false;
        }

        if((meas.kind = MeasurementKind_Enum) && (meas.enumValues.count == 0)) {
            fprintf(stderr, "Expected enumValues to have at least one enum value when type is \"enum\" for measurement %d in file %s\n", idx, file);
            return false;
        }

        DaAppend(&data->measurements, meas);
    }

    return true;
}

bool ParsePacketJSON(Codegen_Data *data, vl_serialize_context *ctx, char *file)
{
    VL_ArrayBegin(ctx, "packet");

    view attr = {0};
    view viewVal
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
                    fprintf(stderr, "Expected integer value for key \""VIEW_FMT"\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                pack.id = (uint16_t)intVal;
            } else if(ViewEq(attr, VIEW_STATIC("name"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                pack.name = Arena_strndup(&data->arena, viewVal.items, viewVal.count);
            } else if(ViewEq(attr, VIEW_STATIC("type"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                if(ViewEq(viewVal, VIEW_STATIC("data"))) {
                    kind = 1;
                } else if(ViewEq(viewVal, VIEW_STATIC("order"))) {
                    kind = 2;
                } else {
                    fprintf(stderr, "Unknown type for packet '"VIEW_FMT"' in elem %d of array in file %s\n");
                    return false;
                }
            } else if(ViewEq(attr, VIEW_STATIC("variables"))) {
                VL_ArrayBegin(ctx);

                while(VL_SerializeOpView(ctx, &viewVal)) {
                    char *val = Arena_strndup(&data->arena, viewVal.items, viewVal.count);
                    DaAppend(&meas.variables, val);
                }

                VL_ArrayEnd(ctx);
            } else if(ViewEq(attr, VIEW_STATIC("period_type"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                if(ViewEq(viewVal, VIEW_STATIC("us"))) {
                    multiplier = 1.0;
                } else if(ViewEq(viewVal, VIEW_STATIC("ms"))) {
                    multiplier = 1000.0;
                } else {
                    fprintf(stderr, "Unknown period_type for packet '"VIEW_FMT"' in elem %d of array in file %s\n");
                    return false;
                }
            } else if(ViewEq(attr, VIEW_STATIC("period"))) {
                if(!VL_SerializeOpFloat(ctx, &period)) {
                    fprintf(stderr, "Expected numeric value for key \""VIEW_FMT"\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }
            } else {
                VL_Log(VL_INFO, "Ignored attribute " VIEW_FMT, VIEW_ARG(attr));
            }

            attr.count = 0;
        }

        if(pack.id >= 8192) {
            fprintf(stderr, "Wrong id for packet %d in file %s, must be in range [0, 8192)\n", idx, file);
            return false;
        }
        
        if(kind == 1) {
            if(pack.variables.count == 0) {
                fprintf(stderr, "Need at least one variable for packet %d in file %s\n", idx, file);
                return false;
            }

            DaAppend(&data->packets, pack);
        } else if(kind == 2) {
            if(period != 0.0 || multiplier != 0.0) {
                fprintf(stderr, "Not sending an order with a period so why specify it? order %d in file %s\n", idx, file);
                return false;
            }

            DaAppend(&data->orders, pack);
        } else {
            fprintf(stderr, "Expected type for packet %d in file %s, must be \"data\" or \"order\"\n", idx, file);
            return false;
        }
    }

    return true;
}

bool ParseSocketJSON(Codegen_Data *data, vl_serialize_context *ctx, char *file)
{
    VL_ArrayBegin(ctx, "socket");

    view attr = {0};
    view viewVal
    int64_t intVal;

    for(int idx = 0; VL_ObjectBegin(ctx); idx++) {
        Socket sock = {0};

        while(VL_AttributeNameView(ctx, &attr)) {
            if(ViewEq(attr, VIEW_STATIC("name"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                sock.name = Arena_strndup(&data->arena, viewVal.items, viewVal.count);
            } else if(ViewEq(attr, VIEW_STATIC("type"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                if(ViewEq(viewVal, VIEW_STATIC("DatagramSocket"))) {}
                else if(ViewEq(viewVal, VIEW_STATIC("ServerSocket"))) {}
                else {
                    fprintf(stderr, "Unknown type for socket '"VIEW_FMT"' in elem %d of array in file %s\n");
                    return false;
                }
            } else if(ViewEq(attr, VIEW_STATIC("port"))) {
                if(!VL_SerializeOpInt(ctx, &intVal)) {
                    fprintf(stderr, "Expected numeric value for key \""VIEW_FMT"\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                sock.port = (uint16_t)intVal;
            } else if(ViewEq(attr, VIEW_STATIC("remote_ip"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                sock.remote_ip = Arena_strndup(&data->arena, viewVal.items, viewVal.count);
            } else {
                VL_Log(VL_INFO, "Ignored attribute " VIEW_FMT, VIEW_ARG(attr));
            }

            attr.count = 0;
        }

        if(!sock.type || !sock.name || sock.port == 0) {
            fprintf(stderr, "Expected socket type, name and port in elem %d of array in %s\n", idx, file);
            return false;
        }

        DaAppend(&data->sockets, sock);
    }

    return true;
}

bool ParseMeasurements(Codegen_Data *data, string_builder *sb)
{
    for(size_t i = 0; i < data->measurements_files.count; i++) {
        char *file = data->measurements_files.items[i];
        if(!SbReadEntireFile(file, sb)) {
            return false;
        }

        vl_serialize_context ctx = GetDeserializeContext(SerializeType_JSON, .buffer = sb.items, .buffer_size = sb.count);

        if(!ParseMeasurementJSON(data, &ctx, file)) {
            return false;
        }

        sb.count = 0;
    }
}

bool ParsePackets(Codegen_Data *data, string_builder *sb)
{
    for(size_t i = 0; i < data->packets_files.count; i++) {
        char *file = data->packets_files.items[i];
        if(!SbReadEntireFile(file, sb)) {
            return false;
        }

        vl_serialize_context ctx = GetDeserializeContext(SerializeType_JSON, .buffer = sb.items, .buffer_size = sb.count);

        if(!ParsePacketJSON(data, &ctx, file)) {
            return false;
        }

        sb.count = 0;
    }
}

int main(int argc, char **argv)
{
    if(argc < 2) {
        Usage(argv[0]);
        return 1;
    }

    string_builder backing;

    char *file = FindBoardJson(argv[1], &backing);
    if(!file) {
        return 1;
    }

    Codegen_Data data = {0};
    // pretty big arena allocated in globals to keep all strings
    data.arena = arenaTemp;

    if(!ParseBoardJson(&data, file, &backing)) {
        return 1;
    }
    free(file);

    if(!ParseMeasurements(&data, &backing)) {
        return 1;
    }

    if(!ParsePackets(&data, &backing)) {
        return 1;
    }

    // done parsing
    // now code generation...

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
}

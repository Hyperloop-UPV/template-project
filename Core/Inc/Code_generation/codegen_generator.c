#include "codegen.h"
#include <inttypes.h>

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

uint64_t GitHashFirst8Bytes(const char *folder)
{
    uint64_t result = 0;

    // run git
    vl_cmd cmd = {0};
    CmdAppend(&cmd, "git", "-C", folder, "rev-parse", "HEAD");

    // Temp file for stdout (unique enough name)
    size_t tempMark = VL_TempSave();
    char *out_path = temp_sprintf(
        "git_hash_%" PRIx64 ".tmp", (uint64_t)cmd.items
    );

    /* /dev/null is automatically mapped to NUL on Windows by the lib */
    bool ok = CmdRun(&cmd, .stdoutPath = out_path, .stderrPath = "/dev/null");
    CmdFree(cmd);
    if (!ok) {
        VL_TempRewind(tempMark);
        return 0;
    }

    // Read file
    vl_fd fd = VL_FopenForRead(out_path);
    if (fd == VL_INVALID_FD) {
        VL_DeleteFile(out_path);
        VL_TempRewind(tempMark);
        return 0;
    }

    char buf[64];
    uint32_t bytesRead = 0;
    bool readOk = VL_FileRead(fd, buf, sizeof(buf), &bytesRead);
    VL_FileClose(fd);
    VL_DeleteFile(out_path);
    VL_TempRewind(tempMark);

    // 8 first bytes -> need at least 16 bytes
    if (!readOk || bytesRead < 16) return 0;

    // Parse first 16 hex chars as big endian uint64_t
    for(int i = 0; i < 16; i++) {
        char c = buf[i];
        uint64_t digit;
        if (c >= '0' && c <= '9') {
            digit = (uint64_t)(c - '0');
        } else if (c >= 'a' && c <= 'f') {
            digit = (uint64_t)(c - 'a' + 10);
        } else if (c >= 'A' && c <= 'F') {
            digit = (uint64_t)(c - 'A' + 10);
        } else {
            return 0;
        }
        result = (result << 4) | digit;
    }

    return result;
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

void GenerateProtectionValue(string_builder *sb, Measurement *meas, int protIdx, int valIdx)
{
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

    Protection *prot = meas->protections.items + protIdx;
    if(meas->kind != MeasurementKind_Enum) {
        SbAppendf(sb, format, prot->value[valIdx]);
    } else {
        char **enumVals = meas->enumValues.items;
        char *enumName = MakeAdaCase(meas->alias);
        SbAppendf(sb, "Comms::%s::%s", enumName, enumVals[(int)prot->value[valIdx]]);
    }
}

void GenerateProtectionMessage(string_builder *sb, Measurement *meas, Protection *prot)
{
    const char *format;
    const char *protMsg;
    switch(meas->kind) {
        case MeasurementKind_Enum:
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

    switch(prot->kind) {
        case ProtectionKind_Equal: protMsg = "is not equal to"; break;
        case ProtectionKind_NotEqual: protMsg = "is equal to"; break;
        case ProtectionKind_Range: protMsg = "out of range"; break;
        case ProtectionKind_Below: protMsg = "below"; break;
        case ProtectionKind_Above: protMsg = "above"; break;
        default: protMsg = "";
    }

    SbAppendf(sb, "Value %s ", protMsg);

    if(meas->kind != MeasurementKind_Enum) {
        if(prot->kind == ProtectionKind_Range) {
            SbAppendCstr(sb, "[");
            SbAppendf(sb, format, prot->value[0]);
            SbAppendCstr(sb, ", ");
            SbAppendf(sb, format, prot->value[1]);
            SbAppendCstr(sb, "]");
        } else {
            SbAppendf(sb, format, prot->value[0]);
        }
    } else {
        char **enumVals = meas->enumValues.items;
        char *enumName = MakeAdaCase(meas->alias);
        if(prot->kind == ProtectionKind_Range) {
            SbAppendCstr(sb, "[");
            SbAppendf(sb, "Comms::%s::%s", enumName, enumVals[(int)prot->value[0]]);
            SbAppendCstr(sb, ", ");
            SbAppendf(sb, "Comms::%s::%s", enumName, enumVals[(int)prot->value[1]]);
            SbAppendCstr(sb, "]");
        } else {
            SbAppendf(sb, "Comms::%s::%s", enumName, enumVals[(int)prot->value[0]]);
        }
    }

    SbAppendf(sb, " (measured: %s)", format);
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
                packed ? "__attribute__((packed)) " : "",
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

    SbAppendCstr(sb,
        "/* Expected usage:\n"
        " 1. Use Comms::start() function to start all communications\n"
        " 2. Change the values of the struct attributes of\n"
        "    the Comms struct which is of format packet_%%s_data\n"
        " 3. If not using 'period' and 'period_type' in packets in ADJ,\n"
        "    to send the data you need to use Comms::copy_packet_%%s()\n"
        "    before using <udp_socket>->send_packet(...)\n"
        "    this is temporary and will be changed when\n"
        "    the backend supports implicitly aligned packets.\n"
        " 4. If you want to wait until the adj hash check is done\n"
        "    wait until `handled_adj_hash_order` is true\n"
        "    after calling `start` function).\n"
        "*/\n"
        "\n"
    );

    SbAppendf(sb, "#define BOARD_IP_ADDRESS  \"%s\"\n", data->board_ip);
    SbAppendf(sb, "#define BOARD_MAC_ADDRESS \"%s\"\n", data->board_mac);
    SbAppendCstr(sb, "\n");

    // get the hash of the current directory
    uint64_t hash = GitHashFirst8Bytes(".");
    SbAppendf(sb, "static constexpr uint64_t ADJ_HASH = 0x%" PRIx64 ";\n", hash);

    SbAppendCstr(sb,
        "\n"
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
            SbAppendf(sb,
                "  inline static %s order_%s_data{};\n",
                MakeAdaCase(order->name), order->name
            );
        }
    }

    if(data->orders.count > 0) {
        SbAppendCstr(sb,
            "  // Internal order data is used to avoid using invalid order measurements\n"
            "  // Before they have been checked by the callback\n"
        );
    }

    for(size_t i = 0; i < data->orders.count; i++) {
        Packet *order = data->orders.items + i;
        if(order->variables.count > 0) {
            SbAppendf(sb,
                "  inline static %s _order_%s_data_internal{};\n",
                MakeAdaCase(order->name), order->name
            );
        }
    }

    // ADJ hash recieved values
    SbAppendCstr(sb,
        "  inline static uint64_t adj_order_fault_data{};\n"
        "  inline static uint64_t adj_order_warning_data{};\n"
        "  inline static bool handled_adj_hash_order{};\n"
    );

    SbAppendCstr(sb, "\n");
    for(size_t i = 0; i < data->orders.count; i++) {
        Packet *order = data->orders.items + i;
        SbAppendf(sb, "  inline static Order order_%s{};\n", order->name);
    }

    // ADJ hash orders
    SbAppendCstr(sb, "  inline static Order adj_order_fault{};\n");
    SbAppendCstr(sb, "  inline static Order adj_order_warning{};\n");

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
            SbAppendf(sb, "  inline static uint16_t rr_packets_%d_idx = 0;\n", (int)i);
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

            SbAppendCstr(sb, "  };\n");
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
            "    bool ok = true;\n",
            order->name
        );

        // does not fail if there are no order measurements
        if(!FindPacketMeasurements(data, order, &packMeas)) {
            return false;
        }

        for(size_t j = 0; j < packMeas.count; j++) {
            Measurement *meas = packMeas.items + j;
            for(size_t k = 0; k < meas->protections.count; k++) {
                Protection *prot = meas->protections.items + k;
                switch(prot->kind) {
                    case ProtectionKind_None: break;

                    case ProtectionKind_Equal: {
                        SbAppendf(sb,
                            "    ok = ok && _order_%s_data_internal.%s == ",
                            order->name, meas->alias
                        );
                        GenerateProtectionValue(sb, meas, k, 0);
                    } break;

                    case ProtectionKind_NotEqual: {
                        SbAppendf(sb,
                            "    ok = ok && _order_%s_data_internal.%s != ",
                            order->name, meas->alias
                        );
                        GenerateProtectionValue(sb, meas, k, 0);
                    } break;

                    case ProtectionKind_Range: {
                        SbAppendf(sb,
                            "    ok = ok && _order_%s_data_internal.%s >= ",
                            order->name, meas->alias
                        );
                        GenerateProtectionValue(sb, meas, k, 0);
                        SbAppendf(sb,
                            " && _order_%s_data_internal.%s <= ",
                            order->name, meas->alias
                        );
                        GenerateProtectionValue(sb, meas, k, 1);
                    } break;

                    case ProtectionKind_Below: {
                        SbAppendf(sb,
                            "    ok = ok && _order_%s_data_internal.%s >= ",
                            order->name, meas->alias
                        );
                        GenerateProtectionValue(sb, meas, k, 0);
                    } break;

                    case ProtectionKind_Above: {
                        SbAppendf(sb,
                            "    ok = ok && _order_%s_data_internal.%s <= ",
                            order->name, meas->alias
                        );
                        GenerateProtectionValue(sb, meas, k, 0);
                    } break;
                }

                SbAppendCstr(sb, ";\n");
                SbAppendf(sb,
                    "    if (!ok) {\n"
                    "      %s(\"",
                    prot->shouldFault ? "FAULT" : "WARNING"
                );
                GenerateProtectionMessage(sb, meas, prot);

                SbAppendf(sb, "\", _order_%s_data_internal.%s);\n"
                    "      return;\n"
                    "    }\n",
                    order->name, meas->alias
                );
            }
        }

        if(order->variables.count > 0) {
            SbAppendf(sb,
                "    if (ok) {\n"
                "      order_%s_data = _order_%s_data_internal;\n"
                "    }\n",
                order->name,
                order->name
            );
        }

        SbAppendf(sb,
            "    %s_flag = ok;\n"
            "  }\n",
            order->name
        );
    }

    SbAppendCstr(sb,
        "\n"
        "  ///////////////////////////////////////\n"
        "  static void adj_order_cb(bool should_fault, uint64_t got)\n"
        "  {\n"
        "    uint64_t expected = ADJ_HASH;\n"
        "    handled_adj_hash_order = got == expected;\n"
        "    if (handled_adj_hash_order) {\n"
        "      INFO(\"ADJ hash checked successfully.\");\n"
        "    } else if (should_fault) {\n"
        "      FAULT(\"Invalid ADJ hash. Expected '%lx' got '%lx'\", expected, got);\n"
        "    } else {\n"
        "      WARNING(\"Invalid ADJ hash. Expected '%lx' got '%lx'\", expected, got);\n"
        "    }\n"
        "  }\n"
        "  static void adj_order_fault_cb()\n"
        "  {\n"
        "    adj_order_cb(true, adj_order_fault_data);\n"
        "  }\n"
        "  static void adj_order_warning_cb()\n"
        "  {\n"
        "    adj_order_cb(false, adj_order_warning_data);\n"
        "  }\n"
        "  ///////////////////////////////////////\n"
    );

    SbAppendCstr(sb, "\n");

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
                "    ok = ok && order_%s.init(%u, &%s_cb, &_order_%s_data_internal, sizeof(_order_%s_data_internal));\n",
                order->name,
                order->id,
                order->name,
                order->name,
                order->name
            );
        } else {
            SbAppendf(sb,
                "    ok = ok && order_%s.init(%u, &%s_cb);\n",
                order->name,
                order->id,
                order->name
            );
        }
    }

    // ADJ hash orders (id 2 for fault, id 3 for warning)
    SbAppendCstr(sb,
        "    ok = ok && adj_order_fault.init(2, &adj_order_fault_cb, &adj_order_fault_data, sizeof(adj_order_fault_data));\n"
        "    ok = ok && adj_order_warning.init(3, &adj_order_warning_cb, &adj_order_warning_data, sizeof(adj_order_warning_data));\n"
    );

    SbAppendCstr(sb,
        "    return ok;\n"
        "  }\n"
    );

    SbAppendCstr(sb, "\n"
        "  static void start(void)\n"
        "  {\n"
    );

    for(size_t i = 0; i < data->sockets.count; i++) {
        Socket *sock = data->sockets.items + i;
        if(!strcmp(sock->type, "DatagramSocket")) {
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
    SbAppendCstr(sb, "\n");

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
            char *socket = "";
            for(size_t pIdx = 0; pIdx < data->packets.count; pIdx++) {
                Packet *pack = data->packets.items + pIdx;
                if(period_count.items[i][0] == pack->period) {
                    socket = pack->socket;
                    SbAppendf(sb,
                        "        case %d: {\n"
                        "          copy_packet_%s();\n"
                        "        } break;\n",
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
                "    });\n"
                "\n",
                socket, (int)i, (int)i,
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
                        "      %s->send_packet(packet_%s);\n"
                        "    });\n"
                        "\n",
                        pack->period,
                        pack->name,
                        pack->socket, pack->name
                    );
                }
            }
        }
    }

    // remove trailine '\n'
    sb->count -= 1;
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
                if(!prot->shouldFault) {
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

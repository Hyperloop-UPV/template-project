#include "codegen.h"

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

    bool foundVersion = false;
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
        } else if(ViewEq(attr, VIEW_STATIC("version"))) {
            if(!VL_SerializeOpView(&ctx, &viewVal)) {
                fprintf(stderr, "[ERROR] Expected a string for 'version' attribute in general_info.json\n");
                return false;
            }

            if(!ViewEq(viewVal, VIEW_STATIC("3"))) {
                fprintf(stderr,
                    "[ERROR] Code generation is made for adj version 3, using version '" VIEW_FMT "'\n",
                    VIEW_ARG(viewVal)
                );
                return false;
            }

            foundVersion = true;
        } else {
            VL_Log(VL_INFO, "Ignored unknown attribute " VIEW_FMT, VIEW_ARG(attr));
        }

        attr.count = 0;
    }

    if(!foundVersion) {
        fprintf(stderr, "[ERROR] Did not find 'version' attribute in general_info.json\n");
        return false;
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
            } else if(ViewEq(attr, VIEW_STATIC("podUnits"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }
                // just ignore
            } else if(ViewEq(attr, VIEW_STATIC("displayUnits"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }
                // just ignore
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
                    return false;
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
            } else if(ViewEq(attr, VIEW_STATIC("socket"))) {
                if(!VL_SerializeOpView(ctx, &viewVal)) {
                    fprintf(stderr, "[ERROR] Expected string value for key \"" VIEW_FMT "\" in elem %d of array in file %s\n", VIEW_ARG(attr), idx, file);
                    return false;
                }

                pack.socket = Arena_strndup(data->arena, viewVal.items, viewVal.count);
            } else {
                VL_Log(VL_INFO, "Ignored unknown attribute " VIEW_FMT, VIEW_ARG(attr));
            }

            attr.count = 0;
        }

        if(pack.id >= 8192) {
            fprintf(stderr, "[ERROR] Wrong id for packet %d in file %s, must be in range [0, 8192)\n", idx, file);
            return false;
        }

        pack.period = period * multiplier;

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

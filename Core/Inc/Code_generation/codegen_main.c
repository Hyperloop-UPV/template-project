// 64 MB
#define VICLIB_TEMP_SIZE (64*1024*1024)
#define VICLIB_IMPLEMENTATION

#include "codegen.h"
#include "codegen_parser.c"
#include "codegen_generator.c"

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

/*
Usage: argv[0] <board_name>
*/
void Usage(const char *program)
{
    printf("Usage: %s <board_name>\n"
           "board_name being a board to search for in JSON_ADE", program);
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

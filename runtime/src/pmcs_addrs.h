#pragma once
#include <cstring>

inline bool pmcs_is_build(const char* name) {
    return name && (!std::strcmp(name, "CNFP01") || !std::strcmp(name, "CNFE01"));
}

#ifdef PMCS_CNFE01
#define PMCS_SYS_REGION          2
#define PMCS_ADDR_PARTY_UPDATE   0x02317314u
#define PMCS_ADDR_MARIO_UPDATE   0x0231D158u
#define PMCS_ADDR_GX2_DRAW_LR    0x02708A40u
#define PMCS_ADDR_HEAP_CREATE_LR 0x0241452Cu
#define PMCS_ADDR_HEAP_ALLOC_LR  0x02414520u
#define PMCS_ADDR_MOVIE_SKIP_LR  0x024333B0u
#define PMCS_ADDR_TWIST_SHOW_LR  0x0254A600u
#define PMCS_FN_PROJ_XZ          f_02413868
#define PMCS_FN_RESOLVE_HANDLE   f_0226DBCC
#define PMCS_FN_ITEM_REPR        f_0225A598
#define PMCS_FN_ITEM_HIDE        f_02261BF4
#else
#define PMCS_SYS_REGION          4
#define PMCS_ADDR_PARTY_UPDATE   0x023173F0u
#define PMCS_ADDR_MARIO_UPDATE   0x0231D234u
#define PMCS_ADDR_GX2_DRAW_LR    0x02708B1Cu
#define PMCS_ADDR_HEAP_CREATE_LR 0x02414608u
#define PMCS_ADDR_HEAP_ALLOC_LR  0x024145FCu
#define PMCS_ADDR_MOVIE_SKIP_LR  0x0243348Cu
#define PMCS_ADDR_TWIST_SHOW_LR  0x0254A6DCu
#define PMCS_FN_PROJ_XZ          f_02413944
#define PMCS_FN_RESOLVE_HANDLE   f_0226DC58
#define PMCS_FN_ITEM_REPR        f_0225A624
#define PMCS_FN_ITEM_HIDE        f_02261C80
#endif

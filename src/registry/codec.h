#ifndef CODEC_H
#define CODEC_H

#include "data/json.h"
#include "data/nbt.h"
#include "memory/allocators/arena.h"
#include "world/data/damage_type.h"
#include "world/data/dimension_type.h"
#include "world/data/mob_variants.h"
#include "world/data/painting_variant.h"
#include "world/data/biome.h"

#define DECLARE_FROM_JSON(T, name)                                                                 \
    T name##_from_json(JSON* json, Arena* scratch_arena, Arena* persistent_arena);                 \
    void name##_from_json_generic(                                                                 \
        JSON* json, Arena* scratch_arena, Arena* persistent_arena, void* out_data)

#define DECLARE_TO_NBT(T, name)                                                                    \
    void name##_to_nbt(const T* obj, Arena* scratch_arena, Arena* persistent_arena, NBT* out_nbt); \
    void name##_to_nbt_generic(                                                                    \
        const void* obj, Arena* scratch_arena, Arena* persistent_arena, NBT* out_nbt)

#define json_easy_get_bool(parent, obj, name)                                                        \
    {                                                                                              \
        JSONHandle handle = json_move_to_name(parent, STR_LITERAL(#name));                         \
        (obj).name        = json_get_bool(handle);                                                 \
    }

#define json_easy_get_int(parent, obj, name)                                                         \
    {                                                                                              \
        JSONHandle handle = json_move_to_name(parent, STR_LITERAL(#name));                         \
        (obj).name        = json_get_int(handle);                                                  \
    }

#define json_easy_get_float(parent, obj, name)                                                       \
    {                                                                                              \
        JSONHandle handle = json_move_to_name(parent, STR_LITERAL(#name));                         \
        (obj).name        = json_get_float(handle);                                                \
    }

static inline string json_easy_get_string(JSONHandle parent, const char* name, Arena* arena) {
    JSONHandle handle = json_move_to_name(parent, str_view(name));
    if (!json_is_ok(handle))
        return (string) {};

    if (json_get_type(handle) != JSON_STRING)
        return (string) {};

    string* str = json_get_string(handle);
    return str_create_copy(*str, arena);
}

static inline u64 json_easy_get_enum(
    JSONHandle parent, const char* name, const char** values, u64 value_count, Arena* scratch) {
    ArenaCheckpoint chk = arena_create_checkpoint(scratch);
    string str          = json_easy_get_string(parent, name, scratch);

    u64 index = value_count;
    for (u64 i = 0; i < value_count; i++) {
        if (str_compare_cstr(str, values[i]) == 0) {
            index = i;
            break;
        }
    }
    arena_restore_checkpoint(chk);
    return index;
}

#define nbt_easy_bool(nbt, obj, name)                                                              \
    {                                                                                              \
        nbt_put_simple(                                                                            \
            nbt, STR_LITERAL(#name), NBT_BYTE, (union NBTSimpleValue) {.byte = ((obj)->name)});    \
    }

#define nbt_easy_int(nbt, obj, name)                                                               \
    nbt_put_simple(                                                                                \
        nbt, STR_LITERAL(#name), NBT_INT, (union NBTSimpleValue) {.integer = ((obj)->name)});

#define nbt_easy_long(nbt, obj, name)                                                              \
    {                                                                                              \
        nbt_put_simple(nbt,                                                                        \
                       STR_LITERAL(#name),                                                         \
                       NBT_LONG,                                                                   \
                       (union NBTSimpleValue) {.long_num = ((obj)->name)});                        \
    }

#define nbt_easy_double(nbt, obj, name)                                                            \
    {                                                                                              \
        nbt_put_simple(nbt,                                                                        \
                       STR_LITERAL(#name),                                                         \
                       NBT_DOUBLE,                                                                 \
                       (union NBTSimpleValue) {.double_num = ((obj)->name)});                      \
    }

#define nbt_easy_float(nbt, obj, name)                                                             \
    {                                                                                              \
        nbt_put_simple(nbt,                                                                        \
                       STR_LITERAL(#name),                                                         \
                       NBT_FLOAT,                                                                  \
                       (union NBTSimpleValue) {.float_num = ((obj)->name)});                       \
    }

#define nbt_easy_str(nbt, obj, name)                                                               \
    {                                                                                              \
        nbt_put_str(nbt, STR_LITERAL(#name), (obj)->name);                                         \
    }

#define nbt_easy_str_2(nbt, name, value)                                                           \
    {                                                                                              \
        nbt_put_str(nbt, STR_LITERAL(#name), STR_LITERAL(#name));                                  \
    }

DECLARE_FROM_JSON(DimensionType, dimension_type);
DECLARE_FROM_JSON(DamageType, damage_type);
DECLARE_FROM_JSON(PaintingVariant, painting_variant);
DECLARE_FROM_JSON(WolfVariant, wolf_variant);
DECLARE_FROM_JSON(Biome, biome);

DECLARE_TO_NBT(DimensionType, dimension_type);
DECLARE_TO_NBT(DamageType, damage_type);
DECLARE_TO_NBT(PaintingVariant, painting_variant);
DECLARE_TO_NBT(WolfVariant, wolf_variant);
DECLARE_TO_NBT(Biome, biome);

#endif /* ! CODEC_H */

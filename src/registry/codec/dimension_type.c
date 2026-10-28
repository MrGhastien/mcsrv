#include "world/data/dimension_type.h"
#include "data/json.h"
#include "definitions.h"
#include "memory/allocators/arena.h"
#include "platform/platform.h"
#include "registry/codec.h"
#include "registry/codec/internal.h"
#include "resource/resource_id.h"
#include "utils/string.h"
#include <wchar.h>

static const string int_provider_type_names[] = {
    [INT_PROVIDER_CONSTANT]         = STR_STATIC("constant"),
    [INT_PROVIDER_UNIFORM]          = STR_STATIC("uniform"),
    [INT_PROVIDER_BIASED_TO_BOTTOM] = STR_STATIC("biased_to_bottom"),
    [INT_PROVIDER_CLAMPED]          = STR_STATIC("clamped"),
    [INT_PROVIDER_CLAMPED_NORMAL]   = STR_STATIC("clamped_normal"),
    [INT_PROVIDER_WEIGHTED_LIST]    = STR_STATIC("weighted_list"),
};

static enum IntProviderType int_provider_parse_type(const string str, Arena* scratch_arena) {
    static const size_t type_count =
        sizeof int_provider_type_names / sizeof(*int_provider_type_names);

    ResourceID id;
    if (!resid_parse(str, scratch_arena, &id))
        return INT_PROVIDER_INVALID;

    for (size_t i = 0; i < type_count; i++) {
        if (resid_is_path(&id, int_provider_type_names[i]))
            return i;
    }
    return INT_PROVIDER_INVALID;
}

static IntOrProvider
int_provider_from_json(JSONHandle root, Arena* scratch_arena, Arena* persistent_arena) {

    enum JSONType json_type = json_get_type(root);
    if (json_type == JSON_INT) {
        return (IntOrProvider){
            .is_provider   = false,
            .data.constant = json_get_int(root),
        };
    }

    JSONHandle type_handle = json_move_to_name(root, STR_LITERAL("type"));
    string* type_name      = json_get_string(type_handle);
    json_move_to_parent(root);

    enum IntProviderType type = int_provider_parse_type(*type_name, scratch_arena);
    if (type == INT_PROVIDER_INVALID) {
        return (IntOrProvider){
            .is_provider = true,
        };
    }

    IntProvider* provider = arena_allocate(persistent_arena, sizeof *provider);
    provider->type        = type;

    switch (type) {
    case INT_PROVIDER_CONSTANT: {
        JSONHandle value_handle       = json_move_to_name(root, STR_LITERAL("value"));
        provider->data.constant_value = json_get_int(value_handle);
        break;
    }
    case INT_PROVIDER_UNIFORM:
    case INT_PROVIDER_BIASED_TO_BOTTOM:
        json_easy_get_int(root, provider->data.uniform_or_biased, min_inclusive);
        json_easy_get_int(root, provider->data.uniform_or_biased, max_inclusive);
        break;
    case INT_PROVIDER_CLAMPED:
        json_easy_get_int(root, provider->data.clamped, min_inclusive);
        json_easy_get_int(root, provider->data.clamped, max_inclusive);
        provider->data.clamped.source =
            int_provider_from_json(root, scratch_arena, persistent_arena);
        break;
    case INT_PROVIDER_CLAMPED_NORMAL:
        json_easy_get_int(root, provider->data.clamped_normal, min_inclusive);
        json_easy_get_int(root, provider->data.clamped_normal, max_inclusive);
        json_easy_get_float(root, provider->data.clamped_normal, mean);
        json_easy_get_float(root, provider->data.clamped_normal, deviation);
        break;
    case INT_PROVIDER_WEIGHTED_LIST:
        JSONHandle distrib_handle = json_move_to_name(root, STR_LITERAL("distribution"));
        size_t length             = json_get_length(root);
        provider->data.weighted_list.entry_count = length;
        if (length == 0) {
            provider->data.weighted_list.entries = NULL;
            break;
        }

        provider->data.weighted_list.entries =
            arena_allocate(persistent_arena, length * sizeof *provider->data.weighted_list.entries);
        size_t idx                = 0;
        JSONHandle element_handle = json_move_to_index(distrib_handle, 0);
        while (json_is_ok(element_handle) && idx < length) {
            struct int_weighted_entry* entry = &provider->data.weighted_list.entries[idx];
            entry->data = int_provider_from_json(root, scratch_arena, persistent_arena);
            json_easy_get_int(root, *entry, weight);
            idx++;
            element_handle = json_move_to_next_sibling(element_handle);
        }
        break;
    default:
        platform_abort();
        break;
    }

    IntOrProvider ret = {.is_provider = true, .data.provider = provider};

    return ret;
}

static void int_provider_to_nbt(NBT* nbt,
                                const IntOrProvider* integer,
                                string name,
                                Arena* scratch_arena,
                                Arena* persistent_arena) {

    if (!integer->is_provider) {
        nbt_put_simple(
            nbt, name, NBT_INT, (union NBTSimpleValue){.integer = integer->data.constant});
        return;
    }

    IntProvider* provider = integer->data.provider;

    nbt_put(nbt, name, NBT_COMPOUND);

    nbt_put_str(nbt, STR_LITERAL("type"), int_provider_type_names[provider->type]);

    switch (provider->type) {
    case INT_PROVIDER_CONSTANT:
        nbt_put_simple(nbt,
                       STR_LITERAL("value"),
                       NBT_INT,
                       (union NBTSimpleValue){.integer = provider->data.constant_value});
        break;
    case INT_PROVIDER_UNIFORM:
    case INT_PROVIDER_BIASED_TO_BOTTOM:
        nbt_put_simple(
            nbt,
            STR_LITERAL("min_inclusive"),
            NBT_INT,
            (union NBTSimpleValue){.integer = provider->data.uniform_or_biased.min_inclusive});
        nbt_put_simple(
            nbt,
            STR_LITERAL("max_inclusive"),
            NBT_INT,
            (union NBTSimpleValue){.integer = provider->data.uniform_or_biased.max_inclusive});
        break;
    case INT_PROVIDER_CLAMPED:
        nbt_put_simple(nbt,
                       STR_LITERAL("min_inclusive"),
                       NBT_INT,
                       (union NBTSimpleValue){.integer = provider->data.clamped.min_inclusive});
        nbt_put_simple(nbt,

                       STR_LITERAL("max_inclusive"),
                       NBT_INT,
                       (union NBTSimpleValue){.integer = provider->data.clamped.max_inclusive});
        int_provider_to_nbt(nbt,
                            &provider->data.clamped.source,
                            STR_LITERAL("source"),
                            scratch_arena,
                            persistent_arena);
        break;
    case INT_PROVIDER_CLAMPED_NORMAL:
        nbt_put_simple(
            nbt,
            STR_LITERAL("min_inclusive"),
            NBT_INT,
            (union NBTSimpleValue){.integer = provider->data.clamped_normal.min_inclusive});
        nbt_put_simple(
            nbt,
            STR_LITERAL("max_inclusive"),
            NBT_INT,
            (union NBTSimpleValue){.integer = provider->data.clamped_normal.max_inclusive});
        nbt_put_simple(nbt,
                       STR_LITERAL("mean"),
                       NBT_FLOAT,
                       (union NBTSimpleValue){.float_num = provider->data.clamped_normal.mean});
        nbt_put_simple(
            nbt,
            STR_LITERAL("deviation"),
            NBT_FLOAT,
            (union NBTSimpleValue){.float_num = provider->data.clamped_normal.deviation});
        break;
    case INT_PROVIDER_WEIGHTED_LIST:
        nbt_put(nbt, STR_LITERAL("distribution"), NBT_LIST);

        for (u64 i = 0; i < provider->data.weighted_list.entry_count; i++) {
            nbt_push(nbt, NBT_COMPOUND);
            nbt_put_simple(
                nbt,
                STR_LITERAL("weight"),
                NBT_INT,
                (union NBTSimpleValue){.integer = provider->data.weighted_list.entries[i].weight});
            int_provider_to_nbt(nbt,
                                &provider->data.weighted_list.entries[i].data,
                                STR_LITERAL("data"),
                                scratch_arena,
                                persistent_arena);
            nbt_move_to_parent(nbt);
        }
        nbt_move_to_parent(nbt);
        break;
    default:
        platform_abort();
        break;
    }
    nbt_move_to_parent(nbt);
}

DEFINE_FROM_JSON(DimensionType, dimension_type) {
    UNUSED(scratch_arena);
    DimensionType new_type;

    JSONHandle root_handle = json_get_root(json);

    JSONHandle fixed_handle = json_move_to_name(root_handle, STR_LITERAL("fixed_time"));
    if(json_is_ok(fixed_handle)) {
        new_type.fixed_time = json_get_int(fixed_handle);
    }

    json_easy_get_bool(root_handle, new_type, has_skylight);
    json_easy_get_bool(root_handle, new_type, has_ceiling);
    json_easy_get_bool(root_handle, new_type, ultrawarm);
    json_easy_get_bool(root_handle, new_type, natural);

    json_easy_get_float(root_handle, new_type, coordinate_scale);

    json_easy_get_bool(root_handle, new_type, bed_works);
    json_easy_get_bool(root_handle, new_type, respawn_anchor_works);
    json_easy_get_int(root_handle, new_type, min_y);
    json_easy_get_int(root_handle, new_type, height);
    json_easy_get_int(root_handle, new_type, logical_height);

    JSONHandle infiniburn_handle = json_move_to_name(root_handle, STR_LITERAL("infiniburn"));
    string* tmp = json_get_string(infiniburn_handle); // Allocated with `scratch`, in json data
    resid_parse(*tmp, persistent_arena, &new_type.infiniburn);

    JSONHandle effects_handle = json_move_to_name(root_handle, STR_LITERAL("effects"));
    tmp = json_get_string(effects_handle); // Allocated with `scratch`, in json data
    resid_parse(*tmp, persistent_arena, &new_type.effects);

    json_easy_get_float(root_handle, new_type, ambient_light)
    json_easy_get_bool(root_handle, new_type, piglin_safe);
    json_easy_get_bool(root_handle, new_type, has_raids);

    JSONHandle monster_spawn_light_level_handle = json_move_to_name(root_handle, STR_LITERAL("monster_spawn_light_level"));
    new_type.monster_spawn_light_level =
        int_provider_from_json(monster_spawn_light_level_handle, scratch_arena, persistent_arena);

    json_easy_get_int(root_handle, new_type, monster_spawn_block_light_limit);

    return new_type;
}

DEFINE_TO_NBT(DimensionType, dimension_type) {
    UNUSED(scratch_arena);
    *out_nbt = nbt_create(persistent_arena, 32);

    if (obj->fixed_time >= 0)
        nbt_easy_long(out_nbt, obj, fixed_time);
    nbt_easy_bool(out_nbt, obj, has_skylight);
    nbt_easy_bool(out_nbt, obj, has_ceiling);
    nbt_easy_bool(out_nbt, obj, ultrawarm);
    nbt_easy_bool(out_nbt, obj, natural);
    nbt_easy_double(out_nbt, obj, coordinate_scale);
    nbt_easy_bool(out_nbt, obj, bed_works);
    nbt_easy_bool(out_nbt, obj, respawn_anchor_works);
    nbt_easy_int(out_nbt, obj, min_y);
    nbt_easy_int(out_nbt, obj, height);
    nbt_easy_int(out_nbt, obj, logical_height);
    nbt_put_str(
        out_nbt, STR_LITERAL("infiniburn"), resid_to_string(&obj->infiniburn, scratch_arena));
    nbt_put_str(out_nbt, STR_LITERAL("effects"), resid_to_string(&obj->effects, scratch_arena));

    nbt_easy_float(out_nbt, obj, ambient_light);
    nbt_easy_bool(out_nbt, obj, piglin_safe);
    nbt_easy_bool(out_nbt, obj, has_raids);
    int_provider_to_nbt(out_nbt,
                        &obj->monster_spawn_light_level,
                        str_view("monster_spawn_light_level"),
                        scratch_arena,
                        persistent_arena);
    nbt_easy_int(out_nbt, obj, monster_spawn_block_light_limit);
}

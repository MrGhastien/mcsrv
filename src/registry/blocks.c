#include "containers/vector.h"
#include "data/json.h"
#include "definitions.h"
#include "logger.h"
#include "memory/allocators/arena.h"
#include "memory/allocators/pool.h"
#include "memory/mem_tags.h"
#include "registries.h"
#include "registry.h"
#include "registry/codec.h"
#include "resource/resource_id.h"
#include "utils/str_builder.h"
#include "utils/string.h"
#include "world/data/block.h"
#include <stdlib.h>

static Arena block_persistent_arena;
static PoolAllocator property_pool;

static const char* property_type_values[] = {
    [BLOCK_PROP_ENUM]    = "enum",
    [BLOCK_PROP_INTEGER] = "int",
    [BLOCK_PROP_BOOL]    = "bool",
};
static u64 property_type_value_count =
    sizeof(property_type_values) / sizeof(property_type_values[0]);

static bool validate_property_name(const string* name) {
    char c;
    for (u32 i = 0; i < name->length; i++) {
        c = name->base[i];
        if (c >= 'a' && c <= 'z')
            continue;
        if (c >= 'A' && c <= 'Z')
            continue;
        if (c >= '0' && c <= '9')
            continue;
        if (c == '_')
            continue;
        return false;
    }
    return true;
}
i64 register_bool_state_property(string name) {
    i64 index = -1;

    if (!validate_property_name(&name)) {
        log_errorf("Invalid state property name '%s'", cstr(&name));
        return -1;
    }

    StateProperty* property = pool_alloc(&property_pool, &index);
    *property               = (StateProperty){
        .type = BLOCK_PROP_BOOL,
        .name = name,
    };
    return index;
}
i64 register_integer_state_property(string name, i32 minimum, i32 maximum) {
    i64 index = -1;

    if (!validate_property_name(&name)) {
        log_errorf("Invalid state property name '%s'", cstr(&name));
        return -1;
    }

    StateProperty* property = pool_alloc(&property_pool, &index);
    *property               = (StateProperty){
        .type = BLOCK_PROP_INTEGER,
        .name = name,
        .info.integer =
            {
                           .min = minimum,
                           .max = maximum,
                           },
    };
    return index;
}
i64 register_enum_state_property(string name, string* values, u64 value_count) {
    i64 index = -1;

    if (!validate_property_name(&name)) {
        log_errorf("Invalid state property name '%s'", cstr(&name));
        return false;
    }

    StateProperty* property = pool_alloc(&property_pool, &index);
    *property               = (StateProperty){
        .name = name,
        .type = BLOCK_PROP_ENUM,
        .info.enumeration =
            {
                               .value_count = value_count,
                               .values      = values,
                               },
    };

    for (u32 i = 0; i < value_count; i++) {
        string* ptr = &property->info.enumeration.values[i];
        *ptr        = values[i];
        if (!validate_property_name(ptr)) {
            log_errorf("Possible value of enumeration state property has an invalid name '%s'",
                       cstr(ptr));
            return false;
        }
    }
    return index;
}

static void init_properties(void) {

    // PROPERTY_LEVEL = register_integer_state_property(str_view("level"), 0, 7);
}

#define REGISTER_BLOCK(blk) registry_register(block_key, blk.id, &blk)
#define REGISTER_BLOCK(blk) registry_register(block_key, blk.id, &blk)
#define CREATE_STATE_DEF(blk)                                                                      \
    create_state_definition(&blk, &properties, &arena, &blk.state_definition)
#define CREATE_SIMPLE_STATE_DEF(blk)                                                               \
    create_state_definition(&blk, NULL, &arena, &blk.state_definition)

#define SIMPLE_BLOCK(name) register_simple_block(name, &arena, &b_props)

static void register_simple_block(const char* name, Arena* arena, const BlockProperties* props) {
    Block blk = {
        .id         = resid_default_cstr(name),
        .properties = *props,
    };

    create_state_definition(&blk, NULL, arena, &blk.state_definition);
    registry_register(REGISTRY_BLOCK_KEY, blk.id, &blk);
}

static void register_state_properties(JSON* json) {
    JSONHandle root_handle       = json_get_root(json);
    JSONHandle properties_handle = json_move_to_name(root_handle, STR_LITERAL("state_properties"));
    if (!json_assert_type(properties_handle,
                          JSON_ARRAY,
                          STR_LITERAL("Invalid block state property registry data format"))) {
        return;
    }

    JSONHandle element_handle = json_move_to_index(properties_handle, 0);
    while (json_is_ok(element_handle)) {
        enum BlockStatePropertyType type = json_easy_get_enum(element_handle,
                                                              "type",
                                                              property_type_values,
                                                              property_type_value_count,
                                                              &block_persistent_arena);
        string name = json_easy_get_string(element_handle, "name", &block_persistent_arena);

        log_debugf("Registry: registring block state property %s.", cstr(&name));

        switch (type) {
        case BLOCK_PROP_ENUM: {
            JSONHandle values_handle = json_move_to_name(element_handle, STR_LITERAL("values"));
            if (!json_assert_type(values_handle,
                                  JSON_ARRAY,
                                  STR_LITERAL("Invalid enum property values format"))) {
                break;
            }

            i64 len = json_get_length(values_handle);

            string* values = arena_callocate(&block_persistent_arena,
                                             sizeof *values * len /* , ALLOC_TAG_WORLD */);

            i64 idx                            = 0;
            JSONHandle property_element_handle = json_move_to_index(values_handle, 0);
            while (json_is_ok(property_element_handle) && idx < len) {
                values[idx] = str_create_copy(*json_get_string(property_element_handle),
                                              &block_persistent_arena);
                idx++;
                property_element_handle = json_move_to_next_sibling(property_element_handle);
            }

            register_enum_state_property(name, values, len);
            break;
        }
        case BLOCK_PROP_INTEGER: {
            JSONHandle min_handle = json_move_to_name(element_handle, STR_LITERAL("min"));
            JSONHandle max_handle = json_move_to_name(element_handle, STR_LITERAL("max"));
            if (json_get_type(min_handle) != JSON_INT || json_get_type(max_handle) != JSON_INT) {
                log_errorf(
                    "Failed to register integer block state property %s: missing min or max.",
                    cstr(&name));
                break;
            }
            register_integer_state_property(
                name, json_get_int(min_handle), json_get_int(max_handle));
            break;
        }
        case BLOCK_PROP_BOOL:
            register_bool_state_property(name);
            break;
        default:
            log_error("Invalid block state property type");
            break;
        }

        element_handle = json_move_to_next_sibling(element_handle);
    }
}

static void register_blocks_internal(JSON* json) {

    JSONHandle root_handle   = json_get_root(json);
    JSONHandle blocks_handle = json_move_to_name(root_handle, STR_LITERAL("blocks"));

    if (!json_assert_type(blocks_handle, JSON_OBJECT, STR_LITERAL("Invalid block list format"))) {
        return;
    }

    JSONHandle element_handle = json_move_to_index(blocks_handle, 0);

    while (json_is_ok(element_handle)) {
        string* name = json_get_name(element_handle);

        Block blk = {0};

        if (!resid_parse(*name, &block_persistent_arena, &blk.id)) {
            log_fatalf("Invalid block name '%s'.", cstr(name));
            abort();
            return;
        }

        JSONHandle state_definition_handle =
            json_move_to_name(element_handle, STR_LITERAL("state_definition"));
        i64 len = json_get_length(state_definition_handle);

        if (len > 0) {
            Vector state_properties;
            vect_init(&state_properties, &block_persistent_arena, len, sizeof(StateProperty*));
            JSONHandle state_def_element_handle = json_move_to_index(state_definition_handle, 0);
            while (json_is_ok(state_def_element_handle)) {
                i64 idx             = json_get_int(state_def_element_handle);
                StateProperty* prop = pool_get(&property_pool, idx);
                vect_add(&state_properties, &prop);
                state_def_element_handle = json_move_to_next_sibling(state_def_element_handle);
            }
            create_state_definition(
                &blk, &state_properties, &block_persistent_arena, &blk.state_definition);
        } else {
            create_state_definition(&blk, NULL, &block_persistent_arena, &blk.state_definition);
        }

        registry_register(REGISTRY_BLOCK_KEY, blk.id, &blk);
        element_handle = json_move_to_next_sibling(element_handle);
    }
}

#ifdef DEBUG
static void print_property(void* obj, i64 idx, void* data) {
    UNUSED(data);
    Arena scratch         = block_persistent_arena;
    StringBuilder builder = strbuild_create(&scratch);
    StateProperty* prop   = obj;
    strbuild_appendf(&builder, "%lli: ", idx);
    switch (prop->type) {
    case BLOCK_PROP_BOOL:
        strbuild_appends(&builder, "boolean");
        break;
    case BLOCK_PROP_INTEGER:
        strbuild_appends(&builder, "integer");
        break;
    case BLOCK_PROP_ENUM:
        strbuild_appends(&builder, "enumeration");
        break;
    default:
        return;
    }

    strbuild_appends(&builder, " '");
    strbuild_append(&builder, prop->name);
    strbuild_appendc(&builder, '\'');

    switch (prop->type) {
    case BLOCK_PROP_ENUM:
        strbuild_appendc(&builder, ':');
        for (u32 i = 0; i < prop->info.enumeration.value_count; i++) {
            if (i > 0)
                strbuild_appendc(&builder, ',');
            string val = prop->info.enumeration.values[i];
            strbuild_appends(&builder, " '");
            strbuild_append(&builder, val);
            strbuild_appendc(&builder, '\'');
        }
        break;
    case BLOCK_PROP_INTEGER:
        strbuild_appendf(&builder, ": %i -> %i", prop->info.integer.min, prop->info.integer.max);
        break;
    default:
        break;
    }

    char buf[512];
    string str = strbuild_to_string_buffer(&builder, buf, 512);
    log_debug(cstr(&str));
}

static void print_state_properties(void) {
    pool_foreach(&property_pool, &print_property, NULL);
}
#endif

void register_blocks(void) {

    block_persistent_arena = arena_create((1 << 20) + (1 << 16), BLK_TAG_REGISTRY, INVALID_CHAIN);
    pool_init(&property_pool, 128, sizeof(StateProperty), BLK_TAG_REGISTRY, INVALID_CHAIN);

    init_properties();

    Vector property_buffer;
    vect_init(&property_buffer, &block_persistent_arena, 32, sizeof(StateProperty*));
    Arena scratch = arena_create(1 << 5, BLK_TAG_REGISTRY, INVALID_CHAIN);
    JSON json;
    enum JSONStatus status =
        json_from_file(str_view("./data/minecraft/block.json"), &scratch, &json);
    if (status != JSONE_OK) {
        log_fatal("Could not register blocks");
        return;
    }

    register_state_properties(&json);

#ifdef DEBUG
    print_state_properties();
#endif

    register_blocks_internal(&json);
    UNUSED(register_simple_block);

    arena_destroy(&scratch);
}

const StateProperty* get_state_property_by_name(const Block* block, string name) {
    const StateProperty** properties = block->state_definition.properties;
    i32 property_count               = block->state_definition.property_count;

    for (i32 i = 0; i < property_count; i++) {
        const StateProperty* prop = properties[i];
        if (str_compare(prop->name, name) == 0)
            return prop;
    }

    return NULL;
}

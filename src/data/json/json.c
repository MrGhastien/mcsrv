#include "data/json.h"
#include "containers/vector.h"
#include "json_internal.h"
#include "logger.h"
#include "platform/platform.h"
#include "utils/string.h"

#include <string.h>

#define ERROR_HANDLE(error)                                                                        \
    (JSONHandle) {                                                                                 \
        .token_index = error,                                                                      \
    }

#define OKAY_HANDLE(json_ptr, index)                                                               \
    (JSONHandle) {                                                                                 \
        .json = json_ptr, .token_index = index,                                                    \
    }

static const string type_names[] = {
    [JSON_INVALID] = {},
    [JSON_STRING]  = STR_STATIC("string"),
    [JSON_INT]     = STR_STATIC("integer"),
    [JSON_FLOAT]   = STR_STATIC("float"),
    [JSON_OBJECT]  = STR_STATIC("object"),
    [JSON_ARRAY]   = STR_STATIC("array"),
    [JSON_BOOL]    = STR_STATIC("boolean"),
    [JSON_NULL]    = STR_STATIC("null"),
};
static const u64 type_name_count = sizeof(type_names) / sizeof(type_names[0]);

void increment_parent_total_lengths(JSON* json, JSONToken* token) {
    i64 idx = token->parent_index;
    while (idx >= 0) {
        token = vect_ref(&json->tokens, idx);

        switch (token->type) {
        case JSON_OBJECT:
        case JSON_ARRAY:
            token->data.compound.total_node_length++;
            break;
        default:
            log_fatalf("[JSON] Token of type %i cannot be a parent of other tokens !", token->type);
            platform_abort();
            break;
        }
        idx = token->parent_index;
    }
}

static JSONToken* get_node(JSONHandle handle) {
    if (handle.token_index < 0)
        platform_abort();
    return vect_ref(&handle.json->tokens, handle.token_index);
}

static i32 get_total_length(const JSONToken* token) {
    if (!token)
        return 0;
    switch (token->type) {
    case JSON_OBJECT:
    case JSON_ARRAY:
        return token->data.compound.total_node_length + 1;
    default:
        return 1;
    }
}

static enum JSONStatus check_type(JSONHandle handle, enum JSONType expected) {
    JSONToken* parent = get_node(handle);
    if (!parent)
        return JSONE_MISSING_PARENT;

    if (parent->type != expected)
        return JSONE_INCOMPATIBLE_PARENT;
    return JSONE_OK;
}

JSON json_create(Arena* arena, u64 max_token_count) {
    JSON json;
    json.arena = arena;

    vect_init_dynamic(&json.tokens, arena, max_token_count, sizeof(JSONToken));
    // vect_init(&json.stack, arena, 512, sizeof(i64));

    return json;
}

JSONHandle json_set_root(JSON* json, enum JSONType type) {
    JSONToken new_root = {
        .type        = type,
    };
    JSONHandle no_parent = {
        .json = json,
        .token_index = JSONE_NO_ROOT,
    };
    i64 index = add_token(no_parent, &new_root);
    return index < 0 ? ERROR_HANDLE(index) : OKAY_HANDLE(json, index);
}

JSONHandle json_get_root(JSON* json) {
    if (vect_size(&json->tokens) == 0)
        return ERROR_HANDLE(JSONE_NOT_FOUND);

    return OKAY_HANDLE(json, 0);
}

static void update_indices(JSON* json, i64 new_index) {
    for (i64 i = new_index + 1; i < json->tokens.size; i++) {
        JSONToken* token = vect_ref(&json->tokens, i);
        if (token->parent_index < new_index)
            token->parent_index++;
        if (token->prev_sibling_index < new_index)
            token->prev_sibling_index++;
    }
}

i64 add_token(JSONHandle parent_handle, JSONToken* new_token) {
    JSON* json        = parent_handle.json;
    if (!json_is_ok(parent_handle)) {
        new_token->local_index        = 0;
        new_token->prev_sibling_index = -1;
        new_token->parent_index       = -1;

        if (json->tokens.size > 0)
            return JSONE_ROOT_ALREADY_PRESENT;

        vect_add(&json->tokens, new_token);
        return 0;
    }

    JSONToken* parent = get_node(parent_handle);

    new_token->local_index        = json_get_length(parent_handle);
    new_token->prev_sibling_index = parent->data.compound.last_child;
    new_token->parent_index       = parent_handle.token_index;
    parent->data.compound.size++;
    increment_parent_total_lengths(json, new_token);
    i64 len       = get_total_length(parent) - 1; // Do not count the parent token itself
    i64 new_index = parent_handle.token_index + len;
    vect_insert(&json->tokens, new_token, new_index);
    update_indices(json, new_index);
    return new_index;
}

JSONHandle json_push_simple(JSONHandle handle, enum JSONType type, union JSONSimpleValue value) {
    if (type != JSON_BOOL && type != JSON_INT && type != JSON_FLOAT)
        return ERROR_HANDLE(JSONE_INCOMPATIBLE_TYPE);
    enum JSONStatus status = check_type(handle, JSON_ARRAY);
    if (status != JSONE_OK)
        return ERROR_HANDLE(status);
    JSONToken new_token = {
        .type        = type,
        .data.simple = value,
    };
    i64 index = add_token(handle, &new_token);

    return OKAY_HANDLE(handle.json, index);
}

JSONHandle json_push_str(JSONHandle handle, const string str) {
    enum JSONStatus status = check_type(handle, JSON_ARRAY);
    if (status != JSONE_OK)
        return ERROR_HANDLE(status);
    JSONToken new_token = {
        .type     = JSON_STRING,
        .data.str = str_create_copy(str, handle.json->arena),
    };
    return OKAY_HANDLE(handle.json, add_token(handle, &new_token));
}
JSONHandle json_push(JSONHandle handle, enum JSONType type) {
    enum JSONStatus status = check_type(handle, JSON_ARRAY);
    if (status != JSONE_OK)
        return ERROR_HANDLE(status);
    JSONToken new_token = {
        .type = type,
    };
    return OKAY_HANDLE(handle.json, add_token(handle, &new_token));
}

JSONHandle json_put_simple(JSONHandle handle,
                           const string name,
                           enum JSONType type,
                           union JSONSimpleValue value) {
    enum JSONStatus status = check_type(handle, JSON_OBJECT);
    if (status != JSONE_OK)
        return ERROR_HANDLE(status);
    JSONToken new_token = {
        .type        = type,
        .data.simple = value,
        .name        = str_create_copy(name, handle.json->arena),
    };
    return OKAY_HANDLE(handle.json, add_token(handle, &new_token));
}
JSONHandle json_put_str(JSONHandle handle, const string name, const string str) {
    enum JSONStatus status = check_type(handle, JSON_OBJECT);
    if (status != JSONE_OK)
        return ERROR_HANDLE(status);
    JSONToken new_token = {
        .type     = JSON_STRING,
        .data.str = str_create_copy(str, handle.json->arena),
        .name     = str_create_copy(name, handle.json->arena),
    };
    return OKAY_HANDLE(handle.json, add_token(handle, &new_token));
}
JSONHandle json_put(JSONHandle handle, const string name, enum JSONType type) {
    enum JSONStatus status = check_type(handle, JSON_OBJECT);
    if (status != JSONE_OK)
        return ERROR_HANDLE(status);
    JSONToken new_token = {
        .type = type,
        .name = str_create_copy(name, handle.json->arena),
    };
    return OKAY_HANDLE(handle.json, add_token(handle, &new_token));
}

enum JSONStatus json_set_bool(JSONHandle handle, bool value) {
    JSONToken* token = get_node(handle);
    if (token->type != JSON_BOOL)
        return JSONE_INCOMPATIBLE_TYPE;

    token->data.simple.boolean = value;
    return JSONE_OK;
}

enum JSONStatus json_set_int(JSONHandle handle, i64 value) {
    JSONToken* token = get_node(handle);
    if (token->type != JSON_INT)
        return JSONE_INCOMPATIBLE_TYPE;

    token->data.simple.number = value;
    return JSONE_OK;
}

enum JSONStatus json_set_float(JSONHandle handle, f64 value) {
    JSONToken* token = get_node(handle);
    if (token->type != JSON_FLOAT)
        return JSONE_INCOMPATIBLE_TYPE;

    token->data.simple.fnumber = value;
    return JSONE_OK;
}

enum JSONStatus json_write_file(const JSON* json, const string path);
enum JSONStatus json_write(const JSON* json, IOMux multiplexer);

enum JSONStatus json_to_string(const JSON* json, Arena* arena, string* out_str);

/* === Parsing part === */

enum JSONStatus json_parse(IOMux multiplexer, Arena* arena, JSON* out_json);

/*
JSONHandle json_move(JSONHandle handle, string path) {
    if (path.length == 0)
        return OKAY_HANDLE(handle.json, JSONE_OK);
    string view;
    i64 idx = 0;

    enum JSONStatus status = JSONE_OK;

    if (path.base[0] == '/') {
        vect_clear(&handle.json->stack);
        vect_add_imm(&handle.json->stack, (i64) 0);
    }

    while ((idx = str_find_char(path, '/')) >= 0) {
        if (idx == 0) {
            path.base++;
            path.length--;
            continue;
        }

        view = str_substring(path, 0, idx);
        if (str_compare_cstr(view, "..") == 0)
            status = json_move_to_parent(handle.json);
        else if (str_compare_cstr(view, ".") != 0) {
            status = json_move_to_name(json, view);
        }
        if (status != JSONE_OK)
            return status;

        if ((u64) idx >= path.length - 1)
            path = STR_EMPTY;
        else {
            path.base += idx + 1;
            path.length -= idx + 1;
        }
    }
    if (path.length > 0)
        return json_move_to_name(json, path);

    return JSONE_OK;
}
*/

JSONHandle json_move_to_name(JSONHandle handle, const string name) {
    enum JSONStatus status = check_type(handle, JSON_OBJECT);
    if (status != JSONE_OK)
        return ERROR_HANDLE(status);
    JSONToken* token = get_node(handle);

    i64 idx = handle.token_index + 1;
    for (i32 i = 0; i < token->data.compound.size; i++) {
        JSONToken* child_token = vect_ref(&handle.json->tokens, idx);
        if (str_compare(child_token->name, name) == 0) {
            return OKAY_HANDLE(handle.json, idx);
        }

        idx += get_total_length(child_token);
    }

    //log_errorf("[JSON] Could not find a JSON token with name '%s'.", name.base);
    return ERROR_HANDLE(JSONE_NOT_FOUND);
}

JSONHandle json_move_to_index(JSONHandle handle, i32 index) {
    JSONToken* token = get_node(handle);
    if (token == NULL)
        return ERROR_HANDLE(JSONE_MISSING_PARENT);
    if (token->type != JSON_OBJECT && token->type != JSON_ARRAY)
        return ERROR_HANDLE(JSONE_INCOMPATIBLE_TYPE);

    if (index < 0 || index >= token->data.compound.size) {
        log_errorf("[JSON] Index %i is out of the compound element bounds.", index);
        return ERROR_HANDLE(JSONE_NOT_FOUND);
    }

    i64 idx = handle.token_index + 1;
    for (i32 i = 0; i < index; i++) {
        JSONToken* child_token = vect_ref(&handle.json->tokens, idx);
        idx += get_total_length(child_token);
    }
    return OKAY_HANDLE(handle.json, idx);
}
JSONHandle json_move_to_parent(JSONHandle handle) {
    JSONToken* token = get_node(handle);
    if (!token || token->parent_index < 0)
        return ERROR_HANDLE(JSONE_NOT_FOUND);

    return OKAY_HANDLE(handle.json, token->parent_index);
}

JSONHandle json_move_to_next_sibling(JSONHandle handle) {
    JSONToken* token = get_node(handle);
    if (!token)
        return ERROR_HANDLE(JSONE_NOT_FOUND);

    JSONHandle parent = json_move_to_parent(handle);
    if (parent.token_index < 0)
        return ERROR_HANDLE(JSONE_MISSING_PARENT);

    if (token->local_index + 1 == json_get_length(parent))
        return ERROR_HANDLE(JSONE_NOT_FOUND);

    return OKAY_HANDLE(handle.json, handle.token_index + get_total_length(token));
}

JSONHandle json_move_to_prev_sibling(JSONHandle handle) {
    JSONToken* token = get_node(handle);
    if (!token || token->prev_sibling_index < 0 || token->local_index == 0)
        return ERROR_HANDLE(JSONE_NOT_FOUND);

    return OKAY_HANDLE(handle.json, token->prev_sibling_index);
}

i8 json_get_bool(JSONHandle handle) {
    JSONToken* token = get_node(handle);
    if (token->type != JSON_BOOL) {
        log_fatalf("[JSON] Cannot get boolean value of JSON token of type %i", token->type);
        platform_abort();
    }

    return token->data.simple.boolean;
}
i64 json_get_int(JSONHandle handle) {
    JSONToken* token = get_node(handle);
    if (token->type != JSON_INT) {
        log_fatalf("[JSON] Cannot get integer value of JSON token of type %i", token->type);
        platform_abort();
    }

    return token->data.simple.number;
}
f64 json_get_float(JSONHandle handle) {
    JSONToken* token = get_node(handle);
    if (token->type != JSON_FLOAT) {
        log_fatalf("[JSON] Cannot get float value of JSON token of type %i", token->type);
        platform_abort();
    }

    return token->data.simple.fnumber;
}

i64 json_get_length(JSONHandle handle) {
    JSONToken* token = get_node(handle);
    if (token->type != JSON_OBJECT && token->type != JSON_ARRAY) {
        log_fatalf("[JSON] Cannot get length of JSON token of type %i", token->type);
        platform_abort();
    }

    return token->data.compound.size;
}

string* json_get_name(JSONHandle handle) {
    JSONToken* token = get_node(handle);
    if (!token)
        return NULL;
    JSONToken* parent_token = get_node(json_move_to_parent(handle));
    if (!parent_token || parent_token->type != JSON_OBJECT)
        return NULL;
    return &token->name;
}
string* json_get_string(JSONHandle handle) {
    JSONToken* token = get_node(handle);
    if (token->type != JSON_STRING) {
        log_fatalf("[JSON] Cannot get string value of tag of type %i", token->type);
        platform_abort();
    }
    return &token->data.str;
}

enum JSONType json_get_type(JSONHandle handle) {
    JSONToken* token = get_node(handle);
    if (!token)
        return JSON_INVALID;

    return token->type;
}

string json_type_to_string(enum JSONType type) {
    if (type < 0 || type > type_name_count)
        return (string){};
    return type_names[type];
}

bool json_assert_type(JSONHandle handle, enum JSONType expected_type, string error_message) {
    enum JSONType type = json_get_type(handle);
    if (type != expected_type) {
        log_errorf("%s: Expected %s, got %s.",
                   cstr(&error_message),
                   json_type_to_string(expected_type).base,
                   json_type_to_string(type).base);
        return false;
    }
    return true;
}

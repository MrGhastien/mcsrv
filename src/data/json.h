#ifndef JSON_H
#define JSON_H

#include "containers/vector.h"
#include "definitions.h"
#include "utils/iomux.h"
#include "utils/string.h"

enum JSONType {
    JSON_INVALID,
    JSON_STRING,
    JSON_INT,
    JSON_FLOAT,
    JSON_OBJECT,
    JSON_ARRAY,
    JSON_BOOL,
    JSON_NULL,
    _JSON_COUNT
};

union JSONSimpleValue {
    bool boolean;
    i64 number;
    f64 fnumber;
};

typedef struct json {
    Arena* arena;
    Vector tokens;
    //Vector stack;
} JSON;

typedef struct {
    JSON* json;
    i64 token_index;
} JSONHandle;

enum JSONStatus {
    JSONE_OK = 0,
    JSONE_INVALID_TYPE = -1,
    JSONE_INCOMPATIBLE_TYPE = -2,
    JSONE_INVALID_PARENT = -3,
    JSONE_INCOMPATIBLE_PARENT = -4,
    JSONE_MISSING_PARENT = -5,
    JSONE_MAX_NESTING = -6,
    JSONE_NOT_FOUND = -7,

    JSONE_NO_ROOT = -8,

    // Related to parsing
    JSONE_IO = -9,
    JSONE_UNKNOWN_TOKEN = -10,
    JSONE_UNEXPECTED_TOKEN = -11,
    JSONE_MISSING_TOKEN = -12,
    JSONE_ROOT_ALREADY_PRESENT = -13,
};

#define json_is_ok(handle) ((handle).token_index >= 0)
#define json_status(handle) (json_is_ok(handle) ? JSONE_OK : (handle).token_index)

/**
 * Creates a new JSON tree.
 *
 * @param[in] arena The arena used to allocate memory for the JSON tree.
 * @param[in] max_token_count Maximum amount of tokens (nodes) in this JSON tree.
 * @return The newly initialized JSON tree.
 */
JSON json_create(Arena* arena, u64 max_token_count);

/**
 * Sets the root token of a JSON tree.
 *
 * @param[in,out] json The JSON tree for which to set the root token.
 * @param[in] type The type of token to set as the root.
 * @return The status of the operation.
 */
JSONHandle json_set_root(JSON* json, enum JSONType type);

JSONHandle json_get_root(JSON* json);

/**
 * Adds a simple value token to the current JSON list, and selects it.
 *
 * If the current token is not a list, this function does nothing.
 *
 * @param[in] json The JSON tree containing the list to push into.
 * @param[in] type The type of token to push.
 * @param[in] value A union containing the value to put. Ignored if @ref type is not @ref JSON_INT,
 * @ref JSON_FLOAT or @ref JSON_BOOL.
 */
JSONHandle json_push_simple(JSONHandle handle, enum JSONType type, union JSONSimpleValue value);
/**
 * Adds a string token to the current JSON list, and selects it.
 *
 * If the current token is not a list this function does nothing.
 *
 * @param[in] json The JSON tree containing the list to push into.
 * @param[in] str The string to push.
 */
JSONHandle json_push_str(JSONHandle handle, const string str);
/**
 * Adds a token to the current JSON list, and selects it.
 *
 * The newly pushed token is initialized to zero. It can be set using the `json_set_*` family of
 * functions. If the current token is not a list this function does nothing.
 *
 * @param[in] json The JSON tree containing the list to push into.
 * @param[in] type The type of token to push.
 */
JSONHandle json_push(JSONHandle handle, enum JSONType type);

/**
 * Adds a simple value token to the current JSON object, and selects it.
 *
 * If the current token is not an object this function does nothing.
 *
 * @param[in] json The JSON tree containing the object to put into.
 * @param[in] name The name of the token to put into the current object.
 * @param[in] type The type of the token.
 * @param[in] value A union containing the value to put. Ignored if @ref type is not @ref JSON_INT,
 * @ref JSON_FLOAT or @ref JSON_BOOL.
 */
JSONHandle
json_put_simple(JSONHandle handle, const string name, enum JSONType type, union JSONSimpleValue value);
/**
 * Adds a string token to the current JSON object, and selects it.
 *
 * If the current token is not an object this function does nothing.
 *
 * @param[in] json The JSON tree containing the object to put into.
 * @param[in] name The name of the token to put into the current object.
 * @param[in] str The string value of the token.
 */
JSONHandle json_put_str(JSONHandle handle, const string name, const string str);
/**
 * Adds a token to the current JSON object, and selects it.
 *
 * If the current token is not an object this function does nothing.
 *
 * @param[in] json The JSON tree containing the object to put into.
 * @param[in] name The name of the token to put into the current object.
 * @param[in] type The type of the token.
 */
JSONHandle json_put(JSONHandle handle, const string name, enum JSONType type);

/**
 * Sets the value of the current boolean token.
 *
 * @param[in] json The JSON tree containing the token to set.
 * @param[in] value The value to set the token to.
 */
enum JSONStatus json_set_bool(JSONHandle handle, bool value);

/**
 * Sets the value of the current integer token.
 *
 * @param[in] json The JSON tree containing the token to set.
 * @param[in] value The value to set the token to.
 */
enum JSONStatus json_set_int(JSONHandle handle, i64 value);

/**
 * Sets the value of the current floating-point number token.
 *
 * @param[in] json The JSON tree containing the token to set.
 * @param[in] value The value to set the token to.
 */
enum JSONStatus json_set_float(JSONHandle handle, f64 value);

/**
 * Writes a JSON tree to a file.
 *
 * @param[in] json The JSON tree to save.
 * @param[in] path The path of the output file.
 */
enum JSONStatus json_write_file(const JSON* json, const string path);
/**
 * Writes a JSON tree to an output stream.
 *
 * @param[in] json The JSON tree to save.
 * @param[in] multiplexer An IO multiplexer used to write to the output stream.
 * @param[in] network @ref true if the JSON shall be serialized to be sent through the network, @ref
 * false otherwise.
 */
enum JSONStatus json_write(const JSON* json, IOMux multiplexer);

enum JSONStatus json_to_string(const JSON* json, Arena* arena, string* out_str);

/* === Parsing part === */

/**
 * Reads and creates a JSON tree from an input stream.
 *
 * This function initializes and populates a new JSON tree by reading the given input stream.
 * The file can be compressed using gzip.
 *
 * @param[in] multiplexer An IO multiplexer used to read from the input stream.
 * @param[in] arena The arena used to allocate memory for the tree.
 * @param[out] out_json A pointer to an uninitialized JSON tree.
 * @return @ref true if the parsing completed successfully, @ref false if an error occurred.
 */
enum JSONStatus json_parse(IOMux multiplexer, Arena* arena, JSON* out_json);

/**
 * Reads and creates a JSON tree from file.
 *
 * This is a convenience function that creates and closes an file-backed IO multiplexer
 * automatically.
 *
 * @param[in] path The path of the file to parse.
 * @param[in] arena The arena used to allocate memory for the tree.
 * @param[out] out_json A pointer to an uninitialized JSON tree.
 * @return @ref true if the parsing completed successfully, @ref false if an error occurred.
 * @see json_parse()
 */
enum JSONStatus json_from_file(string path, Arena* arena, JSON* out_json);

JSONHandle json_move(JSONHandle handle, string path);
JSONHandle json_move_cstr(JSONHandle handle, const char* path);

/**
 * Moves the current token pointer to the child token with the given name.
 *
 * If the current token is not a `JSON_OBJECT` token, this function does nothing.
 *
 * @param[in] json The JSON tree.
 * @param[in] name The name of the child token to find.
 */
JSONHandle json_move_to_name(JSONHandle handle, const string name);

/**
 * Moves the current token pointer to the child token at the given index.
 *
 * If the current token is not a `JSON_LIST` token, this function does nothing.
 *
 * @param[in] json The JSON tree.
 * @param[in] index The index of the child token to find.
 */
JSONHandle json_move_to_index(JSONHandle handle, i32 index);
/**
 * Moves the current token pointer to the parent of the current token.
 *
 * If the current token is the root token, this function does nothing.
 *
 * @param[in] json The JSON tree.
 */
JSONHandle json_move_to_parent(JSONHandle handle);
/**
 * Moves the current token pointer to the next sibling of the current token.
 *
 * If the current token has no sibling or is the last child of a list or object token,
 * this function does nothing.
 *
 * @param[in] json The JSON tree.
 */
JSONHandle json_move_to_next_sibling(JSONHandle handle);
/**
 * Moves the current token pointer to the previous sibling of the current token.
 *
 * If the current token has no sibling or is the last child of a list or object token,
 * this function does nothing.
 *
 * @param[in] json The JSON tree.
 */
JSONHandle json_move_to_prev_sibling(JSONHandle handle);

/**
 * Retrieves the boolean value of the current token.
 *
 * If the current token is not a `JSON_BOOL` token, this function aborts the server.
 *
 * @param[in] json The JSON tree.
 * @return The byte value.
 */
i8 json_get_bool(JSONHandle handle);
/**
 * Retrieves the integer value of the current token.
 *
 * If the current token is not a `JSON_INT` token, this function aborts the server.
 *
 * @param[in] json The JSON tree.
 * @return The integer value.
 */
i64 json_get_int(JSONHandle handle);
/**
 * Retrieves the floating-point value of the current token.
 *
 * If the current token is not a `JSON_FLOAT` token, this function aborts the server.
 *
 * @param[in] json The JSON tree.
 * @return The floating-point value.
 */
f64 json_get_float(JSONHandle handle);

/**
 * Retrieves the length of the current object or list token.
 *
 * If the current token is not a `JSON_OBJECT` of `JSON_ARRAY` token, this function aborts the
 * server.
 *
 * @param[in] json The JSON tree.
 * @return The length of the array.
 */
i64 json_get_length(JSONHandle handle);
/**
 * Retrieves the name of the current token.
 *
 * If the parent of the current token is a list or array token, this functions return `NULL`.
 *
 * @param[in] json The JSON tree.
 * @return A pointer to the name of the token, or NULL if the token cannot have a name. The returned
 * string can be modified.
 */
string* json_get_name(JSONHandle handle);
/**
 * Retrieves the string value of the current token.
 *
 * If the current token is not a `JSON_STRING` token, this function aborts the server.
 *
 * @param[in] json The JSON tree.
 * @return A pointer to the underlying string value. The string can be modified.
 */
string* json_get_string(JSONHandle handle);

/**
 * Gets the type of the currently selected JSON token.
 *
 * @param[in] json The JSON tree.
 * @return The type.
 */
enum JSONType json_get_type(JSONHandle handle);

string json_type_to_string(enum JSONType type);

bool json_assert_type(JSONHandle handle, enum JSONType expected_type, string error_message);

#endif /* ! JSON_H */

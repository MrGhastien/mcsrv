#include "handlers.h"
#include "compression.h"
#include "connection.h"
#include "containers/bytebuffer.h"
#include "memory/allocators/arena.h"
#include "packet.h"
#include "packet_codec.h"
#include "registry/codec.h"
#include "registry_data.h"
#include "resource/resource_id.h"
#include "security.h"
#include "utils.h"

#include "containers/vector.h"
#include "data/json.h"
#include "logger.h"
#include "memory/mem_tags.h"
#include "platform/platform.h"
#include "platform/time.h"
#include "utils/hash.h"
#include "utils/string.h"

#include <string.h>
#include <zlib.h>

DEF_PKT_HANDLER(dummy) {
    UNUSED(pkt);
    UNUSED(conn);
    return true;
}

DEF_PKT_HANDLER(handshake) {
    PacketHandshake* shake = pkt->payload;
    log_tracef("  - Protocol version: %i", shake->protocol_version);
    log_tracef("  - Server address: '%s'", shake->srv_addr.base);
    log_tracef("  - Port: %u", shake->srv_port);
    log_tracef("  - Next state: %i", shake->next_state);
    switch (shake->next_state) {
    case STATE_STATUS:
        log_debug("Switching connection state to STATUS.");
        conn->state = STATE_STATUS;
        break;
    case STATE_LOGIN:
        log_debug("Switching connection state to LOGIN.");
        conn->state = STATE_LOGIN;
        break;
    default:
        log_errorf("Invalid state of connection %i", shake->next_state);
        return false;
    }
    return true;
}

DEF_PKT_HANDLER(status) {
    UNUSED(pkt);
    PacketStatusResponse response;

    Arena arena = conn->scratch_arena;
    JSON json   = json_create(&arena, 1024);

    JSONHandle root    = json_set_root(&json, JSON_OBJECT);
    JSONHandle version = json_put(root, STR_LITERAL("version"), JSON_OBJECT);

    json_put_str(version, STR_LITERAL("name"), STR_LITERAL("1.21"));
    json_put_simple(
        version, STR_LITERAL("protocol"), JSON_INT, (union JSONSimpleValue){.number = 767});

    JSONHandle players = json_put(root, STR_LITERAL("players"), JSON_OBJECT);

    json_put_simple(players, STR_LITERAL("max"), JSON_INT, (union JSONSimpleValue){.number = 69});
    json_put_simple(players, STR_LITERAL("online"), JSON_INT, (union JSONSimpleValue){.number = 0});

    json_put_simple(root,
                    STR_LITERAL("enforcesSecureChat"),
                    JSON_BOOL,
                    (union JSONSimpleValue){.boolean = false});
    json_put_simple(
        root, STR_LITERAL("previewsChat"), JSON_BOOL, (union JSONSimpleValue){.boolean = false});

    JSONHandle description =    json_put(root, STR_LITERAL("description"), JSON_OBJECT);
    json_put_str(description, STR_LITERAL("text"), STR_LITERAL("Hello gamerz!"));

    enum JSONStatus json_status = json_to_string(&json, &arena, &response.data);
    if (json_status != JSONE_OK) {
        log_errorf("JSON Error: %i", json_status);
        return false;
    }

    log_tracef("Status response: %s", response.data.base);
    create_send_packet(PKT_STATUS, &response, conn);
    return true;
}
DEF_PKT_HANDLER(ping) {
    PacketPing* ping = pkt->payload;
    PacketPing pong  = {.num = ping->num};
    create_send_packet(PKT_STATUS_PING, &pong, conn);
    return true;
}

DEF_PKT_HANDLER(login_start) {
    PacketLoginStart* payload = pkt->payload;

    conn->player_name = str_create_copy(payload->player_name, &conn->persistent_arena);

    log_infof("Player '%s' is attempting to connect.", payload->player_name.base);
    log_infof("Has UUID: %016x-%016x.", payload->uuid[0], payload->uuid[1]);

    PacketCryptRequest req = {
        .server_id         = str_view(""),
        .pkey_length       = conn->global_enc_ctx->encoded_key_size,
        .pkey              = conn->global_enc_ctx->encoded_key,
        .verify_tok_length = 4,
        .verify_tok        = arena_allocate(&conn->scratch_arena, 4 /* , ALLOC_TAG_UNKNOWN */),
        .authenticate      = true,
    };
    memset(req.verify_tok, 78, req.verify_tok_length);
    conn->verify_token =
        arena_allocate(&conn->persistent_arena, req.verify_tok_length /* , ALLOC_TAG_UNKNOWN */);
    memcpy(conn->verify_token, req.verify_tok, req.verify_tok_length);
    conn->verify_token_size = req.verify_tok_length;

    create_send_packet(PKT_LOGIN_CRYPT_REQUEST, &req, conn);

    return true;
}
static bool enable_compression(Connection* conn) {

    PacketSetCompress payload = {
        .threshold = COMPRESS_THRESHOLD,
    };

    create_send_packet(PKT_LOGIN_COMPRESS, &payload, conn);

    if (!compression_init(&conn->cmprss_ctx, &conn->persistent_arena))
        return false;

    conn->compression = true;
    log_infof("Protocol compression successfully initialized for connection %i.",
              conn->peer_socket);
    return true;
}
static bool send_login_success(Connection* conn, JSON* json) {
#ifdef DEBUG

    string str;
    json_to_string(json, &conn->scratch_arena, &str);

    log_trace("Login success response: ");
    log_trace(str.base);

#endif

    JSONHandle json_root = json_get_root(json);
    JSONHandle name_handle = json_move_to_name(json_root, STR_LITERAL("name"));
    if(!json_is_ok(name_handle))
        return false;
    string* name = json_get_string(name_handle);

    PacketLoginSuccess login_success = {
        .username      = str_create_copy(*name, &conn->scratch_arena),
        .strict_errors = true,
    };
    JSONHandle id_handle = json_move_to_name(json_root, STR_LITERAL("id"));
    string* uuid = json_get_string(id_handle);
    if (!parse_uuid(uuid, login_success.uuid))
        return false;

    JSONHandle properties_handle = json_move_to_name(json_root, STR_LITERAL("properties"));
    i64 property_count = json_get_length(properties_handle);
    if (property_count == -1)
        return false;

    vect_init(
        &login_success.properties, &conn->scratch_arena, property_count, sizeof(PlayerProperty));

    for (i64 i = 0; i < property_count; i++) {
        PlayerProperty* property = vect_reserve(&login_success.properties);
        JSONHandle property_handle = json_move_to_index(properties_handle, i);

        property->name = json_easy_get_string(property_handle, "name", &conn->scratch_arena);
        property->value = json_easy_get_string(property_handle, "value", &conn->scratch_arena);
        string signature = json_easy_get_string(property_handle, "signature", &conn->scratch_arena);

        property->signature = signature;
        property->is_signed = signature.base != NULL;
    }

    create_send_packet(PKT_LOGIN_SUCCESS, &login_success, conn);

    return true;
}
DEF_PKT_HANDLER(crypt_response) {
    PacketCryptResponse* payload = pkt->payload;

    u64 ss_size;
    u8* decrypted_ss = encryption_decrypt(conn->global_enc_ctx,
                                          &conn->scratch_arena,
                                          &ss_size,
                                          payload->shared_secret,
                                          payload->shared_secret_length);

    u64 verif_size;
    u8* verif_tok = encryption_decrypt(conn->global_enc_ctx,
                                       &conn->scratch_arena,
                                       &verif_size,
                                       payload->verify_token,
                                       payload->verify_token_length);

    if (!decrypted_ss || !verif_tok)
        return false;

    if (verif_size != conn->verify_token_size) {
        log_error("Failed encryption: the received verify token has a different length.");
        return false;
    }

    if (memcmp(verif_tok, conn->verify_token, conn->verify_token_size) != 0) {
        log_error("Failed encryption: the received & stored verify tokens differ.");
        log_trace("RE - ST");
        for (u32 i = 0; i < conn->verify_token_size; i++) {
            log_debugf("%hhx - %hhx", verif_tok[i], conn->verify_token[i]);
        }
        return false;
    }

    arena_free_ptr(&conn->persistent_arena, conn->verify_token);
    if (!encryption_init_peer(&conn->peer_enc_ctx, &conn->persistent_arena, decrypted_ss))
        return false;

    conn->encryption = true;

    log_infof("Protocol encryption successfully initialized for connection %i.", conn->peer_socket);

    JSON json;
    bool res = encryption_authenticate_player(conn, &json);
    if (!res) {
        log_error("Failed to authenticate player against Mojang's servers!");
        return false;
    }

    res = enable_compression(conn);
    if (!res)
        return false;

    res = send_login_success(conn, &json);

    return res;
}
DEF_PKT_HANDLER(login_ack) {
    UNUSED(pkt);

    log_infof("Player %s has successfully logged-in!", cstr(&conn->player_name));
    log_debug("Switching connection state to CONFIG.");

    conn->state = STATE_CONFIG;

    PacketCustom server_brand_payload = {
        .channel = resid_default_cstr("brand"),
        .data    = bytebuf_create_fixed(32767, &conn->scratch_arena),
    };
    string srv_brand = str_view("mcsrv");
    bytebuf_write_varint(&server_brand_payload.data, srv_brand.length);
    bytebuf_write(&server_brand_payload.data, srv_brand.base, srv_brand.length);
    create_send_packet(PKT_CFG_CUSTOM_CLIENT, &server_brand_payload, conn);

    PacketSetFeatureFlags feature_flags_payload = {0};
    vect_init(&feature_flags_payload.features, &conn->scratch_arena, 1, sizeof(ResourceID));
    ResourceID* feature = vect_reserve(&feature_flags_payload.features);
    *feature            = resid_default_cstr("core");
    create_send_packet(PKT_CFG_SET_FEATURE_FLAGS, &feature_flags_payload, conn);

    PacketKnownDatapacks known_datapacks = {0};
    vect_init(&known_datapacks.known_packs, &conn->scratch_arena, 1, sizeof(KnownDatapack));
    KnownDatapack* pack = vect_reserve(&known_datapacks.known_packs);
    *pack               = (KnownDatapack){
        .namespace = str_view("minecraft"),
        .id        = str_view("core"),
        .version   = str_view("1.21"),
    };

    create_send_packet(PKT_CFG_KNOWN_DATAPACKS_CLIENT, &known_datapacks, conn);

    return true;
}

/* === CONFIGURATION === */

DEF_PKT_HANDLER(cfg_custom) {
    PacketCustom* payload = pkt->payload;

    if (resid_is_cstr(&payload->channel, "minecraft:brand")) {
        bytebuf_read_mcstring(&payload->data, &conn->persistent_arena, &conn->peer_brand);
        log_debugf("Peer brand: %s", cstr(&conn->peer_brand));
    } else
        log_warnf("Received unknown custom message of channel %s:%s, ignoring.",
                  cstr(&payload->channel.namespace),
                  cstr(&payload->channel.path));

    return true;
}

DEF_PKT_HANDLER(cfg_client_info) {
    UNUSED(conn);
    PacketClientInfo* payload = pkt->payload;

    UNUSED(payload);
    log_warn("Client settings are ignored for now TODO");

    return true;
}

DEF_PKT_HANDLER(cfg_known_datapacks) {
    UNUSED(conn);
    PacketKnownDatapacks* payload = pkt->payload;
    UNUSED(payload);

#ifdef DEBUG
    log_debug("Datapacks to omit:");
    for (u64 i = 0; i < vect_size(&payload->known_packs); i++) {
        KnownDatapack* pack = vect_ref(&payload->known_packs, i);
        log_debugf("- " RESID_FORMAT " version %s",
                   cstr(&pack->namespace),
                   cstr(&pack->id),
                   cstr(&pack->version));
    }
    if (vect_size(&payload->known_packs) == 0)
        log_debug("None.");
#endif

    send_all_registry_data(conn);

    // TODO: Work with registry data
    create_send_packet(PKT_CFG_FINISH, NULL, conn);

    return true;
}

DEF_PKT_HANDLER(cfg_finish_config_ack) {
    UNUSED(pkt);

    log_infof("Configuration for player %s is finished.", cstr(&conn->player_name));
    // LETS GO GAMING!!!
    log_debug("Switching connection state to PLAY.");
    conn->state = STATE_PLAY;

    PacketLoginPlay play = {
        .player_entity_id      = conn->player_entity_id,
        .hardcore              = false,
        .max_players           = 69, // TODO
        .view_distance         = 12,
        .simulation_distance   = 15,
        .reduced_debug_info    = false,
        .enable_respawn_screen = true,
        .limited_crafting      = false,
        .spawn_dimension_type  = 0,
        .spawn_dimension_id    = resid_default_cstr("overworld"),
        .hashed_seed           = default_hash("12345", 5),
        .gamemode              = 0,
        .previous_game_mode    = -1,
        .debug_world           = false,
        .flat_world            = false,
        .has_death_location    = false,
        .portal_cooldown       = 0,
        .sea_level             = 64,
        .enforce_secure_chat   = false,
    };

    create_send_packet(PKT_PLAY_LOGIN, &play, conn);

    PacketSynchronizePlayerPosition sync_pos = {
        .position    = {0, 100, 0},
        //.velocity    = {0, 0, 0},
        .yaw         = 0,
        .pitch       = 0,
        .flags = 0,
        .teleport_id = 0,
    };

    create_send_packet(PKT_PLAY_SYNC_PLAYER_POS, &sync_pos, conn);

    return true;
}
DEF_PKT_HANDLER(cfg_keep_alive) {
    UNUSED(pkt);
    UNUSED(conn);
    PacketKeepAlive* payload = pkt->payload;
    conn->last_keep_alive_id = payload->keep_alive_id;
    struct timespec now;
    if (!timestamp(&now)) {
        log_warnf("Failed to register keep alive: %s", get_last_error());
        return false;
    }
    conn->last_keep_alive = now;
    return true;
}
DEF_PKT_HANDLER(cfg_pong) {
    PacketPing* payload = pkt->payload;

    conn->ping = payload->num;
    return true;
}
DEF_PKT_HANDLER(cfg_respack_response) {
    UNUSED(conn);
    PacketResourcePackResponse* payload = pkt->payload;
    log_debugf("Received resource pack download result: uuid: %016x-%016x -> %i",
               payload->uuid[0],
               payload->uuid[1],
               payload->result);
    UNUSED(payload);
    // TODO: Handle resource packs
    return true;
}

/* === PLAY === */
DEF_PKT_HANDLER(play_player_pos) {
    UNUSED(pkt);
    UNUSED(conn);
    return true;
}
DEF_PKT_HANDLER(play_player_pos_rot) {
    UNUSED(pkt);
    UNUSED(conn);
    return true;
}

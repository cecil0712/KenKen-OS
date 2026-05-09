#ifndef KENKEN_H
#define KENKEN_H

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <stdbool.h>
#include <ncurses.h>

// ==========================================
// Constants & Macros
// ==========================================
#define DEFAULT_SERVER_PORT 8888
#define MAX_ROOMS 50
#define MAX_PLAYERS_PER_ROOM 4

// UI Colors
#define CP_CYAN 1
#define CP_YELLOW 2
#define CP_BLUE 3
#define CP_WHITE 4
#define CP_MAGENTA 5
#define CP_GREEN 6
#define CP_CURSOR 7
#define CP_REPLAY 8
#define CP_RED 9

// Input Definitions
#define INPUT_NONE  -2
#define INPUT_QUIT  -1
#define INPUT_MOVE   10
#define INPUT_HINT   11
#define INPUT_UNDO   12
#define INPUT_REDO   13
#define INPUT_DRAFT  14
#define INPUT_EMOTE  15

// ==========================================
// Enumerations
// ==========================================
typedef enum { DIFFICULTY_EASY = 1, DIFFICULTY_NORMAL = 2, DIFFICULTY_HARD = 3 } Difficulty;
typedef enum { MODE_COOP = 1, MODE_1V1 = 2 } GameMode;
typedef enum { EMOTE_NONE = 0, EMOTE_SAD = 1, EMOTE_ANGRY = 2, EMOTE_SMILE = 3 } EmoteType;
typedef enum { LADDER_STANDARD = 0, LADDER_FOG = 1, LADDER_ENDLESS = 2, LADDER_DAILY = 3, LADDER_COOP = 4, LADDER_1V1 = 5 } LadderMode;
typedef enum {
    STAT_TEST_3x3, STAT_TEST_5x5, STAT_RANDOM_EASY, STAT_RANDOM_NORMAL, STAT_RANDOM_HARD,
    STAT_MULTI_COOP, STAT_MULTI_1V1_WIN, STAT_MULTI_1V1_LOSE, STAT_FOG_EASY, STAT_FOG_NORMAL, STAT_FOG_HARD, STAT_ENDLESS
} StatType;

typedef enum {
    PKT_C2S_JOIN = 1, PKT_C2S_ACTION = 2, PKT_C2S_QUIT = 3, PKT_S2C_ROOM_INFO = 4,
    PKT_S2C_GAME_START = 5, PKT_S2C_SYNC = 6, PKT_S2C_GAME_OVER = 7, PKT_C2S_LIST_ROOMS = 10,
    PKT_S2C_ROOM_LIST = 11, PKT_C2S_WIN = 12, PKT_C2S_HINT = 13, PKT_C2S_EMOTE = 14,
    PKT_C2S_READY = 16, PKT_C2S_START = 17, PKT_S2C_READY_SYNC = 18, PKT_C2S_ITEM = 19,
    PKT_S2C_ITEM_NOTIFY = 20, PKT_C2S_GET_LADDER = 21, PKT_S2C_LADDER_DATA = 22,
    PKT_C2S_SYNC_PROFILE = 23, PKT_C2S_UPDATE_LADDER = 24, PKT_C2S_SYNC_LADDER_BATCH = 25
} PacketType;

// ==========================================
// Core Data Structures
// ==========================================
typedef struct { int target; char operator; int n; int **coordinates; } Cages;

// Networking & Protocols
typedef struct { int time_seconds; int size; int type; } Record;
typedef struct { char name[32]; int stats[12]; Record top_records[5]; unsigned int last_daily_seed; int daily_clears; int daily_time; } UserProfile;
typedef struct { char name[32]; int mode; int size; int difficulty; int score; } LadderEntry;
typedef struct { int count; LadderEntry entries[10]; } PktLadderData;
typedef struct { int mode; int size; int diff; } PktLadderReq;
typedef struct { int count; LadderEntry entries[20]; } PktLadderBatch;
typedef struct { int room_id; int mode; int target_size; int difficulty; int max_players; char name[32]; } PktJoin;
typedef struct { int r; int c; int val; } PktAction;
typedef struct { int player_id; char name[32]; int is_ready; } RoomPlayerDetail;
typedef struct { int my_player_id; int current_players; int required_players; RoomPlayerDetail players[4]; } PktRoomInfo;
typedef struct { int size; unsigned int random_seed; int difficulty; } PktGameStart;
typedef struct { int r; int c; int val; int action_player_id; int hints_left; } PktSync;
typedef struct { int winner_id; int elapsed_time; } PktGameOver;
typedef struct { int emote_id; int sender_id; } PktEmote;
typedef struct { int item_type; int sender_id; int duration; } PktItem;
typedef struct { int room_id; GameMode mode; int size; int diff; int current_players; int max_players; } RoomEntry;
typedef struct { int count; RoomEntry rooms[10]; } PktRoomList;

typedef union {
    PktJoin join; PktAction action; PktRoomInfo room_info; PktGameStart game_start;
    PktSync sync; PktGameOver game_over; PktRoomList room_list; PktEmote emote;
    PktItem item; PktLadderReq ladder_req; PktLadderData ladder_data; UserProfile profile_data;
    LadderEntry ladder_entry; PktLadderBatch ladder_batch;
} NetPayload;

typedef struct { PacketType type; NetPayload payload; } NetPacket;
typedef struct { int fd; int player_id; int progress; int is_ready; int is_active; char name[32]; } PlayerInfo;

typedef struct {
    int room_id; GameMode mode; int size; int difficulty; unsigned int seed; int hints_left;
    int **puzzle; int **puzzle_p1; int **puzzle_p2; int **solution; int **solution_p1; int **solution_p2;
    PlayerInfo players[MAX_PLAYERS_PER_ROOM]; int player_count; int is_started; int is_active; int max_players;
    time_t start_time;
} Room;

typedef struct {
    int is_valid; unsigned int seed; int size; int diff; int elapsed_time; int hints_left;
    int puzzle[10][10]; int draft_map[10][10]; StatType game_type;
} LocalSave;

static inline const char* get_emote_string(EmoteType type) {
    switch (type) { case EMOTE_SAD: return "(T_T)"; case EMOTE_ANGRY: return "(ò_ó)"; case EMOTE_SMILE: return "(^_^)"; default: return ""; }
}

// ==========================================
// Function Prototypes
// ==========================================
// --- Logic ---
int** create_puzzle(int size);
void generate_puzzle(int size, Difficulty diff, int ***puzzle_ptr, int ***solution_ptr, Cages **cages_ptr, int *num_cages);
int check(int size, int **puzzle, int num_cages, Cages *cages);

// --- Storage & Stats ---
unsigned int get_today_seed();
unsigned int add_days_to_seed(unsigned int seed, int days);
void load_stats();
void save_stats();
void select_user_profile();
const char* get_current_username();
void record_win(StatType type, int size, int elapsed_time);
void record_daily(unsigned int seed, int clears, int total_time);
void display_stats();
void display_ladder_board();
void sync_local_ladder_to_server(int sock);
void record_ladder(LadderMode mode, int size, int difficulty, int score, const char* username);
void save_game_to_file(unsigned int seed, int size, int diff, int elapsed, int hints, int **puzzle, int **draft, StatType type);
int load_game_from_file(LocalSave *s);

// --- Networking ---
int network_connect(const char *ip_address, int port);
int network_send(int sock_fd, NetPacket *pkt);
int network_receive(int sock_fd, NetPacket *pkt);
void network_close(int sock_fd);
char* network_discover_lan_server();

// --- Server Engine ---
void init_room_manager();
void handle_client_join(int client_fd, PktJoin *req);
void handle_client_action(int client_fd, PktAction *req);
void handle_client_disconnect(int client_fd);
void handle_client_list_rooms(int client_fd);
void handle_client_win(int client_fd);
void handle_client_hint(int client_fd);
void handle_client_ready(int client_fd);
void handle_client_start(int client_fd);
void handle_client_emote(int client_fd, PktEmote *req);
void handle_client_item(int client_fd, PktItem *req);
void handle_client_get_ladder(int client_fd, PktLadderReq *req);
void handle_client_sync_ladder_batch(int client_fd, PktLadderBatch *batch);
void handle_client_sync_profile(int client_fd, UserProfile *profile);
void server_init_game(Room *r);
int server_process_move(Room *r, int player_idx, int row, int col, int val);
int server_calculate_progress(Room *r, int player_idx);
int server_check_victory(Room *r, int player_idx);
void init_server_ui();
void cleanup_server_ui();
void server_log(const char *fmt, ...);
void handle_server_input(int ch, int *running);
void render_dashboard(Room *rooms, int max_rooms, int server_port);
extern Room rooms[MAX_ROOMS];

#endif // KENKEN_H
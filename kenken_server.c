#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>
#include <errno.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/select.h>
#include <ncurses.h>
#include "kenken.h"

Room rooms[MAX_ROOMS];

static void send_packet(int fd, NetPacket *pkt) {
    send(fd, pkt, sizeof(NetPacket), 0);
}

void init_room_manager() {
    memset(rooms, 0, sizeof(rooms));
    srand(time(NULL));
}

// --- Server UI Logic ---
#define MAX_LOG_LINES 100
static char log_buffer[MAX_LOG_LINES][256];
static int log_count = 0;
static int log_offset = 0;
static time_t start_time;
static int log_cursor = 0;

void init_server_ui() {
    initscr(); cbreak(); noecho(); curs_set(0); keypad(stdscr, TRUE); nodelay(stdscr, TRUE); start_color();
    init_pair(1, COLOR_CYAN, COLOR_BLACK); init_pair(2, COLOR_GREEN, COLOR_BLACK);
    init_pair(3, COLOR_YELLOW, COLOR_BLACK); init_pair(4, COLOR_RED, COLOR_BLACK);
    init_pair(5, COLOR_WHITE, COLOR_BLACK); init_pair(7, COLOR_BLACK, COLOR_WHITE);
    start_time = time(NULL);
}

void cleanup_server_ui() { endwin(); }

void server_log(const char *fmt, ...) {
    char buffer[256]; va_list args; va_start(args, fmt); vsnprintf(buffer, sizeof(buffer), fmt, args); va_end(args);
    time_t now = time(NULL); struct tm *t = localtime(&now); char time_str[32]; strftime(time_str, sizeof(time_str), "%H:%M:%S", t);
    char final_log[512]; snprintf(final_log, sizeof(final_log), "[%s] %s", time_str, buffer);

    if (log_count < MAX_LOG_LINES) { strncpy(log_buffer[log_count++], final_log, 255); }
    else { for (int i = 1; i < MAX_LOG_LINES; i++) strncpy(log_buffer[i - 1], log_buffer[i], 255); strncpy(log_buffer[MAX_LOG_LINES - 1], final_log, 255); }
    log_offset = 0;
}

void handle_server_input(int ch, int *running) {
    if (ch == 'q' || ch == 'Q') *running = 0;
    else if (ch == KEY_UP) { if (log_cursor < log_count - 1) log_cursor++; }
    else if (ch == KEY_DOWN) { if (log_cursor > 0) log_cursor--; }
}

void render_dashboard(Room *rooms, int max_rooms, int server_port) {
    clear(); int max_y, max_x; getmaxyx(stdscr, max_y, max_x);
    time_t now = time(NULL); int uptime = (int)difftime(now, start_time);

    attron(COLOR_PAIR(1) | A_BOLD);
    mvprintw(0, 0, "================================================================================");
    mvprintw(1, 2, "[ KENKEN SERVER MONITOR v2.0 ]      UPTIME: %02d:%02d:%02d   | PORT: %d", uptime / 3600, (uptime % 3600) / 60, uptime % 60, server_port);
    mvprintw(2, 0, "================================================================================");
    attroff(COLOR_PAIR(1) | A_BOLD);

    int active_count = 0;
    for (int i = 0; i < max_rooms; i++) if (rooms[i].is_active) active_count++;

    attron(COLOR_PAIR(3) | A_BOLD); mvprintw(4, 2, "[ ACTIVE ROOMS ] (%d)", active_count); attroff(COLOR_PAIR(3) | A_BOLD);
    attron(COLOR_PAIR(5) | A_BOLD);
    mvprintw(5, 2, "ID | MODE | SIZE | DIFF | PLAYERS | STATE   | ELAPSED | HOST");
    mvprintw(6, 2, "------------------------------------------------------------------------------");
    attroff(COLOR_PAIR(5) | A_BOLD);

    int row = 7;
    if (active_count == 0) {
        attron(COLOR_PAIR(5) | A_DIM); mvprintw(row++, 4, "No active rooms running at the moment."); attroff(COLOR_PAIR(5) | A_DIM);
    } else {
        for (int i = 0; i < max_rooms && row < max_y - 12; i++) {
            if (rooms[i].is_active) {
                const char *mode_str = (rooms[i].mode == MODE_COOP) ? "COOP" : "1V1 ";
                const char *diff_str = (rooms[i].difficulty == 1) ? "EASY" : (rooms[i].difficulty == 2) ? "NORM" : "HARD";
                const char *state_str = rooms[i].is_started ? "PLAYING" : "WAITING";
                int elapsed = rooms[i].is_started ? (int)difftime(now, rooms[i].start_time) : 0;
                char host_name[32] = "Unknown";
                if (rooms[i].player_count > 0 && strlen(rooms[i].players[0].name) > 0) { strncpy(host_name, rooms[i].players[0].name, 10); host_name[10] = '\0'; }

                mvprintw(row++, 2, "%02d | %s |  %dx%d | %s |   %d/%d   | %s |  %02d:%02d  | %s",
                         rooms[i].room_id + 1, mode_str, rooms[i].size, rooms[i].size, diff_str,
                         rooms[i].player_count, rooms[i].max_players, state_str, elapsed / 60, elapsed % 60, host_name);
            }
        }
    }

    int log_start_y = max_y - 11;
    attron(COLOR_PAIR(1) | A_BOLD); mvprintw(log_start_y - 2, 0, "================================================================================"); attroff(COLOR_PAIR(1) | A_BOLD);
    attron(COLOR_PAIR(3) | A_BOLD); mvprintw(log_start_y - 1, 2, "[ SERVER LOGS ] (Selected: %d/%d)", log_cursor + 1, log_count); attroff(COLOR_PAIR(3) | A_BOLD);

    int logs_to_show = 8;
    for (int i = 0; i < logs_to_show; i++) {
        int display_idx = log_count - 1 - i; if (display_idx < 0) break;
        int is_selected = (i == log_cursor);

        if (is_selected) {
            attron(COLOR_PAIR(7) | A_BOLD); mvprintw(log_start_y + (logs_to_show - 1 - i), 2, "> %-75s", log_buffer[display_idx]); attroff(COLOR_PAIR(7) | A_BOLD);
        } else {
            if (strstr(log_buffer[display_idx], "error") || strstr(log_buffer[display_idx], "disconnected")) attron(COLOR_PAIR(4));
            else if (strstr(log_buffer[display_idx], "Joined") || strstr(log_buffer[display_idx], "Started")) attron(COLOR_PAIR(2));
            else attron(COLOR_PAIR(5));
            mvprintw(log_start_y + (logs_to_show - 1 - i), 2, "  %-75s", log_buffer[display_idx]); attrset(A_NORMAL);
        }
    }

    attron(COLOR_PAIR(1) | A_BOLD); mvprintw(max_y - 2, 0, "================================================================================"); attroff(COLOR_PAIR(1) | A_BOLD);
    attron(COLOR_PAIR(2) | A_BOLD); mvprintw(max_y - 1, 2, "[ADMIN] UP/DOWN: Scroll Logs | Q: Safely Shutdown Server"); attroff(COLOR_PAIR(2) | A_BOLD);
    refresh();
}

// --- Server Game Logic ---
void server_init_game(Room *r) {
    int **dummy_puzzle = NULL; Cages *dummy_cages = NULL; int dummy_num;
    if (r->mode == MODE_COOP) {
        srand(r->seed);
        generate_puzzle(r->size, (Difficulty)r->difficulty, &dummy_puzzle, &r->solution, &dummy_cages, &dummy_num);
        r->puzzle = create_puzzle(r->size);
        for(int i=0; i<r->size; i++) free(dummy_puzzle[i]); free(dummy_puzzle);
        for(int j=0; j<dummy_num; j++) { for(int k=0; k<dummy_cages[j].n; k++) free(dummy_cages[j].coordinates[k]); free(dummy_cages[j].coordinates); } free(dummy_cages);
    } else {
        srand(r->seed);
        generate_puzzle(r->size, (Difficulty)r->difficulty, &dummy_puzzle, &r->solution_p1, &dummy_cages, &dummy_num);
        r->puzzle_p1 = create_puzzle(r->size);
        for(int i=0; i<r->size; i++) free(dummy_puzzle[i]); free(dummy_puzzle);
        for(int j=0; j<dummy_num; j++) { for(int k=0; k<dummy_cages[j].n; k++) free(dummy_cages[j].coordinates[k]); free(dummy_cages[j].coordinates); } free(dummy_cages);

        srand(r->seed);
        generate_puzzle(r->size, (Difficulty)r->difficulty, &dummy_puzzle, &r->solution_p2, &dummy_cages, &dummy_num);
        r->puzzle_p2 = create_puzzle(r->size);
        for(int i=0; i<r->size; i++) free(dummy_puzzle[i]); free(dummy_puzzle);
        for(int j=0; j<dummy_num; j++) { for(int k=0; k<dummy_cages[j].n; k++) free(dummy_cages[j].coordinates[k]); free(dummy_cages[j].coordinates); } free(dummy_cages);
    }
}

int server_process_move(Room *r, int player_idx, int row, int col, int val) {
    if (row < 0 || row >= r->size || col < 0 || col >= r->size) return -1;
    int **correct_sol = r->solution;
    if (r->mode == MODE_COOP) r->puzzle[row][col] = val;
    else {
        if (r->players[player_idx].player_id == 1) { r->puzzle_p1[row][col] = val; correct_sol = r->solution_p1; }
        else { r->puzzle_p2[row][col] = val; correct_sol = r->solution_p2; }
    }
    if (val != 0 && val == correct_sol[row][col]) return 1;
    return 0;
}

int server_calculate_progress(Room *r, int player_idx) {
    int correct_count = 0; int total_cells = r->size * r->size;
    if (r->mode == MODE_1V1) {
        int **puz = (r->players[player_idx].player_id == 1) ? r->puzzle_p1 : r->puzzle_p2;
        int **sol = (r->players[player_idx].player_id == 1) ? r->solution_p1 : r->solution_p2;
        if (!puz || !sol) return 0;
        for (int i = 0; i < r->size; i++) for (int j = 0; j < r->size; j++) if (puz[i][j] != 0 && puz[i][j] == sol[i][j]) correct_count++;
    } else {
        for (int i = 0; i < r->size; i++) for (int j = 0; j < r->size; j++) if (r->puzzle && r->solution && r->puzzle[i][j] != 0 && r->puzzle[i][j] == r->solution[i][j]) correct_count++;
    }
    return (correct_count * 100) / total_cells;
}

int server_check_victory(Room *r, int player_idx) {
    int correct_count = 0; int total_cells = r->size * r->size;
    if (r->mode == MODE_1V1) {
        int **puz = (r->players[player_idx].player_id == 1) ? r->puzzle_p1 : r->puzzle_p2;
        int **sol = (r->players[player_idx].player_id == 1) ? r->solution_p1 : r->solution_p2;
        if (!puz || !sol) return 0;
        for (int i = 0; i < r->size; i++) for (int j = 0; j < r->size; j++) if (puz[i][j] != 0 && puz[i][j] == sol[i][j]) correct_count++;
    } else {
        for (int i = 0; i < r->size; i++) for (int j = 0; j < r->size; j++) if (r->puzzle && r->solution && r->puzzle[i][j] != 0 && r->puzzle[i][j] == r->solution[i][j]) correct_count++;
    }
    return (correct_count == total_cells);
}

// --- Ladder Sync Logic ---
int compare_ladder(const void *a, const void *b) {
    LadderEntry *ea = (LadderEntry *)a; LadderEntry *eb = (LadderEntry *)b;
    if (ea->mode != eb->mode) return ea->mode - eb->mode;
    if (ea->size != eb->size) return ea->size - eb->size;
    if (ea->mode == 2) return eb->score - ea->score;
    if (ea->mode == 3) {
        if (ea->difficulty != eb->difficulty) return eb->difficulty - ea->difficulty;
        return ea->score - eb->score;
    }
    if (ea->difficulty != eb->difficulty) return ea->difficulty - eb->difficulty;
    return ea->score - eb->score;
}

void update_server_global_ladder(LadderEntry new_entry) {
    FILE *f = fopen("server_global_ladder.dat", "rb"); LadderEntry entries[2000]; int count = 0;
    if (f) { while(fread(&entries[count], sizeof(LadderEntry), 1, f) == 1 && count < 2000) count++; fclose(f); }

    int found = 0;
    for (int i = 0; i < count; i++) {
        if (strcmp(entries[i].name, new_entry.name) == 0 && entries[i].mode == new_entry.mode && entries[i].size == new_entry.size) {
            if (new_entry.mode == 3) {
                if (entries[i].difficulty == new_entry.difficulty) { found = 1; if (new_entry.score < entries[i].score) entries[i].score = new_entry.score; break; }
                else if (new_entry.difficulty > entries[i].difficulty) { found = 1; entries[i].difficulty = new_entry.difficulty; entries[i].score = new_entry.score; break; }
                else if (entries[i].difficulty > new_entry.difficulty) { found = 1; break; }
            } else if (entries[i].difficulty == new_entry.difficulty) {
                found = 1;
                if (new_entry.mode == 2) { if (new_entry.score > entries[i].score) entries[i].score = new_entry.score; }
                else { if (new_entry.score < entries[i].score) entries[i].score = new_entry.score; }
                break;
            }
        }
    }
    if (!found && count < 2000) entries[count++] = new_entry;
    qsort(entries, count, sizeof(LadderEntry), compare_ladder);
    f = fopen("server_global_ladder.dat", "wb"); if (f) { fwrite(entries, sizeof(LadderEntry), count, f); fclose(f); }
}

// --- Request Handlers ---
void handle_client_disconnect(int client_fd) {
    for (int i = 0; i < MAX_ROOMS; i++) {
        if (!rooms[i].is_active) continue;
        for (int j = 0; j < rooms[i].player_count; j++) {
            if (rooms[i].players[j].fd == client_fd) {
                server_log("[ROOM %02d] Player %d disconnected. Closing room.", i+1, rooms[i].players[j].player_id);
                NetPacket over_pkt = { .type = PKT_S2C_GAME_OVER }; over_pkt.payload.game_over.winner_id = -1;
                for(int k = 0; k < rooms[i].player_count; k++) { if (rooms[i].players[k].fd != client_fd) send_packet(rooms[i].players[k].fd, &over_pkt); }
                rooms[i].is_active = 0; rooms[i].is_started = 0;
                return;
            }
        }
    }
}

void handle_client_start(int client_fd) {
    for (int i = 0; i < MAX_ROOMS; i++) {
        Room *r = &rooms[i];
        if (r->is_active && r->players[0].fd == client_fd) {
            if (r->player_count < r->max_players) continue;
            int all_ready = 1;
            for (int j = 1; j < r->player_count; j++) if (!r->players[j].is_ready) { all_ready = 0; break; }
            if (all_ready) {
                r->is_started = 1; r->start_time = time(NULL);
                NetPacket start_pkt = { .type = PKT_S2C_GAME_START, .payload.game_start = { .size = r->size, .random_seed = r->seed, .difficulty = r->difficulty } };
                for (int k = 0; k < r->player_count; k++) send_packet(r->players[k].fd, &start_pkt);
                server_log("[ROOM %02d] Game Started by Host.", i+1);
            }
            return;
        }
    }
}

void handle_client_sync_profile(int client_fd, UserProfile *profile) {
    char filename[128]; snprintf(filename, sizeof(filename), "remote_%s.prof", profile->name);
    FILE *f = fopen(filename, "wb");
    if (f) { fwrite(profile, sizeof(UserProfile), 1, f); fclose(f); server_log("Cloud Sync: Profile for player '%s' updated.", profile->name); }
}

void handle_client_sync_ladder_batch(int client_fd, PktLadderBatch *batch) {
    if (batch->count <= 0) return;
    FILE *f = fopen("server_global_ladder.dat", "rb"); LadderEntry entries[2000]; int count = 0;
    if (f) { while(fread(&entries[count], sizeof(LadderEntry), 1, f) == 1 && count < 2000) count++; fclose(f); }
    int modified = 0;
    for (int b = 0; b < batch->count; b++) {
        LadderEntry new_entry = batch->entries[b]; int found = 0;
        for (int i = 0; i < count; i++) {
            if (strcmp(entries[i].name, new_entry.name) == 0 && entries[i].mode == new_entry.mode && entries[i].size == new_entry.size) {
                if (new_entry.mode == 3) {
                    if (entries[i].difficulty == new_entry.difficulty) { found = 1; if (new_entry.score < entries[i].score) { entries[i].score = new_entry.score; modified = 1; } break; }
                    else if (new_entry.difficulty > entries[i].difficulty) { found = 1; entries[i].difficulty = new_entry.difficulty; entries[i].score = new_entry.score; modified = 1; break; }
                    else if (entries[i].difficulty > new_entry.difficulty) { found = 1; break; }
                } else if (entries[i].difficulty == new_entry.difficulty) {
                    found = 1;
                    if (new_entry.mode == 2) { if (new_entry.score > entries[i].score) { entries[i].score = new_entry.score; modified = 1; } }
                    else { if (new_entry.score < entries[i].score) { entries[i].score = new_entry.score; modified = 1; } }
                    break;
                }
            }
        }
        if (!found && count < 2000) { entries[count++] = new_entry; modified = 1; }
    }
    if (modified) { qsort(entries, count, sizeof(LadderEntry), compare_ladder); f = fopen("server_global_ladder.dat", "wb"); if (f) { fwrite(entries, sizeof(LadderEntry), count, f); fclose(f); } }
}

void server_record_ladder(Room *r, int winner_idx) {
    LadderEntry entry; strncpy(entry.name, r->players[winner_idx].name, 31); entry.name[31] = '\0';
    entry.mode = (r->mode == MODE_COOP) ? 4 : 5; entry.size = r->size; entry.difficulty = r->difficulty;
    entry.score = (int)difftime(time(NULL), r->start_time);
    update_server_global_ladder(entry);
}

void handle_client_hint(int client_fd) {
    for (int i = 0; i < MAX_ROOMS; i++) {
        if (!rooms[i].is_active || !rooms[i].is_started) continue;
        for (int j = 0; j < rooms[i].player_count; j++) {
            if (rooms[i].players[j].fd == client_fd) {
                Room *r = &rooms[i];
                if (r->mode == MODE_COOP && r->hints_left > 0) {
                    int empty_r[100], empty_c[100], empty_count = 0;
                    for(int row=0; row<r->size; row++) {
                        for(int col=0; col<r->size; col++) {
                            if (r->puzzle[row][col] == 0) { empty_r[empty_count] = row; empty_c[empty_count] = col; empty_count++; }
                        }
                    }
                    if (empty_count > 0) {
                        int pick = rand() % empty_count; int target_r = empty_r[pick]; int target_c = empty_c[pick]; int correct_val = r->solution[target_r][target_c];
                        r->puzzle[target_r][target_c] = correct_val; r->hints_left--;
                        NetPacket sync_pkt = { .type = PKT_S2C_SYNC }; sync_pkt.payload.sync.r = target_r; sync_pkt.payload.sync.c = target_c; sync_pkt.payload.sync.val = correct_val; sync_pkt.payload.sync.action_player_id = 0; sync_pkt.payload.sync.hints_left = r->hints_left;
                        for(int k = 0; k < r->player_count; k++) send_packet(r->players[k].fd, &sync_pkt);
                        if (server_check_victory(r, j)) {
                            server_record_ladder(r, j);
                            NetPacket over_pkt = { .type = PKT_S2C_GAME_OVER }; over_pkt.payload.game_over.winner_id = 0; over_pkt.payload.game_over.elapsed_time = (int)difftime(time(NULL), r->start_time);
                            for(int k = 0; k < r->player_count; k++) send_packet(r->players[k].fd, &over_pkt);
                            r->is_active = 0; r->is_started = 0;
                        }
                    }
                }
                return;
            }
        }
    }
}

void handle_client_win(int client_fd) {
    for (int i = 0; i < MAX_ROOMS; i++) {
        if (!rooms[i].is_active || !rooms[i].is_started) continue;
        for (int j = 0; j < rooms[i].player_count; j++) {
            if (rooms[i].players[j].fd == client_fd) {
                Room *r = &rooms[i]; NetPacket over_pkt = { .type = PKT_S2C_GAME_OVER };
                if (r->mode == MODE_COOP) over_pkt.payload.game_over.winner_id = 0;
                else over_pkt.payload.game_over.winner_id = r->players[j].player_id;
                over_pkt.payload.game_over.elapsed_time = (int)difftime(time(NULL), r->start_time);
                for(int k = 0; k < r->player_count; k++) send_packet(r->players[k].fd, &over_pkt);
                r->is_active = 0; r->is_started = 0; return;
            }
        }
    }
}

void handle_client_join(int client_fd, PktJoin *req) {
    Room *target_room = NULL;
    if (req->room_id >= 0 && req->room_id < MAX_ROOMS) {
        if (rooms[req->room_id].is_active && !rooms[req->room_id].is_started && rooms[req->room_id].player_count < rooms[req->room_id].max_players) target_room = &rooms[req->room_id];
    } else if (req->room_id == -1) {
        for (int i = 0; i < MAX_ROOMS; i++) {
            if (!rooms[i].is_active) {
                target_room = &rooms[i]; target_room->room_id = i; target_room->is_active = 1;
                target_room->mode = (GameMode)req->mode; target_room->size = (req->target_size >= 3 && req->target_size <= 9) ? req->target_size : 5;
                target_room->difficulty = req->difficulty; target_room->seed = (unsigned int)time(NULL);
                target_room->hints_left = 3; target_room->player_count = 0; target_room->is_started = 0;
                if (target_room->mode == MODE_1V1) target_room->max_players = 2;
                else target_room->max_players = (req->max_players >= 2 && req->max_players <= 4) ? req->max_players : 2;
                server_init_game(target_room); break;
            }
        }
    }

    if (target_room) {
        PlayerInfo *p = &target_room->players[target_room->player_count];
        p->fd = client_fd; p->player_id = ++target_room->player_count; p->is_active = 1; p->progress = 0; p->is_ready = (target_room->player_count == 1) ? 1 : 0;
        strncpy(p->name, req->name, 31); p->name[31] = '\0';
        server_log("Player '%s' Joined Room #%02d (Mode: %s)", p->name, target_room->room_id + 1, (target_room->mode == MODE_COOP ? "COOP" : "1V1"));

        NetPacket info_pkt = { .type = PKT_S2C_ROOM_INFO };
        info_pkt.payload.room_info.current_players = target_room->player_count; info_pkt.payload.room_info.required_players = target_room->max_players;
        for (int i = 0; i < target_room->player_count; i++) {
            info_pkt.payload.room_info.players[i].player_id = target_room->players[i].player_id; info_pkt.payload.room_info.players[i].is_ready = target_room->players[i].is_ready;
            strncpy(info_pkt.payload.room_info.players[i].name, target_room->players[i].name, 32);
        }
        for (int i = 0; i < target_room->player_count; i++) { info_pkt.payload.room_info.my_player_id = target_room->players[i].player_id; send_packet(target_room->players[i].fd, &info_pkt); }
        NetPacket sync = { .type = PKT_S2C_READY_SYNC };
        for (int k = 0; k < target_room->player_count; k++) {
            sync.payload.sync.r = -3; sync.payload.sync.action_player_id = target_room->players[k].player_id; sync.payload.sync.val = target_room->players[k].is_ready;
            for (int m = 0; m < target_room->player_count; m++) send_packet(target_room->players[m].fd, &sync);
        }
    }
}

void handle_client_action(int client_fd, PktAction *req) {
    for (int i = 0; i < MAX_ROOMS; i++) {
        if (!rooms[i].is_active) continue;
        for (int j = 0; j < rooms[i].player_count; j++) {
            if (rooms[i].players[j].fd == client_fd) {
                Room *r = &rooms[i];
                if (r->mode == MODE_COOP) {
                    int result = server_process_move(r, j, req->r, req->c, req->val); if (result == -1) return;
                    NetPacket sync_pkt = { .type = PKT_S2C_SYNC }; sync_pkt.payload.sync.r = req->r; sync_pkt.payload.sync.c = req->c; sync_pkt.payload.sync.val = req->val; sync_pkt.payload.sync.action_player_id = r->players[j].player_id; sync_pkt.payload.sync.hints_left = r->hints_left;
                    for(int k = 0; k < r->player_count; k++) send_packet(r->players[k].fd, &sync_pkt);
                    if (server_check_victory(r, j)) {
                        server_record_ladder(r, j); NetPacket over_pkt = { .type = PKT_S2C_GAME_OVER }; over_pkt.payload.game_over.winner_id = 0; over_pkt.payload.game_over.elapsed_time = (int)difftime(time(NULL), r->start_time);
                        for(int k = 0; k < r->player_count; k++) send_packet(r->players[k].fd, &over_pkt);
                        r->is_active = 0; r->is_started = 0;
                    }
                } else if (r->mode == MODE_1V1) {
                    int result = server_process_move(r, j, req->r, req->c, req->val); if (result == -1) return;
                    NetPacket move_pkt = { .type = PKT_S2C_SYNC }; move_pkt.payload.sync.r = req->r; move_pkt.payload.sync.c = req->c; move_pkt.payload.sync.val = req->val; move_pkt.payload.sync.action_player_id = r->players[j].player_id;
                    for(int k = 0; k < r->player_count; k++) send_packet(r->players[k].fd, &move_pkt);
                    int progress = server_calculate_progress(r, j); r->players[j].progress = progress;
                    NetPacket prog_pkt = { .type = PKT_S2C_SYNC }; prog_pkt.payload.sync.r = -2; prog_pkt.payload.sync.c = progress; prog_pkt.payload.sync.action_player_id = r->players[j].player_id;
                    for(int k = 0; k < r->player_count; k++) send_packet(r->players[k].fd, &prog_pkt);
                    if (server_check_victory(r, j)) {
                        server_record_ladder(r, j); NetPacket over_pkt = { .type = PKT_S2C_GAME_OVER }; over_pkt.payload.game_over.winner_id = r->players[j].player_id; over_pkt.payload.game_over.elapsed_time = (int)difftime(time(NULL), r->start_time);
                        for(int k = 0; k < r->player_count; k++) send_packet(r->players[k].fd, &over_pkt);
                        r->is_active = 0; r->is_started = 0;
                    }
                }
                return;
            }
        }
    }
}

void handle_client_list_rooms(int client_fd) {
    NetPacket list_pkt = { .type = PKT_S2C_ROOM_LIST }; list_pkt.payload.room_list.count = 0;
    for (int i = 0; i < MAX_ROOMS && list_pkt.payload.room_list.count < 10; i++) {
        if (rooms[i].is_active && !rooms[i].is_started) {
            int idx = list_pkt.payload.room_list.count;
            list_pkt.payload.room_list.rooms[idx].room_id = rooms[i].room_id; list_pkt.payload.room_list.rooms[idx].mode = rooms[i].mode; list_pkt.payload.room_list.rooms[idx].size = rooms[i].size; list_pkt.payload.room_list.rooms[idx].diff = rooms[i].difficulty; list_pkt.payload.room_list.rooms[idx].current_players = rooms[i].player_count; list_pkt.payload.room_list.rooms[idx].max_players = rooms[i].max_players;
            list_pkt.payload.room_list.count++;
        }
    }
    send_packet(client_fd, &list_pkt);
}

void handle_client_ready(int client_fd) {
    for (int i = 0; i < MAX_ROOMS; i++) {
        Room *r = &rooms[i]; if (!r->is_active || r->is_started) continue;
        for (int j = 0; j < r->player_count; j++) {
            if (r->players[j].fd == client_fd) {
                if (j == 0) return;
                r->players[j].is_ready = !r->players[j].is_ready;
                NetPacket sync = { .type = PKT_S2C_READY_SYNC };
                for (int k = 0; k < r->player_count; k++) {
                    sync.payload.sync.r = -3; sync.payload.sync.action_player_id = r->players[k].player_id; sync.payload.sync.val = r->players[k].is_ready;
                    for (int m = 0; m < r->player_count; m++) send_packet(r->players[m].fd, &sync);
                }
                return;
            }
        }
    }
}

void handle_client_emote(int client_fd, PktEmote *req) {
    for (int i = 0; i < MAX_ROOMS; i++) {
        if (!rooms[i].is_active) continue;
        for (int j = 0; j < rooms[i].player_count; j++) {
            if (rooms[i].players[j].fd == client_fd) {
                NetPacket emote_pkt = { .type = PKT_C2S_EMOTE }; emote_pkt.payload.emote.emote_id = req->emote_id; emote_pkt.payload.emote.sender_id = rooms[i].players[j].player_id;
                for (int k = 0; k < rooms[i].player_count; k++) { if (rooms[i].players[k].fd != client_fd) send_packet(rooms[i].players[k].fd, &emote_pkt); }
                return;
            }
        }
    }
}

void handle_client_item(int client_fd, PktItem *req) {
    for (int i = 0; i < MAX_ROOMS; i++) {
        if (!rooms[i].is_active) continue;
        for (int j = 0; j < rooms[i].player_count; j++) {
            if (rooms[i].players[j].fd == client_fd) {
                NetPacket notify = { .type = PKT_S2C_ITEM_NOTIFY }; notify.payload.item.item_type = req->item_type; notify.payload.item.sender_id = rooms[i].players[j].player_id; notify.payload.item.duration = req->duration;
                for (int k = 0; k < rooms[i].player_count; k++) { if (rooms[i].players[k].fd != client_fd) send_packet(rooms[i].players[k].fd, &notify); }
                return;
            }
        }
    }
}

void handle_client_get_ladder(int client_fd, PktLadderReq *req) {
    FILE *f = fopen("server_global_ladder.dat", "rb"); LadderEntry filtered[1000]; int f_count = 0;
    if (f) {
        LadderEntry entry;
        while (fread(&entry, sizeof(LadderEntry), 1, f) == 1) {
            if (entry.mode != req->mode) continue;
            if (req->mode == 3) { if (entry.size != req->size) continue; }
            else if (req->mode == 2) { if (entry.size != req->size) continue; }
            else { if (entry.size != req->size || entry.difficulty != req->diff) continue; }
            if (f_count < 1000) filtered[f_count++] = entry;
        }
        fclose(f);
    }

    for (int i = 0; i < f_count - 1; i++) {
        for (int j = i + 1; j < f_count; j++) {
            int swap = 0;
            if (req->mode == 2) { if (filtered[j].score > filtered[i].score) swap = 1; }
            else if (req->mode == 3) { if (filtered[j].difficulty > filtered[i].difficulty) swap = 1; else if (filtered[j].difficulty == filtered[i].difficulty && filtered[j].score < filtered[i].score) swap = 1; }
            else { if (filtered[j].score < filtered[i].score) swap = 1; }
            if (swap) { LadderEntry temp = filtered[i]; filtered[i] = filtered[j]; filtered[j] = temp; }
        }
    }

    NetPacket resp = { .type = PKT_S2C_LADDER_DATA }; resp.payload.ladder_data.count = (f_count > 10) ? 10 : f_count;
    for (int i = 0; i < resp.payload.ladder_data.count; i++) resp.payload.ladder_data.entries[i] = filtered[i];
    send_packet(client_fd, &resp);
}

// ==========================================
// SERVER MAIN LOOP (Socket & Select)
// ==========================================
int main(int argc, char *argv[]) {
    int port = DEFAULT_SERVER_PORT;
    int server_fd, udp_fd, new_socket, max_sd;
    struct sockaddr_in address, udp_addr;
    int opt = 1;
    int client_sockets[30]; 

    for (int i = 0; i < 30; i++) client_sockets[i] = 0;

    // TCP Setup
    if ((server_fd = socket(AF_INET, SOCK_STREAM, 0)) == 0) { perror("socket failed"); exit(EXIT_FAILURE); }
    if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt))) { perror("setsockopt"); exit(EXIT_FAILURE); }
    address.sin_family = AF_INET; address.sin_addr.s_addr = INADDR_ANY; address.sin_port = htons(port);
    if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0) { perror("bind failed"); exit(EXIT_FAILURE); }
    if (listen(server_fd, 10) < 0) { perror("listen"); exit(EXIT_FAILURE); }

    // UDP Setup
    if ((udp_fd = socket(AF_INET, SOCK_DGRAM, 0)) < 0) { perror("UDP socket failed"); exit(EXIT_FAILURE); }
    if (setsockopt(udp_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt))) { perror("UDP setsockopt"); exit(EXIT_FAILURE); }
    udp_addr.sin_family = AF_INET; udp_addr.sin_addr.s_addr = INADDR_ANY; udp_addr.sin_port = htons(8889);
    if (bind(udp_fd, (struct sockaddr *)&udp_addr, sizeof(udp_addr)) < 0) { perror("UDP bind failed"); exit(EXIT_FAILURE); }

    init_room_manager();
    init_server_ui();
    server_log("Server started on TCP port %d, UDP port 8889", port);

    int running = 1;
    fd_set readfds;

    while (running) {
        FD_ZERO(&readfds);
        FD_SET(STDIN_FILENO, &readfds);
        FD_SET(server_fd, &readfds);
        FD_SET(udp_fd, &readfds);
        max_sd = (server_fd > udp_fd) ? server_fd : udp_fd;

        for (int i = 0; i < 30; i++) {
            int sd = client_sockets[i];
            if (sd > 0) FD_SET(sd, &readfds);
            if (sd > max_sd) max_sd = sd;
        }

        struct timeval tv = {0, 100000}; // 100ms Timeout
        int activity = select(max_sd + 1, &readfds, NULL, NULL, &tv);

        if (activity < 0 && errno != EINTR) {
            server_log("Select error: %d", errno);
        }

        int ch = getch();
        if (ch != ERR) {
            handle_server_input(ch, &running);
        }

        if (FD_ISSET(udp_fd, &readfds)) {
            char buffer[256];
            struct sockaddr_in client_addr;
            socklen_t len = sizeof(client_addr);
            int n = recvfrom(udp_fd, buffer, sizeof(buffer)-1, 0, (struct sockaddr*)&client_addr, &len);
            if (n > 0) {
                buffer[n] = '\0';
                if (strcmp(buffer, "KENKEN_PING") == 0) {
                    sendto(udp_fd, "KENKEN_PONG", 11, 0, (struct sockaddr*)&client_addr, len);
                }
            }
        }

        if (FD_ISSET(server_fd, &readfds)) {
            struct sockaddr_in c_addr;
            socklen_t c_len = sizeof(c_addr);
            new_socket = accept(server_fd, (struct sockaddr *)&c_addr, &c_len);
            if (new_socket >= 0) {
                server_log("New connection from %s:%d", inet_ntoa(c_addr.sin_addr), ntohs(c_addr.sin_port));
                for (int i = 0; i < 30; i++) {
                    if (client_sockets[i] == 0) {
                        client_sockets[i] = new_socket;
                        break;
                    }
                }
            }
        }

        for (int i = 0; i < 30; i++) {
            int sd = client_sockets[i];
            if (sd > 0 && FD_ISSET(sd, &readfds)) {
                NetPacket pkt;
                int valread = recv(sd, &pkt, sizeof(NetPacket), 0);
                if (valread == 0) {
                    handle_client_disconnect(sd);
                    close(sd);
                    client_sockets[i] = 0;
                } else if (valread == sizeof(NetPacket)) {
                    switch(pkt.type) {
                        case PKT_C2S_JOIN: handle_client_join(sd, &pkt.payload.join); break;
                        case PKT_C2S_ACTION: handle_client_action(sd, &pkt.payload.action); break;
                        case PKT_C2S_QUIT: handle_client_disconnect(sd); break;
                        case PKT_C2S_LIST_ROOMS: handle_client_list_rooms(sd); break;
                        case PKT_C2S_WIN: handle_client_win(sd); break;
                        case PKT_C2S_HINT: handle_client_hint(sd); break;
                        case PKT_C2S_EMOTE: handle_client_emote(sd, &pkt.payload.emote); break;
                        case PKT_C2S_READY: handle_client_ready(sd); break;
                        case PKT_C2S_START: handle_client_start(sd); break;
                        case PKT_C2S_ITEM: handle_client_item(sd, &pkt.payload.item); break;
                        case PKT_C2S_GET_LADDER: handle_client_get_ladder(sd, &pkt.payload.ladder_req); break;
                        case PKT_C2S_UPDATE_LADDER: update_server_global_ladder(pkt.payload.ladder_entry); break;
                        case PKT_C2S_SYNC_PROFILE: handle_client_sync_profile(sd, &pkt.payload.profile_data); break;
                        case PKT_C2S_SYNC_LADDER_BATCH: handle_client_sync_ladder_batch(sd, &pkt.payload.ladder_batch); break;
                        default: break;
                    }
                }
            }
        }

        render_dashboard(rooms, MAX_ROOMS, port);
    }

    cleanup_server_ui();
    for (int i = 0; i < 30; i++) if (client_sockets[i] > 0) close(client_sockets[i]);
    close(server_fd);
    close(udp_fd);
    return 0;
}
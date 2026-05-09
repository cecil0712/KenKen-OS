#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <ncurses.h>
#include <stdbool.h>
#include "kenken.h"

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#pragma comment(lib, "winmm.lib")
#endif

#define LOCAL_SAVE_FILE "kenken_resume.dat"

// Globals & Music Control
float global_bgm_volume = 1.0;
int global_enable_animations = 1;
int g_flash_r = -1;
int g_flash_c = -1;
int g_combo_count = 0;
time_t g_last_correct_time = 0;
time_t g_ink_end_time = 0;

const char* track_names[] = {
    "None (Muted)", "Super Mario (Platformer)", "Tetris Theme (Puzzle Focus)",
    "Minecraft Sweden (Chill)", "Mega Man 2 (Speedrun)", "Zelda Overworld (Adventure)"
};

void stop_background_music() {
#ifdef _WIN32
    mciSendStringA("stop bgm", NULL, 0, NULL);
    mciSendStringA("close bgm", NULL, 0, NULL);
#elif __APPLE__
    system("killall afplay 2>/dev/null");
#elif __linux__
    system("killall aplay 2>/dev/null");
#endif
}

void play_background_music(int track_number, float volume) {
    stop_background_music();
    if (track_number < 1 || track_number > 5) return;
#ifdef __APPLE__
    char command[512];
    if (track_number == 3) volume *= 2.5;
    snprintf(command, sizeof(command), "sh -c 'while true; do afplay -v %.1f \"music/bgm%d.mp3\" || break; done' >/dev/null 2>&1 &", volume, track_number);
    system(command);
#endif
}

void play_victory_music(int track_number) {
    stop_background_music();
    if (track_number < 1 || track_number > 5) return;
#ifdef __APPLE__
    char command[512];
    float volume = 1.0;
    if (track_number == 3) volume = 2.5;
    snprintf(command, sizeof(command), "sh -c 'afplay -v %.1f -t 7 \"music/victory%d.mp3\" >/dev/null 2>&1 &' ", volume, track_number);
    system(command);
#endif
}

// ==========================================
// Input Handlers
// ==========================================
int handle_input(int size, int *cur_r, int *cur_c) {
    int ch = getch(); if (ch == ERR) return INPUT_NONE;
    if (ch == 'w' || ch == 'W' || ch == KEY_UP) { if (*cur_r > 0) (*cur_r)--; return INPUT_MOVE; }
    if (ch == 's' || ch == 'S' || ch == KEY_DOWN) { if (*cur_r < size - 1) (*cur_r)++; return INPUT_MOVE; }
    if (ch == 'a' || ch == 'A' || ch == KEY_LEFT) { if (*cur_c > 0) (*cur_c)--; return INPUT_MOVE; }
    if (ch == 'd' || ch == 'D' || ch == KEY_RIGHT) { if (*cur_c < size - 1) (*cur_c)++; return INPUT_MOVE; }
    if (ch >= '1' && ch <= (size + '0')) return ch - '0';
    if (ch == '0' || ch == ' ' || ch == KEY_BACKSPACE || ch == 127) return 0;
    if (ch == 'h' || ch == 'H') return INPUT_HINT;
    if (ch == 'q' || ch == 'Q') return INPUT_QUIT;
    return INPUT_NONE;
}

// Base Client UI & Utilities
void free_grid(int **grid, int size) {
    if (!grid) return;
    for (int i = 0; i < size; i++) if (grid[i]) free(grid[i]);
    free(grid);
}

void free_cages(Cages *cages, int num_cages) {
    if (!cages) return;
    for (int i = 0; i < num_cages; i++) {
        if (cages[i].coordinates) {
            for (int j = 0; j < cages[i].n; j++) free(cages[i].coordinates[j]);
            free(cages[i].coordinates);
        }
    }
    free(cages);
}

typedef struct { int r, c, old_v, new_v; } UndoNode;
UndoNode undo_stack[1000];
int undo_ptr = 0;

void push_undo(int r, int c, int old_v, int new_v) {
    if (undo_ptr < 1000) undo_stack[undo_ptr++] = (UndoNode){r, c, old_v, new_v};
}

void trigger_glitch_transition() {
    if (!global_enable_animations) return;
    int max_y, max_x;
    getmaxyx(stdscr, max_y, max_x);
    for (int i = 0; i < 6; i++) {
        for (int j = 0; j < 30; j++) {
            int r_y = rand() % max_y, r_x = rand() % max_x;
            char c = 33 + rand() % 94;
            int color = (rand() % 2 == 0) ? CP_RED : CP_CYAN;
            attron(COLOR_PAIR(color) | A_BOLD); mvprintw(r_y, r_x, "%c", c); attroff(COLOR_PAIR(color) | A_BOLD);
        }
        refresh(); napms(30);
    }
    clear();
}

void animate_board_reveal(int size, int num_cages, Cages *cages) {
    if (!global_enable_animations) return; clear();
    int cage_map[size][size];
    for (int i=0; i<size; i++) for(int j=0; j<size; j++) cage_map[i][j] = -1;
    for (int i = 0; i < num_cages; i++) { for (int j = 0; j < cages[i].n; j++) cage_map[cages[i].coordinates[j][0]][cages[i].coordinates[j][1]] = i; }

    attron(COLOR_PAIR(CP_CYAN) | A_BOLD | A_BLINK); printw("\n   === DECRYPTING MATRIX DATA ===\n\n"); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD | A_BLINK);
    refresh(); napms(200);

    int start_y = 3;
    for (int r = 0; r < size; r++) {
        mvprintw(start_y + r*4, 3, "");
        for (int c = 0; c < size; c++) { printw("+"); if (r == 0 || cage_map[r][c] != cage_map[r-1][c]) printw("-------"); else printw("       "); }
        printw("+\n");
        for (int line = 0; line < 3; line++) {
            mvprintw(start_y + r*4 + 1 + line, 3, "");
            for (int c = 0; c < size; c++) { if (c == 0 || cage_map[r][c] != cage_map[r][c-1]) printw("|"); else printw(" "); printw("       "); }
            printw("|\n");
        }
    }
    mvprintw(start_y + size*4, 3, "");
    for (int c = 0; c < size; c++) printw("+-------"); printw("+\n");

    for (int frame = 0; frame < 8; frame++) {
        for (int r = 0; r < size; r++) {
            for (int c = 0; c < size; c++) {
                char random_c = 33 + rand() % 15;
                attron(COLOR_PAIR(CP_GREEN) | A_BOLD); mvprintw(start_y + r*4 + 1 + (rand()%3), 3 + 1 + c*8 + (rand()%7), "%c", random_c); attroff(COLOR_PAIR(CP_GREEN) | A_BOLD);
            }
        }
        refresh(); napms(40);
    }
    clear();
}

void display_countdown_animation() {
    if (!global_enable_animations) return;
    const char* count_art[4][5] = {
        { "  ____   ___  _ ", " / ___| / _ \\| |", "| |  _ | | | | |", "| |_| || |_| |_|", " \\____| \\___/(_)" },
        { " __ ", "/_ |", " | |", " | |", " |_|" },
        { " _____ ", "|___  |", "   / / ", "  / /_ ", " |____|" },
        { " _____ ", "|___ / ", "  |_ \\ ", " ___) |", "|____/ " }
    };

    for (int i = 3; i >= 0; i--) {
        clear();
        int color = (i == 0) ? CP_GREEN : (i == 1) ? CP_RED : CP_YELLOW;
        int offset_x = (i == 0 && global_enable_animations) ? (rand() % 3) - 1 : 0;
        int offset_y = (i == 0 && global_enable_animations) ? (rand() % 3) - 1 : 0;
        attron(COLOR_PAIR(color) | A_BOLD | (i == 0 ? A_BLINK : 0));
        for (int line = 0; line < 5; line++) mvprintw(LINES/2 - 2 + line + offset_y, COLS/2 - 8 + offset_x, "%s", count_art[i][line]);
        attroff(COLOR_PAIR(color) | A_BOLD | (i == 0 ? A_BLINK : 0)); refresh();
        if (i > 0) napms(1000);
        else { napms(150); clear(); attron(COLOR_PAIR(color) | A_BOLD); for (int line = 0; line < 5; line++) mvprintw(LINES/2 - 2 + line, COLS/2 - 8, "%s", count_art[i][line]); attroff(COLOR_PAIR(color) | A_BOLD); refresh(); napms(600); }
    }
    clear();
}

static void draw_progress_bar(int y, int x, const char *label, int percentage, int color_pair) {
    if (percentage < 0) return;
    attron(COLOR_PAIR(color_pair) | A_BOLD); mvprintw(y, x, "%s: [", label); int bar_width = 20; int filled = (percentage * bar_width) / 100;
    for (int i = 0; i < bar_width; i++) {
        if (i < filled) { attron(COLOR_PAIR(6) | A_BOLD); printw("-"); attroff(COLOR_PAIR(6) | A_BOLD); attron(COLOR_PAIR(color_pair) | A_BOLD); }
        else { attron(COLOR_PAIR(4) | A_BOLD); printw("-"); attroff(COLOR_PAIR(4) | A_BOLD); attron(COLOR_PAIR(color_pair) | A_BOLD); }
    }
    printw("] %d%%", percentage); attroff(COLOR_PAIR(color_pair) | A_BOLD);
}

// Danmaku & Emotes
typedef struct { char text[16]; float x, y; float speed; bool is_active; } FlyingDanmaku;
#define MAX_DANMAKU 10
FlyingDanmaku danmaku_pool[MAX_DANMAKU];
bool show_emote_menu = false;

void add_danmaku_to_opponent(const char* text, int size) {
    for (int i = 0; i < MAX_DANMAKU; i++) {
        if (!danmaku_pool[i].is_active) {
            strncpy(danmaku_pool[i].text, text, 15); danmaku_pool[i].text[15] = '\0';
            danmaku_pool[i].x = COLS - 1; danmaku_pool[i].y = 4 + (rand() % 10);
            danmaku_pool[i].speed = 1.0f + ((float)rand() / (float)RAND_MAX) * 1.5f;
            danmaku_pool[i].is_active = true; return;
        }
    }
}
void update_danmaku() {
    for (int i = 0; i < MAX_DANMAKU; i++) {
        if (danmaku_pool[i].is_active) {
            danmaku_pool[i].x -= danmaku_pool[i].speed;
            if (danmaku_pool[i].x < -(int)strlen(danmaku_pool[i].text)) danmaku_pool[i].is_active = false;
        }
    }
}
void draw_all_flying_danmaku() {
    for (int i = 0; i < MAX_DANMAKU; i++) {
        if (danmaku_pool[i].is_active) {
            int d_y = (int)danmaku_pool[i].y; int d_x = (int)danmaku_pool[i].x;
            if (d_y >= 0 && d_y < LINES && d_x >= 0 && d_x < COLS) {
                attron(COLOR_PAIR(CP_YELLOW) | A_BOLD);
                int len = strlen(danmaku_pool[i].text);
                for (int c = 0; c < len; c++) if (d_x + c >= 0 && d_x + c < COLS) mvaddch(d_y, d_x + c, danmaku_pool[i].text[c]);
                attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD);
            }
        }
    }
}
void draw_emote_selection_menu(int cursor) {
    int h = 7, w = 24, y = (LINES - h) / 2, x = (COLS - w) / 2;
    attron(COLOR_PAIR(CP_CYAN) | A_BOLD); mvaddch(y, x, ACS_ULCORNER); mvhline(y, x + 1, ACS_HLINE, w - 2); mvaddch(y, x + w - 1, ACS_URCORNER);
    for(int i = 1; i < h - 1; i++) { mvaddch(y + i, x, ACS_VLINE); for(int j = 1; j < w - 1; j++) mvaddch(y + i, x + j, ' '); mvaddch(y + i, x + w - 1, ACS_VLINE); }
    mvaddch(y + h - 1, x, ACS_LLCORNER); mvhline(y + h - 1, x + 1, ACS_HLINE, w - 2); mvaddch(y + h - 1, x + w - 1, ACS_LRCORNER); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD);
    attron(A_REVERSE); mvprintw(y + 1, x + (w - 12) / 2, " SEND EMOTE "); attroff(A_REVERSE);
    const char* opts[] = { "(T_T) Cry", "(o_o) Angry", "(^_^) Smile" };
    for(int i = 0; i < 3; i++) {
        if(i == cursor) { attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); mvprintw(y + 3 + i, x + 3, "> %s", opts[i]); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD); }
        else { attron(COLOR_PAIR(CP_WHITE)); mvprintw(y + 3 + i, x + 3, "  %s", opts[i]); attroff(COLOR_PAIR(CP_WHITE)); }
    }
}

// Multiplayer Lobbies and Display
int display_and_select_room(RoomEntry rooms[], int room_count) {
    int cursor = 0;
    while(1) {
        clear();
        attron(COLOR_PAIR(5) | A_BOLD); mvprintw(2, 10, "==========================================================="); mvprintw(3, 10, "               [ MULTIPLAYER MATCHMAKING ]                 "); mvprintw(4, 10, "==========================================================="); attroff(COLOR_PAIR(5) | A_BOLD);
        attron(COLOR_PAIR(1) | A_BOLD); mvprintw(6, 10, "  ID  |   MODE   |  SIZE  |  DIFF  | PLAYERS |   STATUS  "); mvprintw(7, 10, "-----------------------------------------------------------"); attroff(COLOR_PAIR(1) | A_BOLD);
        if (room_count == 0) { attron(COLOR_PAIR(4) | A_BOLD); mvprintw(9, 10, "    No active rooms available right now. Be the first!     "); attroff(COLOR_PAIR(4) | A_BOLD); }
        else {
            for (int i = 0; i < room_count; i++) {
                int y = 9 + i; int is_selected = (cursor == i);
                const char* diff_str = (rooms[i].diff == 1) ? "EASY" : (rooms[i].diff == 2) ? "NORMAL" : "HARD";
                int diff_color = (rooms[i].diff == 1) ? 6 : (rooms[i].diff == 2) ? 2 : 9;
                if (is_selected) {
                    attron(COLOR_PAIR(7) | A_BOLD); mvprintw(y, 10, "> %02d  |   %-6s |  %dx%d   |        |   %d/%d   | Waiting <", rooms[i].room_id + 1, rooms[i].mode == MODE_COOP ? "COOP" : "1V1", rooms[i].size, rooms[i].size, rooms[i].current_players, rooms[i].max_players); attroff(COLOR_PAIR(7) | A_BOLD);
                    attron(COLOR_PAIR(diff_color) | A_BOLD | A_REVERSE); mvprintw(y, 38, "%-6s", diff_str); attroff(COLOR_PAIR(diff_color) | A_BOLD | A_REVERSE);
                } else {
                    attron(COLOR_PAIR(4) | A_BOLD); mvprintw(y, 10, "  %02d  |   %-6s |  %dx%d   |        |   %d/%d   | Waiting  ", rooms[i].room_id + 1, rooms[i].mode == MODE_COOP ? "COOP" : "1V1", rooms[i].size, rooms[i].size, rooms[i].current_players, rooms[i].max_players); attroff(COLOR_PAIR(4) | A_BOLD);
                    attron(COLOR_PAIR(diff_color) | A_BOLD); mvprintw(y, 38, "%-6s", diff_str); attroff(COLOR_PAIR(diff_color) | A_BOLD);
                }
            }
        }
        int btn_y = 9 + (room_count > 0 ? room_count + 2 : 3);
        if (cursor == room_count) { attron(COLOR_PAIR(2) | A_BOLD | A_BLINK); mvprintw(btn_y, 25, ">>> [ CREATE NEW ROOM ] <<<"); attroff(COLOR_PAIR(2) | A_BOLD | A_BLINK); }
        else { attron(COLOR_PAIR(6) | A_BOLD); mvprintw(btn_y, 25, "    [ CREATE NEW ROOM ]    "); attroff(COLOR_PAIR(6) | A_BOLD); }
        attron(COLOR_PAIR(4)); mvprintw(btn_y + 3, 10, "  [W/S] Navigate | [Enter] Select | [R] Refresh | [Q] Exit"); attroff(COLOR_PAIR(4)); refresh();

        int ch = getch();
        if (ch == 'w' || ch == 'W' || ch == KEY_UP) { cursor = (cursor > 0) ? cursor - 1 : room_count; }
        else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) { cursor = (cursor < room_count) ? cursor + 1 : 0; }
        else if (ch == 'q' || ch == 'Q') return -1;
        else if (ch == 'r' || ch == 'R') return -3;
        else if (ch == '\n' || ch == '\r') { if (cursor == room_count) return -2; else return rooms[cursor].room_id; }
    }
}

void display_waiting_lobby(int my_id, int player_count, int max_p, GameMode mode, time_t start_wait_time, PlayerInfo players[]) {
    clear(); int elapsed = (int)difftime(time(NULL), start_wait_time); int center_x = COLS / 2;
    if (mode == MODE_1V1) {
        attron(COLOR_PAIR(3) | A_BOLD); mvprintw(2, center_x - 15, "==== BATTLE STAGE: 1V1 DUEL ===="); attroff(COLOR_PAIR(3) | A_BOLD);
        char p1_name[32]; if(players[0].name[0] == '\0') strcpy(p1_name, "PLAYER 1"); else strcpy(p1_name, players[0].name);
        attron(COLOR_PAIR(1) | A_BOLD); mvprintw(6, center_x - 25, "[ %s ]", p1_name); mvprintw(7, center_x - 25, "STATUS: HOST"); attroff(COLOR_PAIR(1) | A_BOLD);
        attron(COLOR_PAIR(9) | A_BOLD | A_BLINK); mvprintw(6, center_x - 2, " VS "); attroff(COLOR_PAIR(9) | A_BOLD | A_BLINK);
        if (player_count >= 2) {
            char p2_name[32]; if(players[1].name[0] == '\0') strcpy(p2_name, "PLAYER 2"); else strcpy(p2_name, players[1].name);
            attron(COLOR_PAIR(2) | A_BOLD); mvprintw(6, center_x + 12, "[ %s ]", p2_name); mvprintw(7, center_x + 12, "STATUS: %s", (players[1].is_ready ? "READY!" : "WAITING")); attroff(COLOR_PAIR(2) | A_BOLD);
        } else { attron(COLOR_PAIR(4) | A_DIM); mvprintw(6, center_x + 12, "[ CHALLENGER ]"); mvprintw(7, center_x + 12, "SEARCHING..."); attroff(COLOR_PAIR(4) | A_DIM); }
    } else {
        attron(COLOR_PAIR(5) | A_BOLD); mvprintw(2, center_x - 15, "==== MISSION LOBBY: COOP ===="); attroff(COLOR_PAIR(5) | A_BOLD);
        for (int i = 0; i < max_p; i++) {
            int y = 5 + i * 3;
            if (i < player_count) {
                int color = (players[i].player_id == my_id) ? 7 : 4; attron(COLOR_PAIR(color) | A_BOLD);
                char d_name[32]; if (players[i].name[0] == '\0') strcpy(d_name, "UNKNOWN"); else strcpy(d_name, players[i].name);
                if (i == 0) { mvprintw(y, center_x - 17, "PLAYER %d: [ %-10.10s ] - HOST", i + 1, d_name); }
                else { mvprintw(y, center_x - 17, "PLAYER %d: [ %-10.10s ] - %s", i + 1, d_name, (players[i].is_ready ? "READY!" : "WAITING")); }
                attroff(COLOR_PAIR(color) | A_BOLD);
            } else { attron(COLOR_PAIR(6) | A_BLINK); mvprintw(y, center_x - 17, "PLAYER %d: [ INSERT COIN ]", i + 1); attroff(COLOR_PAIR(6) | A_BLINK); }
        }
    }
    attron(COLOR_PAIR(2)); mvprintw(LINES - 5, center_x - 15, "ELAPSED TIME: %02d:%02d", elapsed / 60, elapsed % 60);
    if (my_id == 1) {
        int all_ready = 1; for(int i=1; i<player_count; i++) if(!players[i].is_ready) all_ready = 0;
        if (player_count < max_p) { attron(COLOR_PAIR(CP_YELLOW)); mvprintw(LINES - 3, center_x - 18, ">> WAITING FOR PLAYERS TO JOIN... <<"); attroff(COLOR_PAIR(CP_YELLOW)); }
        else if (!all_ready) { attron(COLOR_PAIR(CP_RED) | A_BLINK); mvprintw(LINES - 3, center_x - 18, ">> WAITING FOR ALL PLAYERS TO READY <<"); attroff(COLOR_PAIR(CP_RED) | A_BLINK); }
        else { attron(COLOR_PAIR(CP_GREEN) | A_BOLD | A_BLINK); mvprintw(LINES - 3, center_x - 15, ">> ALL READY! PRESS [S] TO START! <<"); attroff(COLOR_PAIR(CP_GREEN) | A_BOLD | A_BLINK); }
    } else {
        if (!players[my_id-1].is_ready) { attron(COLOR_PAIR(CP_RED) | A_BOLD | A_BLINK); mvprintw(LINES - 3, center_x - 12, ">> PRESS [R] TO READY! <<"); attroff(COLOR_PAIR(CP_RED) | A_BOLD | A_BLINK); }
        else { attron(COLOR_PAIR(CP_GREEN)); mvprintw(LINES - 3, center_x - 15, ">> READY! WAITING FOR HOST... <<"); attroff(COLOR_PAIR(CP_GREEN)); }
    }
    attron(COLOR_PAIR(9)); mvprintw(LINES - 2, center_x - 10, "[ C ] TO LEAVE LOBBY"); attroff(COLOR_PAIR(9)); attroff(COLOR_PAIR(2)); refresh();
}

void display_multiplayer_result(int winner_id, int my_id, int elapsed_time, int my_progress, int opp_progress, GameMode mode) {
    clear();
    const char* victory_art[] = { " __   __ ___  ___  ___  ___   ___ __   __", " \\ \\ / /|_ _|/ __||_ _|/ _ \\ | _ \\\\ \\ / /", "  \\ V /  | || (__  | || (_) ||   / \\ V / ", "   |_|  |___|\\___| |_| \\___/ |_|_\\  |_|  " };
    const char* defeat_art[] = { " ___  ___  ___  ___   _  _____ ", "|   \\| __|| __|| __| /_\\|_   _|", "| |) | _| | _| | _| / _ \\ | |  ", "|___/|___||_|  |___/_/ \\_\\|_|  " };
    if (winner_id == -2) { attron(COLOR_PAIR(9) | A_BOLD); mvprintw(8, 20, "YOU ABANDONED THE MATCH."); attroff(COLOR_PAIR(9) | A_BOLD); }
    else if (winner_id == -1) { attron(COLOR_PAIR(9) | A_BOLD); if (mode == MODE_COOP) mvprintw(8, 15, "A PLAYER LEFT THE GAME! ROOM CLOSED."); else mvprintw(8, 15, "OPPONENT DISCONNECTED! ROOM CLOSED."); attroff(COLOR_PAIR(9) | A_BOLD); }
    else if (winner_id == 0 || winner_id == my_id) { attron(COLOR_PAIR(2) | A_BOLD); for(int i=0; i<4; i++) mvprintw(3 + i, 15, "%s", victory_art[i]); if (winner_id == 0) mvprintw(8, 26, "[ COOP VICTORY ]"); attroff(COLOR_PAIR(2) | A_BOLD); }
    else { attron(COLOR_PAIR(9) | A_BOLD); for(int i=0; i<4; i++) mvprintw(3 + i, 18, "%s", defeat_art[i]); attroff(COLOR_PAIR(9) | A_BOLD); }
    attron(COLOR_PAIR(4) | A_BOLD); mvprintw(10, 28, "Time: %02d:%02d", elapsed_time/60, elapsed_time%60); attroff(COLOR_PAIR(4) | A_BOLD);
    if (mode == MODE_COOP) draw_progress_bar(13, 20, "TEAM FINAL PROGRESS", my_progress, 6); else draw_progress_bar(13, 20, "OPPONENT PROGRESS  ", opp_progress, (winner_id != my_id && winner_id > 0 ? 6 : 4));
    if (mode == MODE_1V1 && winner_id > 0 && winner_id != my_id) { attron(COLOR_PAIR(1) | A_BOLD | A_BLINK); mvprintw(19, 13, "\"Failure is the mother of success! Keep going!\""); attroff(COLOR_PAIR(1) | A_BOLD | A_BLINK); }
    mvprintw(21, 24, "Press any key to return..."); refresh(); getch();
}

// Board Renderers
void display_board_multi(int size, int **puzzle, int num_cages, Cages *cages, int cur_r, int cur_c, int hints_left, int **replay_map, int p1_p, int p2_p, int **draft_map, int is_draft_mode, int elapsed_time) {
    clear();
    int is_endless = (p1_p == -2); int is_fog = (p1_p == -3); int is_tutorial = (p1_p == -4);
    int cage_map[size][size]; for (int i=0; i<size; i++) for(int j=0; j<size; j++) cage_map[i][j] = -1;
    for (int i = 0; i < num_cages; i++) for (int j = 0; j < cages[i].n; j++) cage_map[cages[i].coordinates[j][0]][cages[i].coordinates[j][1]] = i;

    char labels[size][size][15]; for (int i = 0; i < size; i++) for (int j = 0; j < size; j++) strcpy(labels[i][j], "");
    for (int i = 0; i < num_cages; i++) {
        int r = cages[i].coordinates[0][0], c = cages[i].coordinates[0][1];
        if (cages[i].operator == '.' || cages[i].operator == ' ') sprintf(labels[r][c], "%d", cages[i].target);
        else sprintf(labels[r][c], "%d%c", cages[i].target, cages[i].operator);
    }

    attron(COLOR_PAIR(CP_CYAN) | A_BOLD);
    if (is_endless) printw("\n   === [ EXTREME ] ENDLESS SURVIVAL ===\n"); else if (is_fog) printw("\n   === [ TACTICAL ] FOG OF WAR ===\n"); else if (is_tutorial) printw("\n   === [ SYSTEM ] HOLO-TUTORIAL ===\n"); else printw("\n   === KENKEN %dx%d EXPLORER ===\n", size, size);
    attroff(COLOR_PAIR(CP_CYAN) | A_BOLD);

    if (is_endless) { attron(COLOR_PAIR(CP_RED) | A_BOLD | A_BLINK); printw("   >>> TIME LEFT: %02d:%02d <<<\n", elapsed_time / 60, elapsed_time % 60); attroff(COLOR_PAIR(CP_RED) | A_BOLD | A_BLINK); }
    else if (elapsed_time >= 0) { attron(COLOR_PAIR(CP_GREEN) | A_BOLD); printw("   Play Time: %02d:%02d\n", elapsed_time / 60, elapsed_time % 60); attroff(COLOR_PAIR(CP_GREEN) | A_BOLD); }

    if (g_combo_count >= 2 && difftime(time(NULL), g_last_correct_time) <= 6) { int blink = (g_combo_count >= 4) ? A_BLINK : 0; attron(COLOR_PAIR(CP_YELLOW) | A_BOLD | blink); mvprintw(2, 35, "[ COMBO x%d! ]", g_combo_count); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD | blink); }

    attron(COLOR_PAIR(CP_WHITE)); printw("   WASD: Move | 1-%d: Fill | 0/Spc: Erase | C: Clear | H: Hint(%d) | Q: Quit\n", size, hints_left); attroff(COLOR_PAIR(CP_WHITE));
    if (is_draft_mode) { attron(COLOR_PAIR(CP_RED) | A_BOLD | A_BLINK); printw("   [ DRAFT MODE ACTIVE ]\n"); attroff(COLOR_PAIR(CP_RED) | A_BOLD | A_BLINK); } else printw("\n");

    int border_color = CP_WHITE; if (global_enable_animations && !is_fog) border_color = (elapsed_time % 2 == 0) ? CP_CYAN : CP_BLUE; else if (is_fog) border_color = CP_WHITE;
    int start_y = (p1_p >= 0 || is_draft_mode) ? 6 : 5;

    for (int r = 0; r < size; r++) {
        mvprintw(start_y + r*4, 3, "");
        for (int c = 0; c < size; c++) {
            attron(COLOR_PAIR(border_color) | A_BOLD); printw("+"); attroff(COLOR_PAIR(border_color) | A_BOLD);
            if (r == 0 || cage_map[r][c] != cage_map[r-1][c]) { attron(COLOR_PAIR(border_color) | A_BOLD); printw("-------"); attroff(COLOR_PAIR(border_color) | A_BOLD); } else printw("       ");
        }
        attron(COLOR_PAIR(border_color) | A_BOLD); printw("+\n"); attroff(COLOR_PAIR(border_color) | A_BOLD);

        for (int line = 0; line < 3; line++) {
            mvprintw(start_y + r*4 + 1 + line, 3, "");
            for (int c = 0; c < size; c++) {
                if (c == 0 || cage_map[r][c] != cage_map[r][c-1]) { attron(COLOR_PAIR(border_color) | A_BOLD); printw("|"); attroff(COLOR_PAIR(border_color) | A_BOLD); } else printw(" ");
                int visible = 1; if (is_fog && cur_r >= 0 && cur_c >= 0) { if (abs(r - cur_r) + abs(c - cur_c) > 2) visible = 0; }
                int is_highlight = (r == cur_r && c == cur_c); int is_flashing = (r == g_flash_r && c == g_flash_c && global_enable_animations); int is_replay = (replay_map != NULL && replay_map[r][c] == 1);
                int bg_pair = CP_MAGENTA; int bg_attr = 0;
                if (is_flashing) { bg_pair = 4; bg_attr = A_REVERSE | A_BOLD; } else if (is_highlight) { bg_pair = CP_CURSOR; bg_attr = 0; } else if (is_replay) { bg_pair = CP_REPLAY; bg_attr = A_BOLD; }

                attron(COLOR_PAIR(bg_pair) | bg_attr);
                if (!visible) {
                    if (line == 1) { attron(COLOR_PAIR(CP_WHITE) | A_DIM); printw("   ?   "); attroff(COLOR_PAIR(CP_WHITE) | A_DIM); } else { printw("       "); }
                } else {
                    if (line == 0) {
                        char lbl[15]; strcpy(lbl, labels[r][c]); int llen = strlen(lbl); char op = '\0';
                        if (llen > 0 && (lbl[llen-1]=='+' || lbl[llen-1]=='-' || lbl[llen-1]=='*' || lbl[llen-1]=='/')) { op = lbl[llen-1]; lbl[llen-1] = '\0'; llen--; }
                        printw(" ");
                        if (!is_highlight && !is_flashing && !is_replay) { attroff(COLOR_PAIR(bg_pair)|bg_attr); attron(COLOR_PAIR(CP_MAGENTA) | A_NORMAL); }
                        printw("%s", lbl);
                        if (!is_highlight && !is_flashing && !is_replay) { attroff(COLOR_PAIR(CP_MAGENTA) | A_NORMAL); attron(COLOR_PAIR(bg_pair)|bg_attr); }
                        if (op != '\0') {
                            if (!is_highlight && !is_flashing && !is_replay) { attroff(COLOR_PAIR(bg_pair)|bg_attr); attron(COLOR_PAIR(CP_CYAN) | A_BOLD); }
                            printw("%c", op);
                            if (!is_highlight && !is_flashing && !is_replay) { attroff(COLOR_PAIR(CP_CYAN) | A_BOLD); attron(COLOR_PAIR(bg_pair)|bg_attr); }
                            llen++;
                        }
                        for (int k = llen; k < 6; k++) printw(" ");
                    }
                    else if (line == 1) {
                        printw("   ");
                        if (puzzle[r][c] == 0) printw(" ");
                        else {
                            if (!is_highlight && !is_flashing && !is_replay) { attroff(COLOR_PAIR(bg_pair)|bg_attr); attron(COLOR_PAIR(CP_GREEN) | A_BOLD); }
                            printw("%d", puzzle[r][c]);
                            if (!is_highlight && !is_flashing && !is_replay) { attroff(COLOR_PAIR(CP_GREEN) | A_BOLD); attron(COLOR_PAIR(bg_pair)|bg_attr); }
                        }
                        printw("   ");
                    }
                    else if (line == 2) {
                        if (puzzle[r][c] == 0 && draft_map != NULL && draft_map[r][c] > 0) {
                            if (!is_highlight && !is_flashing && !is_replay) { attroff(COLOR_PAIR(bg_pair)|bg_attr); attron(COLOR_PAIR(CP_YELLOW)); }
                            int count = 0; char d_str[8] = "";
                            for(int v=1; v<=size && count<3; v++) { if (draft_map[r][c] & (1 << v)) { char temp[3]; sprintf(temp, "%d ", v); strcat(d_str, temp); count++; } }
                            int pad = 6 - strlen(d_str); if (pad < 0) pad = 0; printw(" %s%*s", d_str, pad, "");
                            if (!is_highlight && !is_flashing && !is_replay) { attroff(COLOR_PAIR(CP_YELLOW)); attron(COLOR_PAIR(bg_pair)|bg_attr); }
                        } else printw("       ");
                    }
                }
                attroff(COLOR_PAIR(bg_pair) | bg_attr);
            }
            attron(COLOR_PAIR(border_color) | A_BOLD); printw("|\n"); attroff(COLOR_PAIR(border_color) | A_BOLD);
        }
    }
    mvprintw(start_y + size*4, 3, "");
    for (int c = 0; c < size; c++) { attron(COLOR_PAIR(border_color) | A_BOLD); printw("+-------"); attroff(COLOR_PAIR(border_color) | A_BOLD); }
    attron(COLOR_PAIR(border_color) | A_BOLD); printw("+\n"); attroff(COLOR_PAIR(border_color) | A_BOLD); refresh();
}

void display_multiplayer_board(int size, int **puzzle, int num_cages, Cages *cages, int cur_r, int cur_c, int hints_left, int p1_p, int p2_p, int my_id, int max_players, int is_victory, int current_time, PlayerInfo players[]) {
    clear(); attron(COLOR_PAIR(1) | A_BOLD); mvprintw(1, 3, "=== MULTIPLAYER COOP: %s ===", players[my_id-1].name); attroff(COLOR_PAIR(1) | A_BOLD);
    attron(COLOR_PAIR(4) | A_BOLD); mvprintw(2, 3, "Time: %02d:%02d | Hints: %d | USER: %s", current_time/60, current_time%60, hints_left, players[my_id-1].name); attroff(COLOR_PAIR(4) | A_BOLD);

    int cage_map[size][size]; memset(cage_map, -1, sizeof(cage_map));
    for (int i = 0; i < num_cages; i++) for (int j = 0; j < cages[i].n; j++) cage_map[cages[i].coordinates[j][0]][cages[i].coordinates[j][1]] = i;

    char labels[size][size][15]; for (int i = 0; i < size; i++) for (int j = 0; j < size; j++) strcpy(labels[i][j], "");
    for (int i = 0; i < num_cages; i++) {
        int r = cages[i].coordinates[0][0], c = cages[i].coordinates[0][1];
        if (cages[i].operator == '.' || cages[i].operator == ' ') sprintf(labels[r][c], "%d", cages[i].target);
        else sprintf(labels[r][c], "%d%c", cages[i].target, cages[i].operator);
    }
    int border_color = CP_WHITE; if (global_enable_animations) border_color = (current_time % 2 == 0) ? CP_CYAN : CP_BLUE; int start_y = 4;

    for (int r = 0; r < size; r++) {
        mvprintw(start_y + r*4, 3, "");
        for (int c = 0; c < size; c++) {
            attron(COLOR_PAIR(border_color) | A_BOLD); printw("+"); attroff(COLOR_PAIR(border_color) | A_BOLD);
            if (r == 0 || cage_map[r][c] != cage_map[r-1][c]) { attron(COLOR_PAIR(border_color) | A_BOLD); printw("-------"); attroff(COLOR_PAIR(border_color) | A_BOLD); } else printw("       ");
        }
        attron(COLOR_PAIR(border_color) | A_BOLD); printw("+\n"); attroff(COLOR_PAIR(border_color) | A_BOLD);

        for (int line = 0; line < 3; line++) {
            mvprintw(start_y + r*4 + 1 + line, 3, "");
            for (int c = 0; c < size; c++) {
                if (c == 0 || cage_map[r][c] != cage_map[r][c-1]) { attron(COLOR_PAIR(border_color) | A_BOLD); printw("|"); attroff(COLOR_PAIR(border_color) | A_BOLD); } else printw(" ");
                int current_cage = cage_map[r][c]; int owner_id = (current_cage % max_players) + 1;
                int is_my_zone = (owner_id == my_id); int is_highlight = (r == cur_r && c == cur_c); int is_flashing = (r == g_flash_r && c == g_flash_c && global_enable_animations);
                int bg_pair = CP_WHITE; int bg_attr = 0;
                if (is_victory) { bg_pair = 6; bg_attr = A_REVERSE | A_BOLD; } else if (is_flashing) { bg_pair = 4; bg_attr = A_REVERSE | A_BOLD; } else if (is_highlight) { bg_pair = 7; bg_attr = 0; }

                attron(COLOR_PAIR(bg_pair) | bg_attr);
                if (line == 0) {
                    char lbl[15]; strcpy(lbl, labels[r][c]); int llen = strlen(lbl); char op = '\0';
                    if (llen > 0 && (lbl[llen-1]=='+' || lbl[llen-1]=='-' || lbl[llen-1]=='*' || lbl[llen-1]=='/')) { op = lbl[llen-1]; lbl[llen-1] = '\0'; llen--; }
                    printw(" ");
                    if (!is_highlight && !is_flashing && !is_victory) { attroff(COLOR_PAIR(bg_pair)|bg_attr); if (is_my_zone) attron(COLOR_PAIR(CP_MAGENTA) | A_BOLD); else attron(COLOR_PAIR(CP_WHITE) | A_DIM); }
                    printw("%s", lbl);
                    if (!is_highlight && !is_flashing && !is_victory) { if (is_my_zone) attroff(COLOR_PAIR(CP_MAGENTA) | A_BOLD); else attroff(COLOR_PAIR(CP_WHITE) | A_DIM); attron(COLOR_PAIR(bg_pair)|bg_attr); }
                    if (op != '\0') {
                        if (!is_highlight && !is_flashing && !is_victory) { attroff(COLOR_PAIR(bg_pair)|bg_attr); if (is_my_zone) attron(COLOR_PAIR(CP_CYAN) | A_BOLD); else attron(COLOR_PAIR(CP_WHITE) | A_DIM); }
                        printw("%c", op);
                        if (!is_highlight && !is_flashing && !is_victory) { if (is_my_zone) attroff(COLOR_PAIR(CP_CYAN) | A_BOLD); else attroff(COLOR_PAIR(CP_WHITE) | A_DIM); attron(COLOR_PAIR(bg_pair)|bg_attr); }
                        llen++;
                    }
                    for (int k = llen; k < 6; k++) printw(" ");
                } else if (line == 1) {
                    printw("   ");
                    if (puzzle[r][c] == 0) printw(" ");
                    else {
                        if (!is_highlight && !is_flashing && !is_victory) { attroff(COLOR_PAIR(bg_pair)|bg_attr); if (is_my_zone) attron(COLOR_PAIR(CP_GREEN) | A_BOLD); else attron(COLOR_PAIR(CP_WHITE) | A_DIM); }
                        printw("%d", puzzle[r][c]);
                        if (!is_highlight && !is_flashing && !is_victory) { if (is_my_zone) attroff(COLOR_PAIR(CP_GREEN) | A_BOLD); else attroff(COLOR_PAIR(CP_WHITE) | A_DIM); attron(COLOR_PAIR(bg_pair)|bg_attr); }
                    }
                    printw("   ");
                } else printw("       ");
                attroff(COLOR_PAIR(bg_pair) | bg_attr);
            }
            attron(COLOR_PAIR(border_color) | A_BOLD); printw("|\n"); attroff(COLOR_PAIR(border_color) | A_BOLD);
        }
    }
    mvprintw(start_y + size*4, 3, ""); for (int c = 0; c < size; c++) { attron(COLOR_PAIR(border_color) | A_BOLD); printw("+-------"); attroff(COLOR_PAIR(border_color) | A_BOLD); } attron(COLOR_PAIR(border_color) | A_BOLD); printw("+\n"); attroff(COLOR_PAIR(border_color) | A_BOLD);
    attron(COLOR_PAIR(CP_CYAN)); mvprintw(LINES - 3, 3, " [!] Note: You can ONLY input values into your assigned PURPLE zones."); attroff(COLOR_PAIR(CP_CYAN));
    attron(COLOR_PAIR(4)); mvprintw(LINES - 2, 3, "WASD: Move | 1-%d: Fill | 0/Spc: Erase | H: Hint(%d) | E: Emotes | Q: Quit", size, hints_left); attroff(COLOR_PAIR(4));
}

static void render_compact_board(int start_y, int start_x, int size, int **puzzle, int num_cages, Cages *cages, int cur_r, int cur_c, int is_victory, int is_my_board) {
    int cage_map[size][size]; memset(cage_map, -1, sizeof(cage_map));
    for (int i = 0; i < num_cages; i++) for (int j = 0; j < cages[i].n; j++) cage_map[cages[i].coordinates[j][0]][cages[i].coordinates[j][1]] = i;
    char labels[size][size][8]; for (int i=0; i<size; i++) for (int j=0; j<size; j++) strcpy(labels[i][j], "");
    for (int i = 0; i < num_cages; i++) {
        int r = cages[i].coordinates[0][0], c = cages[i].coordinates[0][1];
        if (cages[i].operator == '.' || cages[i].operator == ' ') sprintf(labels[r][c], "%d", cages[i].target); else sprintf(labels[r][c], "%d%c", cages[i].target, cages[i].operator);
    }
    int border_color = CP_WHITE; if (global_enable_animations) border_color = (time(NULL) % 2 == 0) ? CP_CYAN : CP_BLUE;
    int is_inked = (is_my_board && time(NULL) < g_ink_end_time);

    for (int r = 0; r < size; r++) {
        mvprintw(start_y + r*3, start_x, "");
        for (int c = 0; c < size; c++) {
            attron(COLOR_PAIR(border_color) | A_BOLD); printw("+"); attroff(COLOR_PAIR(border_color) | A_BOLD);
            if (r == 0 || cage_map[r][c] != cage_map[r-1][c]) { attron(COLOR_PAIR(border_color) | A_BOLD); printw("-----"); attroff(COLOR_PAIR(border_color) | A_BOLD); } else printw("     ");
        }
        attron(COLOR_PAIR(border_color) | A_BOLD); printw("+\n"); attroff(COLOR_PAIR(border_color) | A_BOLD);
        for (int line = 0; line < 2; line++) {
            mvprintw(start_y + r*3 + 1 + line, start_x, "");
            for (int c = 0; c < size; c++) {
                if (c == 0 || cage_map[r][c] != cage_map[r][c-1]) { attron(COLOR_PAIR(border_color) | A_BOLD); printw("|"); attroff(COLOR_PAIR(border_color) | A_BOLD); } else printw(" ");
                int is_highlight = (r == cur_r && c == cur_c); int is_flashing = (r == g_flash_r && c == g_flash_c && global_enable_animations && is_my_board);
                int bg_pair = CP_MAGENTA; int bg_attr = 0;
                if (is_victory) { bg_pair = 6; bg_attr = A_REVERSE | A_BOLD; } else if (is_flashing) { bg_pair = 4; bg_attr = A_REVERSE | A_BOLD; } else if (is_highlight) { bg_pair = CP_CURSOR; bg_attr = 0; }
                int cell_inked = is_inked && (((r * 13 + c * 7 + (int)g_ink_end_time) % 10) < 4);

                attron(COLOR_PAIR(bg_pair) | bg_attr);
                if (cell_inked) { attron(COLOR_PAIR(CP_RED) | A_BOLD); if (line == 0) printw(" ?   "); else if (line == 1) printw("  ?  "); attroff(COLOR_PAIR(CP_RED) | A_BOLD); }
                else {
                    if (line == 0) {
                        char lbl[8]; strcpy(lbl, labels[r][c]); int llen = strlen(lbl); char op = '\0';
                        if (llen > 0 && (lbl[llen-1]=='+' || lbl[llen-1]=='-' || lbl[llen-1]=='*' || lbl[llen-1]=='/')) { op = lbl[llen-1]; lbl[llen-1] = '\0'; llen--; }
                        if (!is_victory && !is_flashing && !is_highlight) { attroff(COLOR_PAIR(bg_pair)|bg_attr); attron(COLOR_PAIR(CP_MAGENTA) | A_NORMAL); }
                        printw("%s", lbl);
                        if (!is_victory && !is_flashing && !is_highlight) { attroff(COLOR_PAIR(CP_MAGENTA) | A_NORMAL); attron(COLOR_PAIR(bg_pair)|bg_attr); }
                        if (op != '\0') {
                            if (!is_victory && !is_flashing && !is_highlight) { attroff(COLOR_PAIR(bg_pair)|bg_attr); attron(COLOR_PAIR(CP_CYAN)|A_BOLD); }
                            printw("%c", op);
                            if (!is_victory && !is_flashing && !is_highlight) { attroff(COLOR_PAIR(CP_CYAN)|A_BOLD); attron(COLOR_PAIR(bg_pair)|bg_attr); } llen++;
                        }
                        for (int k = llen; k < 5; k++) printw(" ");
                    } else if (line == 1) {
                        printw("  ");
                        if (!is_my_board) printw(" "); else if (puzzle[r][c] == 0) printw(" ");
                        else {
                            if (!is_victory && !is_flashing && !is_highlight) { attroff(COLOR_PAIR(bg_pair)|bg_attr); attron(COLOR_PAIR(CP_GREEN)|A_BOLD); }
                            printw("%d", puzzle[r][c]);
                            if (!is_victory && !is_flashing && !is_highlight) { attroff(COLOR_PAIR(CP_GREEN)|A_BOLD); attron(COLOR_PAIR(bg_pair)|bg_attr); }
                        }
                        printw("  ");
                    }
                }
                attroff(COLOR_PAIR(bg_pair) | bg_attr);
            }
            attron(COLOR_PAIR(border_color) | A_BOLD); printw("|\n"); attroff(COLOR_PAIR(border_color) | A_BOLD);
        }
    }
    mvprintw(start_y + size*3, start_x, ""); for (int c = 0; c < size; c++) { attron(COLOR_PAIR(border_color) | A_BOLD); printw("+-----"); attroff(COLOR_PAIR(border_color) | A_BOLD); } attron(COLOR_PAIR(border_color) | A_BOLD); printw("+\n"); attroff(COLOR_PAIR(border_color) | A_BOLD);
}

void display_1v1_dual_board(int size, int **my_puzzle, int **opp_puzzle, int my_num_cages, Cages *my_cages, int opp_num_cages, Cages *opp_cages, int cur_r, int cur_c, int p1_p, int p2_p, int my_id, int my_vic_flag, int opp_vic_flag, int current_time, PlayerInfo players[]) {
    clear(); attron(COLOR_PAIR(1) | A_BOLD); mvprintw(1, 3, "=== MULTIPLAYER 1V1 DUEL ==="); attroff(COLOR_PAIR(1) | A_BOLD);
    attron(COLOR_PAIR(4) | A_BOLD); mvprintw(2, 3, "Time: %02d:%02d", current_time/60, current_time%60); attroff(COLOR_PAIR(4) | A_BOLD);
    char my_name[32] = "ME"; char opp_name[32] = "OPPONENT";
    for (int i=0; i<4; i++) {
        if (players[i].player_id == my_id && strlen(players[i].name) > 0) strcpy(my_name, players[i].name);
        else if (players[i].player_id != my_id && players[i].player_id > 0 && strlen(players[i].name) > 0) strcpy(opp_name, players[i].name);
    }
    int board_width = size * 6 + 1; int gap = 10; int start_x_1 = 5; int start_x_2 = start_x_1 + board_width + gap; int start_y = 6;
    attron(COLOR_PAIR(7) | A_BOLD); mvprintw(start_y - 2, start_x_1, "[ %s ]", my_name); attroff(COLOR_PAIR(7) | A_BOLD); draw_progress_bar(start_y - 1, start_x_1, "Prog", p1_p, 2);
    attron(COLOR_PAIR(9) | A_BOLD); mvprintw(start_y - 2, start_x_2, "[ %s ]", opp_name); attroff(COLOR_PAIR(9) | A_BOLD); draw_progress_bar(start_y - 1, start_x_2, "Prog", p2_p, 1);
    render_compact_board(start_y, start_x_1, size, my_puzzle, my_num_cages, my_cages, cur_r, cur_c, my_vic_flag, 1); render_compact_board(start_y, start_x_2, size, opp_puzzle, opp_num_cages, opp_cages, -1, -1, opp_vic_flag, 0);
    attron(COLOR_PAIR(4)); mvprintw(LINES - 2, 3, "WASD: Move | 1-%d: Fill | 0/Spc: Erase | E: Emotes | Q: Surrender", size); attroff(COLOR_PAIR(4)); refresh();
}

// Docx Helpers
static int** create_coordinates(int n) { int **coords = (int**)malloc(n * sizeof(int*)); for (int i = 0; i < n; i++) coords[i] = (int*)malloc(2 * sizeof(int)); return coords; }

void load_docx_3x3_puzzle(int ***puzzle_ptr, int ***solution_ptr, Cages **cages_ptr, int *num_cages, int *size) {
    *size = 3; *puzzle_ptr = create_puzzle(*size); *solution_ptr = create_puzzle(*size);
    *num_cages = 5; *cages_ptr = (Cages*)malloc((*num_cages) * sizeof(Cages)); Cages *c = *cages_ptr;
    int sol[3][3] = {{3, 1, 2}, {1, 2, 3}, {2, 3, 1}}; for(int i=0; i<3; i++) for(int j=0; j<3; j++) (*solution_ptr)[i][j] = sol[i][j];
    c[0].target = 2; c[0].operator = '-'; c[0].n = 2; c[0].coordinates = create_coordinates(2); c[0].coordinates[0][0] = 0; c[0].coordinates[0][1] = 0; c[0].coordinates[1][0] = 0; c[0].coordinates[1][1] = 1;
    c[1].target = 5; c[1].operator = '+'; c[1].n = 2; c[1].coordinates = create_coordinates(2); c[1].coordinates[0][0] = 0; c[1].coordinates[0][1] = 2; c[1].coordinates[1][0] = 1; c[1].coordinates[1][1] = 2;
    c[2].target = 1; c[2].operator = '-'; c[2].n = 2; c[2].coordinates = create_coordinates(2); c[2].coordinates[0][0] = 1; c[2].coordinates[0][1] = 0; c[2].coordinates[1][0] = 2; c[2].coordinates[1][1] = 0;
    c[3].target = 5; c[3].operator = '+'; c[3].n = 2; c[3].coordinates = create_coordinates(2); c[3].coordinates[0][0] = 1; c[3].coordinates[0][1] = 1; c[3].coordinates[1][0] = 2; c[3].coordinates[1][1] = 1;
    c[4].target = 1; c[4].operator = '.'; c[4].n = 1; c[4].coordinates = create_coordinates(1); c[4].coordinates[0][0] = 2; c[4].coordinates[0][1] = 2;
}

void load_docx_5x5_puzzle(int ***puzzle_ptr, int ***solution_ptr, Cages **cages_ptr, int *num_cages, int *size) {
    *size = 5; *puzzle_ptr = create_puzzle(*size); *solution_ptr = create_puzzle(*size);
    *num_cages = 13; *cages_ptr = (Cages*)malloc((*num_cages) * sizeof(Cages)); Cages *c = *cages_ptr;
    int sol[5][5] = {{5, 1, 2, 4, 3}, {1, 2, 3, 5, 4}, {2, 3, 4, 1, 5}, {3, 4, 5, 2, 1}, {4, 5, 1, 3, 2}}; for(int i=0; i<5; i++) for(int j=0; j<5; j++) (*solution_ptr)[i][j] = sol[i][j];
    c[0].target=5; c[0].operator='/'; c[0].n=2; c[0].coordinates=create_coordinates(2); c[0].coordinates[0][0]=0; c[0].coordinates[0][1]=0; c[0].coordinates[1][0]=0; c[0].coordinates[1][1]=1;
    c[1].target=2; c[1].operator='/'; c[1].n=2; c[1].coordinates=create_coordinates(2); c[1].coordinates[0][0]=0; c[1].coordinates[0][1]=2; c[1].coordinates[1][0]=0; c[1].coordinates[1][1]=3;
    c[2].target=7; c[2].operator='+'; c[2].n=2; c[2].coordinates=create_coordinates(2); c[2].coordinates[0][0]=0; c[2].coordinates[0][1]=4; c[2].coordinates[1][0]=1; c[2].coordinates[1][1]=4;
    c[3].target=2; c[3].operator='/'; c[3].n=2; c[3].coordinates=create_coordinates(2); c[3].coordinates[0][0]=1; c[3].coordinates[0][1]=0; c[3].coordinates[1][0]=2; c[3].coordinates[1][1]=0;
    c[4].target=6; c[4].operator='*'; c[4].n=2; c[4].coordinates=create_coordinates(2); c[4].coordinates[0][0]=1; c[4].coordinates[0][1]=1; c[4].coordinates[1][0]=1; c[4].coordinates[1][1]=2;
    c[5].target=5; c[5].operator='*'; c[5].n=2; c[5].coordinates=create_coordinates(2); c[5].coordinates[0][0]=1; c[5].coordinates[0][1]=3; c[5].coordinates[1][0]=2; c[5].coordinates[1][1]=3;
    c[6].target=12; c[6].operator='*'; c[6].n=2; c[6].coordinates=create_coordinates(2); c[6].coordinates[0][0]=2; c[6].coordinates[0][1]=1; c[6].coordinates[1][0]=2; c[6].coordinates[1][1]=2;
    c[7].target=5; c[7].operator='*'; c[7].n=2; c[7].coordinates=create_coordinates(2); c[7].coordinates[0][0]=2; c[7].coordinates[0][1]=4; c[7].coordinates[1][0]=3; c[7].coordinates[1][1]=4;
    c[8].target=12; c[8].operator='*'; c[8].n=2; c[8].coordinates=create_coordinates(2); c[8].coordinates[0][0]=3; c[8].coordinates[0][1]=0; c[8].coordinates[1][0]=4; c[8].coordinates[1][1]=0;
    c[9].target=9; c[9].operator='+'; c[9].n=2; c[9].coordinates=create_coordinates(2); c[9].coordinates[0][0]=3; c[9].coordinates[0][1]=1; c[9].coordinates[1][0]=4; c[9].coordinates[1][1]=1;
    c[10].target=5; c[10].operator='/'; c[10].n=2; c[10].coordinates=create_coordinates(2); c[10].coordinates[0][0]=3; c[10].coordinates[0][1]=2; c[10].coordinates[1][0]=4; c[10].coordinates[1][1]=2;
    c[11].target=6; c[11].operator='*'; c[11].n=2; c[11].coordinates=create_coordinates(2); c[11].coordinates[0][0]=3; c[11].coordinates[0][1]=3; c[11].coordinates[1][0]=4; c[11].coordinates[1][1]=3;
    c[12].target=2; c[12].operator='.'; c[12].n=1; c[12].coordinates=create_coordinates(1); c[12].coordinates[0][0]=4; c[12].coordinates[0][1]=4;
}

// Game Runner Loops
void run_tutorial_mode(int current_bgm) {
    trigger_glitch_transition(); int size = 3, num_cages = 0;
    int **puzzle = NULL, **solution = NULL, **draft_map = NULL, **fill_order = NULL; Cages *cages = NULL;
    load_docx_3x3_puzzle(&puzzle, &solution, &cages, &num_cages, &size);
    draft_map = create_puzzle(size); fill_order = create_puzzle(size);
    int current_step = 1, cur_r = 0, cur_c = 0, is_finished = 0, tutorial_step = 0;
    const char* hints[] = { "Welcome! Type '3' in the flashing top-left cell.", "Great! The cage says '2-'. 3-1=2, so type '1' here.", "Row 1 needs a '2'. Place it at the flashing cell.", "Awesome! Now finish the rest freely! (Press Q to exit)" };
    int tgt_r[] = {0, 0, 0}; int tgt_c[] = {0, 1, 2}; int tgt_v[] = {3, 1, 2};
    time_t start_t = time(NULL); timeout(50); int tut_frame = 0;

    while(!is_finished) {
        int elapsed = (int)difftime(time(NULL), start_t); tut_frame++;
        if (tutorial_step < 3 && (tut_frame % 16 < 8)) { g_flash_r = tgt_r[tutorial_step]; g_flash_c = tgt_c[tutorial_step]; } else { g_flash_r = -1; g_flash_c = -1; }
        display_board_multi(size, puzzle, num_cages, cages, cur_r, cur_c, 3, NULL, -4, tutorial_step, draft_map, 0, elapsed);
        g_flash_r = -1; g_flash_c = -1;
        attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); mvprintw(LINES - 6, 5, "/===========================================================\\"); mvprintw(LINES - 5, 5, "| TUTORIAL STEP %-43d |", tutorial_step + 1); mvprintw(LINES - 4, 5, "| %-57s |", hints[tutorial_step < 3 ? tutorial_step : 3]); mvprintw(LINES - 3, 5, "\\===========================================================/"); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD); refresh();

        int ch = handle_input(size, &cur_r, &cur_c);
        if (ch > 0 && ch <= size) {
            if (tutorial_step < 3) { if (cur_r == tgt_r[tutorial_step] && cur_c == tgt_c[tutorial_step] && ch == tgt_v[tutorial_step]) { puzzle[cur_r][cur_c] = ch; fill_order[cur_r][cur_c] = current_step++; tutorial_step++; } }
            else { if (puzzle[cur_r][cur_c] != ch) { puzzle[cur_r][cur_c] = ch; fill_order[cur_r][cur_c] = current_step++; } }
        } else if (ch == 0) { if (tutorial_step >= 3) { puzzle[cur_r][cur_c] = 0; fill_order[cur_r][cur_c] = 0; } } else if (ch == INPUT_QUIT) break;
        is_finished = check(size, puzzle, num_cages, cages);
    }
    timeout(-1);
    if (is_finished) {
        int final_elapsed = (int)difftime(time(NULL), start_t); int **replay_map = create_puzzle(size);
        for (int step = 1; step < current_step; step++) {
            int found_in_this_step = 0; for (int r = 0; r < size; r++) for (int c = 0; c < size; c++) if (fill_order[r][c] == step) { replay_map[r][c] = 1; found_in_this_step = 1; }
            if (found_in_this_step) { display_board_multi(size, puzzle, num_cages, cages, -1, -1, 3, replay_map, -4, tutorial_step, draft_map, 0, final_elapsed); napms(150); }
        }
        free_grid(replay_map, size); attron(COLOR_PAIR(CP_GREEN) | A_BOLD | A_BLINK); mvprintw(LINES - 2, 5, ">> TUTORIAL COMPLETED! YOU ARE READY! <<"); attroff(COLOR_PAIR(CP_GREEN) | A_BOLD | A_BLINK); refresh(); getch();
    }
    free_grid(puzzle, size); free_grid(solution, size); free_grid(draft_map, size); free_grid(fill_order, size); free_cages(cages, num_cages);
}

void run_endless_mode(int skip_endless_setup, int endless_size, int current_bgm) {
    if (!skip_endless_setup) {
        trigger_glitch_transition(); endless_size = 4;
        while(1) {
            clear(); attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); mvprintw(LINES/2 - 6, 10, "=== ENDLESS SURVIVAL ==="); mvprintw(LINES/2 - 4, 10, "Select Grid Size:"); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD);
            for(int i = 3; i <= 9; i++) {
                if (i == endless_size) { attron(COLOR_PAIR(CP_REPLAY) | A_BOLD); mvprintw(LINES/2 + i - 5, 15, "  > %d x %d  ", i, i); attroff(COLOR_PAIR(CP_REPLAY) | A_BOLD); }
                else { attron(COLOR_PAIR(CP_WHITE) | A_BOLD); mvprintw(LINES/2 + i - 5, 15, "    %d x %d  ", i, i); attroff(COLOR_PAIR(CP_WHITE) | A_BOLD); }
            }
            attron(COLOR_PAIR(CP_CYAN) | A_BOLD); int visual_start_y = LINES/2 - 4; int visual_start_x = 35; for (int r = 0; r < endless_size; r++) { mvprintw(visual_start_y + r, visual_start_x, ""); for (int c = 0; c < endless_size; c++) printw("[ ]"); } attroff(COLOR_PAIR(CP_CYAN) | A_BOLD);
            attron(COLOR_PAIR(CP_CYAN)); mvprintw(LINES/2 + 6, 10, "Initial Time & Bonus Time scale with grid size automatically."); attroff(COLOR_PAIR(CP_CYAN)); refresh();
            int ch = getch();
            if (ch == 'w' || ch == 'W' || ch == KEY_UP) { endless_size = (endless_size > 3) ? endless_size - 1 : 9; } else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) { endless_size = (endless_size < 9) ? endless_size + 1 : 3; } else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) break;
        }
    }
    int total_clears = 0, time_left = 60, bonus_time = 15;
    if (endless_size == 3) { time_left = 45; bonus_time = 10; } else if (endless_size == 4) { time_left = 60; bonus_time = 15; } else if (endless_size == 5) { time_left = 90; bonus_time = 25; } else if (endless_size == 6) { time_left = 150; bonus_time = 45; } else if (endless_size == 7) { time_left = 240; bonus_time = 75; } else if (endless_size == 8) { time_left = 360; bonus_time = 120; } else if (endless_size == 9) { time_left = 480; bonus_time = 180; }
    time_t end_time = time(NULL) + time_left; int exit_endless = 0;

    while(!exit_endless) {
        int size = endless_size; int **puzzle = NULL, **solution = NULL, **draft_map = create_puzzle(size), **fill_order = create_puzzle(size); Cages *cages = NULL; int num_cages = 0;
        generate_puzzle(size, DIFFICULTY_NORMAL, &puzzle, &solution, &cages, &num_cages); if (global_enable_animations) animate_board_reveal(size, num_cages, cages);
        int cur_r = 0, cur_c = 0, is_finished = 0, is_draft = 0, hints_left = 1, current_step = 1; undo_ptr = 0; timeout(50);
        while (!is_finished) {
            int current_left = (int)difftime(end_time, time(NULL)); if (current_left <= 0) { is_finished = 2; break; }
            display_board_multi(size, puzzle, num_cages, cages, cur_r, cur_c, hints_left, NULL, -2, -1, draft_map, is_draft, current_left);
            int ch = getch();
            if (ch != ERR) {
                if ((ch == 'w' || ch == 'W' || ch == KEY_UP) && cur_r > 0) cur_r--; else if ((ch == 's' || ch == 'S' || ch == KEY_DOWN) && cur_r < size - 1) cur_r++; else if ((ch == 'a' || ch == 'A' || ch == KEY_LEFT) && cur_c > 0) cur_c--; else if ((ch == 'd' || ch == 'D' || ch == KEY_RIGHT) && cur_c < size - 1) cur_c++;
                else if (ch == 'm' || ch == 'M') is_draft = !is_draft; else if (ch == 'u' || ch == 'U') { if (undo_ptr > 0) { UndoNode last = undo_stack[--undo_ptr]; puzzle[last.r][last.c] = last.old_v; } }
                else if (ch >= '1' && ch <= '9') {
                    int val = ch - '0';
                    if (val <= size) {
                        if (is_draft) draft_map[cur_r][cur_c] ^= (1 << val);
                        else {
                            if (val == solution[cur_r][cur_c]) { if (puzzle[cur_r][cur_c] != val) { time_t now = time(NULL); if (difftime(now, g_last_correct_time) <= 6) g_combo_count++; else g_combo_count = 1; g_last_correct_time = now; if (g_combo_count >= 2) end_time += g_combo_count; } } else g_combo_count = 0;
                            push_undo(cur_r, cur_c, puzzle[cur_r][cur_c], val); puzzle[cur_r][cur_c] = val; fill_order[cur_r][cur_c] = current_step++; draft_map[cur_r][cur_c] = 0;
                            if (global_enable_animations) { g_flash_r = cur_r; g_flash_c = cur_c; display_board_multi(size, puzzle, num_cages, cages, cur_r, cur_c, hints_left, NULL, -2, -1, draft_map, is_draft, current_left); napms(35); g_flash_r = -1; g_flash_c = -1; }
                        }
                    }
                } else if (ch == '0' || ch == ' ' || ch == KEY_BACKSPACE || ch == 127) { push_undo(cur_r, cur_c, puzzle[cur_r][cur_c], 0); puzzle[cur_r][cur_c] = 0; fill_order[cur_r][cur_c] = 0; draft_map[cur_r][cur_c] = 0; }
                else if ((ch == 'h' || ch == 'H') && hints_left > 0) { push_undo(cur_r, cur_c, puzzle[cur_r][cur_c], solution[cur_r][cur_c]); puzzle[cur_r][cur_c] = solution[cur_r][cur_c]; fill_order[cur_r][cur_c] = current_step++; hints_left--; }
                else if (ch == 'q' || ch == 'Q') { exit_endless = 1; break; }
                is_finished = check(size, puzzle, num_cages, cages); if (is_finished == 1) break;
            }
        }
        timeout(-1);
        if (exit_endless) { free_grid(puzzle, size); free_grid(solution, size); free_grid(draft_map, size); free_grid(fill_order, size); free_cages(cages, num_cages); break; }
        if (is_finished == 2) {
            record_ladder(LADDER_ENDLESS, endless_size, 0, total_clears, get_current_username()); clear(); attron(COLOR_PAIR(CP_RED)|A_BOLD|A_BLINK); mvprintw(LINES/2-2, COLS/2-15, "=== TIME OUT! SYSTEM FAILURE ==="); attroff(COLOR_PAIR(CP_RED)|A_BOLD|A_BLINK); attron(COLOR_PAIR(CP_YELLOW)|A_BOLD); mvprintw(LINES/2, COLS/2-15, "STAGES SURVIVED: %d", total_clears); attroff(COLOR_PAIR(CP_YELLOW)|A_BOLD); mvprintw(LINES/2+2, COLS/2-15, "Press any key to return..."); refresh(); getch(); exit_endless = 1;
        } else if (is_finished == 1) {
            total_clears++; int seconds_left_before_anim = (int)difftime(end_time, time(NULL)); display_board_multi(size, puzzle, num_cages, cages, -1, -1, hints_left, NULL, -2, -1, NULL, 0, seconds_left_before_anim + bonus_time); napms(300);
            int **replay_map = create_puzzle(size);
            for (int step = 1; step < current_step; step++) {
                int found_in_this_step = 0; for (int r = 0; r < size; r++) for (int c = 0; c < size; c++) if (fill_order[r][c] == step) { replay_map[r][c] = 1; found_in_this_step = 1; }
                if (found_in_this_step) { display_board_multi(size, puzzle, num_cages, cages, -1, -1, hints_left, replay_map, -2, -1, NULL, 0, seconds_left_before_anim + bonus_time); napms(150); }
            }
            free_grid(replay_map, size); attron(COLOR_PAIR(CP_GREEN) | A_BOLD); mvprintw(LINES - 2, 5, ">> STAGE %d CLEARED! +%d SECONDS! <<", total_clears, bonus_time); attroff(COLOR_PAIR(CP_GREEN) | A_BOLD); refresh(); napms(800); end_time = time(NULL) + seconds_left_before_anim + bonus_time;
            clear(); attron(COLOR_PAIR(CP_CYAN) | A_BOLD | A_BLINK); mvprintw(LINES/2, COLS/2 - 15, "GENERATING NEXT STAGE..."); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD | A_BLINK); refresh();
        }
        free_grid(puzzle, size); free_grid(solution, size); free_grid(draft_map, size); free_grid(fill_order, size); free_cages(cages, num_cages);
    }
}

void run_daily_challenge(int current_bgm, unsigned int target_seed) {
    trigger_glitch_transition(); unsigned int today_seed = target_seed; srand(today_seed);
    int s1 = 3; int s2 = rand() % 5 + 5; int s3 = rand() % 5 + 5; if (s2 > s3) { int temp = s2; s2 = s3; s3 = temp; }
    int daily_sizes[3] = {s1, s2, s3}; int total_clears = 0, total_time = 0, quit_daily = 0;
    for (int stage = 0; stage < 3; stage++) {
        int size = daily_sizes[stage]; int current_diff = DIFFICULTY_NORMAL; clear(); attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); printw("\n\n   === DAILY CHALLENGE: STAGE %d / 3 ===\n   Grid Size: %dx%d (HINTS DISABLED!)\n\n   Press any key to start...\n", stage + 1, size, size); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD); refresh(); getch();
        int **puzzle = NULL, **solution = NULL, **draft_map = create_puzzle(size), **fill_order = create_puzzle(size); Cages *cages = NULL; int num_cages = 0;
        generate_puzzle(size, (Difficulty)current_diff, &puzzle, &solution, &cages, &num_cages);
        time_t start_t = time(NULL); if (global_enable_animations) { animate_board_reveal(size, num_cages, cages); start_t = time(NULL); }
        int cur_r = 0, cur_c = 0, is_finished = 0, is_draft = 0, hints_left = 0, current_step = 1; undo_ptr = 0; timeout(50);
        while (!is_finished) {
            int elapsed = (int)difftime(time(NULL), start_t); display_board_multi(size, puzzle, num_cages, cages, cur_r, cur_c, hints_left, NULL, -1, -1, draft_map, is_draft, elapsed);
            int ch = getch();
            if (ch != ERR) {
                if ((ch == 'w' || ch == 'W' || ch == KEY_UP) && cur_r > 0) cur_r--; else if ((ch == 's' || ch == 'S' || ch == KEY_DOWN) && cur_r < size - 1) cur_r++; else if ((ch == 'a' || ch == 'A' || ch == KEY_LEFT) && cur_c > 0) cur_c--; else if ((ch == 'd' || ch == 'D' || ch == KEY_RIGHT) && cur_c < size - 1) cur_c++;
                else if (ch == 'm' || ch == 'M') is_draft = !is_draft; else if (ch == 'u' || ch == 'U') { if (undo_ptr > 0) { UndoNode last = undo_stack[--undo_ptr]; puzzle[last.r][last.c] = last.old_v; } }
                else if (ch == 'c' || ch == 'C') { for (int _r=0; _r<size; _r++) for (int _c=0; _c<size; _c++) if (puzzle[_r][_c] != 0 || draft_map[_r][_c] != 0) { push_undo(_r, _c, puzzle[_r][_c], 0); puzzle[_r][_c] = 0; draft_map[_r][_c] = 0; fill_order[_r][_c] = 0; } }
                else if (ch >= '1' && ch <= '9') {
                    int val = ch - '0';
                    if (val <= size) {
                        if (is_draft) draft_map[cur_r][cur_c] ^= (1 << val);
                        else {
                            if (val == solution[cur_r][cur_c]) { time_t now = time(NULL); if (difftime(now, g_last_correct_time) <= 3) g_combo_count++; else g_combo_count = 1; g_last_correct_time = now; } else g_combo_count = 0;
                            push_undo(cur_r, cur_c, puzzle[cur_r][cur_c], val); puzzle[cur_r][cur_c] = val; fill_order[cur_r][cur_c] = current_step++; draft_map[cur_r][cur_c] = 0;
                        }
                    }
                } else if (ch == '0' || ch == ' ' || ch == KEY_BACKSPACE || ch == 127) { push_undo(cur_r, cur_c, puzzle[cur_r][cur_c], 0); puzzle[cur_r][cur_c] = 0; fill_order[cur_r][cur_c] = 0; draft_map[cur_r][cur_c] = 0; } else if (ch == 'q' || ch == 'Q') { quit_daily = 1; break; }
                is_finished = check(size, puzzle, num_cages, cages);
            }
        }
        timeout(-1);
        int final_elapsed = (int)difftime(time(NULL), start_t);
        if (is_finished) {
            total_time += final_elapsed; display_board_multi(size, puzzle, num_cages, cages, -1, -1, hints_left, NULL, -1, -1, NULL, 0, final_elapsed); napms(300);
            total_clears++; record_daily(today_seed, total_clears, total_time); record_ladder(LADDER_DAILY, (int)today_seed, total_clears, total_time, get_current_username());
            int **replay_map = create_puzzle(size);
            for (int step = 1; step < current_step; step++) {
                int found = 0; for (int r = 0; r < size; r++) for (int c = 0; c < size; c++) if (fill_order[r][c] == step) { replay_map[r][c] = 1; found = 1; }
                if (found) { display_board_multi(size, puzzle, num_cages, cages, -1, -1, hints_left, replay_map, -1, -1, NULL, 0, final_elapsed); napms(150); }
            }
            free_grid(replay_map, size); attron(COLOR_PAIR(CP_GREEN) | A_BOLD | A_BLINK); printw("\n   STAGE CLEARED! Time: %02d:%02d\n", final_elapsed/60, final_elapsed%60); attroff(COLOR_PAIR(CP_GREEN) | A_BOLD | A_BLINK); printw("   Press any key for next stage..."); refresh(); flushinp(); getch();
        }
        free_grid(puzzle, size); free_grid(solution, size); free_grid(draft_map, size); free_grid(fill_order, size); free_cages(cages, num_cages);
        if (quit_daily) break;
    }
    clear(); attron(COLOR_PAIR(CP_CYAN) | A_BOLD); printw("\n\n   === DAILY CHALLENGE COMPLETED ===\n   Stages Cleared: %d / 3\n   Total Time: %02d:%02d\n\n   Press any key to return to menu...\n", total_clears, total_time / 60, total_time % 60); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD); refresh(); getch();
}

void launch_daily_challenge_menu(int current_bgm) {
    trigger_glitch_transition(); unsigned int target_date = get_today_seed(); int d_cursor = 0; int exit_menu = 0; timeout(100);
    while(1) {
        clear(); attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); mvprintw(LINES/2 - 5, COLS/2 - 15, "=== DAILY CHALLENGE ==="); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD);
        if (d_cursor == 0) { attron(COLOR_PAIR(CP_REPLAY) | A_BOLD); mvprintw(LINES/2 - 2, COLS/2 - 15, "  > TARGET DATE: < %u >  ", target_date); attroff(COLOR_PAIR(CP_REPLAY) | A_BOLD); } else { attron(COLOR_PAIR(CP_WHITE) | A_BOLD); mvprintw(LINES/2 - 2, COLS/2 - 15, "    TARGET DATE: < %u >  ", target_date); attroff(COLOR_PAIR(CP_WHITE) | A_BOLD); }
        if (d_cursor == 1) { attron(COLOR_PAIR(CP_REPLAY) | A_BOLD); mvprintw(LINES/2, COLS/2 - 15, "  > [ START CHALLENGE ]  "); attroff(COLOR_PAIR(CP_REPLAY) | A_BOLD); } else { attron(COLOR_PAIR(CP_WHITE) | A_BOLD); mvprintw(LINES/2, COLS/2 - 15, "    [ START CHALLENGE ]  "); attroff(COLOR_PAIR(CP_WHITE) | A_BOLD); }
        if (d_cursor == 2) { attron(COLOR_PAIR(CP_REPLAY) | A_BOLD); mvprintw(LINES/2 + 2, COLS/2 - 15, "  > [ RETURN TO MENU ]   "); attroff(COLOR_PAIR(CP_REPLAY) | A_BOLD); } else { attron(COLOR_PAIR(CP_WHITE) | A_BOLD); mvprintw(LINES/2 + 2, COLS/2 - 15, "    [ RETURN TO MENU ]   "); attroff(COLOR_PAIR(CP_WHITE) | A_BOLD); }
        attron(COLOR_PAIR(CP_CYAN)); mvprintw(LINES/2 + 6, COLS/2 - 25, "[W/S] Navigate | [A/D] Adjust Date | [Enter] Select"); attroff(COLOR_PAIR(CP_CYAN)); refresh();
        int ch = getch(); if (ch == ERR) continue;
        if (ch == 'w' || ch == 'W' || ch == KEY_UP) d_cursor = (d_cursor > 0) ? d_cursor - 1 : 2; else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) d_cursor = (d_cursor < 2) ? d_cursor + 1 : 0;
        else if (ch == 'a' || ch == 'A' || ch == KEY_LEFT) { if (d_cursor == 0) target_date = add_days_to_seed(target_date, -1); }
        else if (ch == 'd' || ch == 'D' || ch == KEY_RIGHT) { if (d_cursor == 0 && target_date < get_today_seed()) target_date = add_days_to_seed(target_date, 1); }
        else if (ch == '\n' || ch == '\r') { if (d_cursor == 1) break; if (d_cursor == 2) { exit_menu = 1; break; } }
    }
    timeout(-1); if (!exit_menu) run_daily_challenge(current_bgm, target_date);
}

void run_multiplayer_mode(int current_bgm) {
    trigger_glitch_transition(); clear(); attron(COLOR_PAIR(CP_GREEN) | A_BOLD | A_BLINK); mvprintw(LINES/2 - 1, COLS/2 - 20, "SCANNING LOCAL NETWORK FOR SERVERS..."); attroff(COLOR_PAIR(CP_GREEN) | A_BOLD | A_BLINK); attron(COLOR_PAIR(CP_CYAN)); mvprintw(LINES/2 + 1, COLS/2 - 22, "(Ensure another terminal is running the server)"); attroff(COLOR_PAIR(CP_CYAN)); refresh();
    char *server_ip = network_discover_lan_server();
    if (server_ip == NULL) { clear(); attron(COLOR_PAIR(CP_RED) | A_BOLD); mvprintw(LINES/2 - 1, COLS/2 - 15, "[!] NO LOCAL SERVER FOUND."); attroff(COLOR_PAIR(CP_RED) | A_BOLD); attron(COLOR_PAIR(CP_WHITE)); mvprintw(LINES/2 + 1, COLS/2 - 14, "Press any key to return..."); attroff(COLOR_PAIR(CP_WHITE)); refresh(); getch(); return; }
    clear(); attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); mvprintw(LINES/2, COLS/2 - 15, "SERVER FOUND AT: %s", server_ip); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD); refresh(); napms(600);
    int sock = network_connect(server_ip, DEFAULT_SERVER_PORT);
    if (sock < 0) { clear(); attron(COLOR_PAIR(CP_RED)|A_BOLD); printw("\n   [!] Failed to establish TCP connection. Press any key...\n"); attroff(COLOR_PAIR(CP_RED)|A_BOLD); refresh(); getch(); return; }
    sync_local_ladder_to_server(sock);

    int selected_room_id; RoomEntry room_list[10]; int room_count;
lobby_start:
    selected_room_id = -3; room_count = 0; timeout(100);
    while(selected_room_id == -3) {
        NetPacket pkt_req = { .type = PKT_C2S_LIST_ROOMS }; network_send(sock, &pkt_req);
        int wait_time = 0;
        while(wait_time < 10) {
            NetPacket pkt_resp; int ret = network_receive(sock, &pkt_resp);
            if (ret == 1 && pkt_resp.type == PKT_S2C_ROOM_LIST) { room_count = pkt_resp.payload.room_list.count; for(int i = 0; i < room_count; i++) room_list[i] = pkt_resp.payload.room_list.rooms[i]; break; }
            else if (ret == -1) { selected_room_id = -1; break; } napms(50); wait_time++;
        }
        if (selected_room_id == -1) break; timeout(-1); selected_room_id = display_and_select_room(room_list, room_count);
    }
    if (selected_room_id == -1) { network_close(sock); return; }

    PktJoin join_req = {0}; const char* current_uname = get_current_username();
    if (current_uname != NULL && strlen(current_uname) > 0) strncpy(join_req.name, current_uname, 31); else strcpy(join_req.name, "Guest");
    GameMode g_mode = MODE_COOP;

    if (selected_room_id == -2) {
        int m_cursor = 0; int c_mode = MODE_COOP; int c_size = 5; int c_players = 2; int c_diff = 3; int cancel_create = 0;
        while(1) {
            clear(); int bx = 20, by = 5; attron(COLOR_PAIR(CP_CYAN) | A_BOLD); mvprintw(by, bx, "+=====================================+"); mvprintw(by+1, bx, "|"); mvprintw(by+1, bx+38, "|"); mvprintw(by+2, bx, "+=====================================+"); for(int i=3; i<=10; i++) { mvprintw(by+i, bx, "|"); mvprintw(by+i, bx+38, "|"); } mvprintw(by+11, bx, "+=====================================+"); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD);
            attron(COLOR_PAIR(CP_MAGENTA) | A_BOLD); mvprintw(by+1, bx+8, ">>> CREATE NEW ROOM <<<"); attroff(COLOR_PAIR(CP_MAGENTA) | A_BOLD);
            const char* mode_str = (c_mode == MODE_COOP) ? "COOP (Relay)" : "1V1 (Versus)";
            mvprintw(by+4, bx+6, "%s Mode:     %-15s", m_cursor==0 ? ">" : " ", mode_str); mvprintw(by+5, bx+6, "%s Size:     %dx%d%-12s", m_cursor==1 ? ">" : " ", c_size, c_size, "");
            if (c_mode == MODE_1V1) c_players = 2; mvprintw(by+6, bx+6, "%s Players:  %d %-13s", m_cursor==2 ? ">" : " ", c_players, c_mode==MODE_1V1 ? "(Locked)" : "");
            if (c_mode == MODE_COOP) c_diff = 3; const char* diff_str = (c_diff==1) ? "EASY" : (c_diff==2) ? "NORMAL" : "HARD"; int diff_color = (c_diff==1) ? CP_GREEN : (c_diff==2) ? CP_YELLOW : CP_RED;
            mvprintw(by+7, bx+6, "%s Diff:     ", m_cursor==3 ? ">" : " "); attron(COLOR_PAIR(diff_color) | A_BOLD); printw("%-6s", diff_str); attroff(COLOR_PAIR(diff_color) | A_BOLD); if (c_mode == MODE_COOP) printw(" (Locked)"); else printw("         ");
            if (m_cursor == 4) { attron(COLOR_PAIR(CP_YELLOW) | A_BOLD | A_BLINK); mvprintw(by+9, bx+8, "[ START MATCHMAKING ]"); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD | A_BLINK); } else { attron(COLOR_PAIR(CP_WHITE) | A_BOLD); mvprintw(by+9, bx+8, "  START MATCHMAKING  "); attroff(COLOR_PAIR(CP_WHITE) | A_BOLD); }
            attron(COLOR_PAIR(CP_WHITE)); mvprintw(by+13, bx-6, " [W/S] Navigate | [A/D] Adjust | [Enter] Confirm | [Q] Cancel "); attroff(COLOR_PAIR(CP_WHITE)); refresh();
            int ch = getch();
            if (ch == 'w' || ch == 'W' || ch == KEY_UP) { m_cursor = (m_cursor > 0) ? m_cursor - 1 : 4; } else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) { m_cursor = (m_cursor < 4) ? m_cursor + 1 : 0; }
            else if (ch == 'a' || ch == 'A' || ch == KEY_LEFT) { if (m_cursor == 0) c_mode = (c_mode == MODE_COOP) ? MODE_1V1 : MODE_COOP; if (m_cursor == 1) c_size = (c_size > 3) ? c_size - 1 : 9; if (m_cursor == 2 && c_mode == MODE_COOP) c_players = (c_players > 2) ? c_players - 1 : 4; if (m_cursor == 3 && c_mode == MODE_1V1) c_diff = (c_diff > 1) ? c_diff - 1 : 3; }
            else if (ch == 'd' || ch == 'D' || ch == KEY_RIGHT) { if (m_cursor == 0) c_mode = (c_mode == MODE_COOP) ? MODE_1V1 : MODE_COOP; if (m_cursor == 1) c_size = (c_size < 9) ? c_size + 1 : 3; if (m_cursor == 2 && c_mode == MODE_COOP) c_players = (c_players < 4) ? c_players + 1 : 2; if (m_cursor == 3 && c_mode == MODE_1V1) c_diff = (c_diff < 3) ? c_diff + 1 : 1; }
            else if (ch == 'q' || ch == 'Q') { cancel_create = 1; break; } else if (ch == '\n' || ch == '\r') { if (m_cursor == 4) break; }
        }
        if (cancel_create) goto lobby_start;
        join_req.room_id = -1; join_req.mode = c_mode; join_req.target_size = c_size; join_req.difficulty = c_diff; join_req.max_players = c_players; g_mode = c_mode;
    } else {
        join_req.room_id = selected_room_id; for(int i = 0; i < room_count; i++) { if (room_list[i].room_id == selected_room_id) { g_mode = room_list[i].mode; break; } }
    }

    NetPacket pkt_join = { .type = PKT_C2S_JOIN }; pkt_join.payload.join = join_req; network_send(sock, &pkt_join);
    int in_lobby = 1, my_player_id = 0, max_p = 2, g_size = 5, g_diff = 3; unsigned int g_seed = 0; time_t start_wait = time(NULL);
    int current_players = 1; PlayerInfo local_players[4]; memset(local_players, 0, sizeof(local_players));
    for(int i = 0; i < 4; i++) { local_players[i].player_id = i + 1; local_players[i].is_ready = (i == 0) ? 1 : 0; local_players[i].name[0] = '\0'; }

    timeout(100);
    while(in_lobby) {
        display_waiting_lobby(my_player_id, current_players, max_p, g_mode, start_wait, local_players);
        int ch = getch();
        if (ch != ERR) {
            if (ch == 'c' || ch == 'C') { NetPacket pkt_q = { .type = PKT_C2S_QUIT }; network_send(sock, &pkt_q); in_lobby = -1; break; }
            else if (ch == 'r' || ch == 'R') { NetPacket pkt_r = { .type = PKT_C2S_READY }; network_send(sock, &pkt_r); }
            else if ((ch == 's' || ch == 'S') && my_player_id == 1) { NetPacket pkt_s = { .type = PKT_C2S_START }; network_send(sock, &pkt_s); }
        }
        NetPacket pkt_resp; int ret = network_receive(sock, &pkt_resp);
        if (ret == 1) {
            if (pkt_resp.type == PKT_S2C_READY_SYNC) { int pid = pkt_resp.payload.sync.action_player_id; if (pid >= 1 && pid <= 4) local_players[pid-1].is_ready = pkt_resp.payload.sync.val; }
            else if (pkt_resp.type == PKT_S2C_ROOM_INFO) {
                my_player_id = pkt_resp.payload.room_info.my_player_id; max_p = pkt_resp.payload.room_info.required_players; current_players = pkt_resp.payload.room_info.current_players;
                for (int i = 0; i < current_players; i++) { local_players[i].player_id = pkt_resp.payload.room_info.players[i].player_id; local_players[i].is_ready = pkt_resp.payload.room_info.players[i].is_ready; strncpy(local_players[i].name, pkt_resp.payload.room_info.players[i].name, 32); }
            } else if (pkt_resp.type == PKT_S2C_GAME_START) { g_size = pkt_resp.payload.game_start.size; g_seed = pkt_resp.payload.game_start.random_seed; g_diff = pkt_resp.payload.game_start.difficulty; in_lobby = 0; clear(); refresh(); }
            else if (pkt_resp.type == PKT_S2C_GAME_OVER) { in_lobby = -1; break; }
        } else if (ret == -1) { in_lobby = -1; break; }
    }
    if (in_lobby == -1) { timeout(-1); goto lobby_start; }

    int **dummy_puzzle = NULL, **my_solution = NULL, **opp_solution = NULL; Cages *my_cages = NULL, *opp_cages = NULL; int my_num_cages = 0, opp_num_cages = 0;
    srand(g_seed); generate_puzzle(g_size, g_diff, &dummy_puzzle, &my_solution, &my_cages, &my_num_cages); for(int i=0; i<g_size; i++) free(dummy_puzzle[i]); free(dummy_puzzle);
    if (g_mode == MODE_COOP) { opp_cages = my_cages; opp_num_cages = my_num_cages; } else { srand(g_seed); generate_puzzle(g_size, g_diff, &dummy_puzzle, &opp_solution, &opp_cages, &opp_num_cages); for(int i=0; i<g_size; i++) free(dummy_puzzle[i]); free(dummy_puzzle); }

    int **multi_puzzle = create_puzzle(g_size); int **opp_puzzle = create_puzzle(g_size);
    int cur_r = 0, cur_c = 0, is_game_over = 0, hints_left = 3, my_prog = 0, opp_prog = 0, winner_id = -1, elapsed_time = 0; time_t game_start_time = time(NULL);
    if (g_mode == MODE_1V1) { display_countdown_animation(); game_start_time = time(NULL); }

    show_emote_menu = false; int emote_cursor = 0; timeout(50);
    while(!is_game_over) {
        update_danmaku(); int current_time = (int)difftime(time(NULL), game_start_time);
        if (g_mode == MODE_COOP) display_multiplayer_board(g_size, multi_puzzle, my_num_cages, my_cages, cur_r, cur_c, hints_left, -1, -1, my_player_id, max_p, 0, current_time, local_players);
        else display_1v1_dual_board(g_size, multi_puzzle, opp_puzzle, my_num_cages, my_cages, opp_num_cages, opp_cages, cur_r, cur_c, -1, opp_prog, my_player_id, 0, 0, current_time, local_players);
        draw_all_flying_danmaku(); if (show_emote_menu) draw_emote_selection_menu(emote_cursor); refresh();

        int ch = getch();
        if (show_emote_menu) {
            if (ch != ERR) {
                if (ch == 'w' || ch == 'W' || ch == KEY_UP) { emote_cursor = (emote_cursor > 0) ? emote_cursor - 1 : 2; } else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) { emote_cursor = (emote_cursor < 2) ? emote_cursor + 1 : 0; }
                else if (ch == '\n' || ch == '\r') { NetPacket pkt_act = { .type = PKT_C2S_EMOTE }; pkt_act.payload.emote.emote_id = emote_cursor + 1; network_send(sock, &pkt_act); add_danmaku_to_opponent(get_emote_string((EmoteType)(emote_cursor + 1)), g_size); show_emote_menu = false; }
                else if (ch == 27 || ch == 'q' || ch == 'Q' || ch == 'e' || ch == 'E') show_emote_menu = false;
            }
        } else {
            if (ch != ERR) {
                if (ch == 'e' || ch == 'E') { show_emote_menu = true; emote_cursor = 0; }
                else if ((ch == 'w' || ch == 'W' || ch == KEY_UP) && cur_r > 0) cur_r--; else if ((ch == 's' || ch == 'S' || ch == KEY_DOWN) && cur_r < g_size - 1) cur_r++; else if ((ch == 'a' || ch == 'A' || ch == KEY_LEFT) && cur_c > 0) cur_c--; else if ((ch == 'd' || ch == 'D' || ch == KEY_RIGHT) && cur_c < g_size - 1) cur_c++;
                else if (ch >= '1' && ch <= '9') {
                    int val = ch - '0';
                    if (val <= g_size) {
                        int cage_idx = -1;
                        for (int i = 0; i < my_num_cages; i++) { for (int j = 0; j < my_cages[i].n; j++) { if (my_cages[i].coordinates[j][0] == cur_r && my_cages[i].coordinates[j][1] == cur_c) { cage_idx = i; break; } } if (cage_idx != -1) break; }
                        int owner_id = (cage_idx % max_p) + 1;
                        if (g_mode == MODE_1V1 || owner_id == my_player_id) {
                            if (val == my_solution[cur_r][cur_c]) { if (multi_puzzle[cur_r][cur_c] != val) { time_t now = time(NULL); if (difftime(now, g_last_correct_time) <= 6) g_combo_count++; else g_combo_count = 1; g_last_correct_time = now; if (g_mode == MODE_1V1 && g_combo_count >= 5) { NetPacket item_pkt = { .type = PKT_C2S_ITEM }; item_pkt.payload.item.item_type = 1; item_pkt.payload.item.duration = 8; network_send(sock, &item_pkt); g_combo_count = 0; add_danmaku_to_opponent("[ INK ATTACK! ]", g_size); } } } else g_combo_count = 0;
                            NetPacket pkt_act = { .type = PKT_C2S_ACTION }; pkt_act.payload.action.r = cur_r; pkt_act.payload.action.c = cur_c; pkt_act.payload.action.val = val; network_send(sock, &pkt_act);
                            if (global_enable_animations) { g_flash_r = cur_r; g_flash_c = cur_c; if (g_mode == MODE_COOP) display_multiplayer_board(g_size, multi_puzzle, my_num_cages, my_cages, cur_r, cur_c, hints_left, -1, -1, my_player_id, max_p, 0, current_time, local_players); else display_1v1_dual_board(g_size, multi_puzzle, opp_puzzle, my_num_cages, my_cages, opp_num_cages, opp_cages, cur_r, cur_c, -1, opp_prog, my_player_id, 0, 0, current_time, local_players); draw_all_flying_danmaku(); refresh(); napms(35); g_flash_r = -1; g_flash_c = -1; }
                        }
                    }
                }
                else if (ch == '0' || ch == ' ' || ch == KEY_BACKSPACE || ch == 127) {
                    int cage_idx = -1; for (int i = 0; i < my_num_cages; i++) { for (int j = 0; j < my_cages[i].n; j++) { if (my_cages[i].coordinates[j][0] == cur_r && my_cages[i].coordinates[j][1] == cur_c) { cage_idx = i; break; } } if (cage_idx != -1) break; }
                    int owner_id = (cage_idx % max_p) + 1;
                    if (g_mode == MODE_1V1 || owner_id == my_player_id) { NetPacket pkt_act = { .type = PKT_C2S_ACTION }; pkt_act.payload.action.r = cur_r; pkt_act.payload.action.c = cur_c; pkt_act.payload.action.val = 0; network_send(sock, &pkt_act); }
                }
                else if (ch == 'q' || ch == 'Q') { NetPacket pkt_q = { .type = PKT_C2S_QUIT }; network_send(sock, &pkt_q); winner_id = -2; is_game_over = 1; break; }
                else if (ch == 'h' || ch == 'H') { if (g_mode == MODE_COOP && hints_left > 0) { NetPacket pkt_hint = { .type = PKT_C2S_HINT }; network_send(sock, &pkt_hint); } }
            }
        }

        NetPacket pkt_sync; int ret = network_receive(sock, &pkt_sync);
        if (ret == 1) {
            if (pkt_sync.type == PKT_C2S_EMOTE) add_danmaku_to_opponent(get_emote_string((EmoteType)pkt_sync.payload.emote.emote_id), g_size);
            else if (pkt_sync.type == PKT_S2C_ITEM_NOTIFY) { if (pkt_sync.payload.item.item_type == 1) g_ink_end_time = time(NULL) + pkt_sync.payload.item.duration; }
            else if (pkt_sync.type == PKT_S2C_SYNC) {
                if (pkt_sync.payload.sync.r == -2) { if (pkt_sync.payload.sync.action_player_id == my_player_id) my_prog = pkt_sync.payload.sync.c; else opp_prog = pkt_sync.payload.sync.c; }
                else if (pkt_sync.payload.sync.r == -1) hints_left = pkt_sync.payload.sync.hints_left;
                else { hints_left = pkt_sync.payload.sync.hints_left; if (g_mode == MODE_COOP || pkt_sync.payload.sync.action_player_id == my_player_id || pkt_sync.payload.sync.action_player_id == 0) multi_puzzle[pkt_sync.payload.sync.r][pkt_sync.payload.sync.c] = pkt_sync.payload.sync.val; else opp_puzzle[pkt_sync.payload.sync.r][pkt_sync.payload.sync.c] = pkt_sync.payload.sync.val; }
            } else if (pkt_sync.type == PKT_S2C_GAME_OVER) { winner_id = pkt_sync.payload.game_over.winner_id; elapsed_time = pkt_sync.payload.game_over.elapsed_time; is_game_over = 1; }
        } else if (ret == -1) break;
    }
    timeout(-1);

    if (is_game_over && winner_id >= 0) {
        for (int flash = 0; flash < 6; flash++) {
            int vic_flag = (flash % 2 == 0) ? 1 : 0;
            if (g_mode == MODE_COOP) {
                display_multiplayer_board(g_size, multi_puzzle, my_num_cages, my_cages, -1, -1, hints_left, -1, -1, my_player_id, max_p, vic_flag, elapsed_time, local_players);
                if (vic_flag) { attron(COLOR_PAIR(CP_GREEN) | A_BLINK | A_BOLD); mvprintw(LINES > 18 ? LINES - 4 : 16, 5, ">> CONGRATULATIONS! PUZZLE COMPLETED! TIME: %02d:%02d <<", elapsed_time/60, elapsed_time%60); attroff(COLOR_PAIR(CP_GREEN) | A_BLINK | A_BOLD); }
            } else {
                int my_vic = (winner_id == my_player_id) ? vic_flag : 0; int opp_vic = (winner_id != my_player_id && winner_id > 0) ? vic_flag : 0;
                display_1v1_dual_board(g_size, multi_puzzle, opp_puzzle, my_num_cages, my_cages, opp_num_cages, opp_cages, -1, -1, -1, opp_prog, my_player_id, my_vic, opp_vic, elapsed_time, local_players);
                if (vic_flag) { if (winner_id == my_player_id) { attron(COLOR_PAIR(CP_GREEN) | A_BLINK | A_BOLD); mvprintw(LINES > 18 ? LINES - 4 : 16, 5, ">> CONGRATULATIONS! YOU WON THE DUEL! TIME: %02d:%02d <<", elapsed_time/60, elapsed_time%60); attroff(COLOR_PAIR(CP_GREEN) | A_BLINK | A_BOLD); } else if (winner_id > 0) { attron(COLOR_PAIR(CP_RED) | A_BLINK | A_BOLD); mvprintw(LINES > 18 ? LINES - 4 : 16, 5, ">> YOU LOSE THE GAME! OPPONENT FINISHED FIRST! <<"); attroff(COLOR_PAIR(CP_RED) | A_BLINK | A_BOLD); } }
            }
            refresh(); napms(400);
        }
    }

    display_multiplayer_result(winner_id, my_player_id, elapsed_time, (my_prog==0&&winner_id==0?100:my_prog), (opp_prog==0&&winner_id==0?100:opp_prog), g_mode);
    if (winner_id == my_player_id) record_win(STAT_MULTI_1V1_WIN, g_size, elapsed_time); else if (winner_id == 0) record_win(STAT_MULTI_COOP, g_size, elapsed_time);
    free_grid(my_solution, g_size); free_grid(multi_puzzle, g_size); free_grid(opp_puzzle, g_size);
    if (g_mode == MODE_1V1 && opp_solution) free_grid(opp_solution, g_size);
    free_cages(my_cages, my_num_cages); if (g_mode == MODE_1V1 && opp_cages) free_cages(opp_cages, opp_num_cages);
    goto lobby_start;
}

void run_standard_solo_mode(int choice, int current_bgm, int current_diff, int current_seed, int size, int mode_flag, StatType current_game_type) {
    int num_cages = 0, hints_left = 3, loaded_elapsed = 0; int **puzzle = NULL, **solution = NULL, **draft_map = NULL, **fill_order = NULL; Cages *cages = NULL;
    if (choice == 1) { load_docx_3x3_puzzle(&puzzle, &solution, &cages, &num_cages, &size); current_game_type = STAT_TEST_3x3; }
    else if (choice == 2) { load_docx_5x5_puzzle(&puzzle, &solution, &cages, &num_cages, &size); current_game_type = STAT_TEST_5x5; }
    else if (choice == 3 || choice == 13) { srand(current_seed); generate_puzzle(size, (Difficulty)current_diff, &puzzle, &solution, &cages, &num_cages); }
    else if (choice == 6) {
        LocalSave s;
        if (load_game_from_file(&s)) {
            size = s.size; current_diff = s.diff; current_seed = s.seed; loaded_elapsed = s.elapsed_time; hints_left = s.hints_left; current_game_type = s.game_type;
            if (current_game_type == STAT_TEST_3x3) load_docx_3x3_puzzle(&puzzle, &solution, &cages, &num_cages, &size); else if (current_game_type == STAT_TEST_5x5) load_docx_5x5_puzzle(&puzzle, &solution, &cages, &num_cages, &size); else { srand(current_seed); generate_puzzle(size, (Difficulty)current_diff, &puzzle, &solution, &cages, &num_cages); }
            draft_map = create_puzzle(size); for(int i=0; i<size; i++) for(int j=0; j<size; j++) { puzzle[i][j] = s.puzzle[i][j]; draft_map[i][j] = s.draft_map[i][j]; }
        } else { clear(); printw("\n   No valid save file found! Press any key...\n"); refresh(); getch(); return; }
    }

    time_t start_t = time(NULL) - loaded_elapsed; if (global_enable_animations) { animate_board_reveal(size, num_cages, cages); start_t = time(NULL) - loaded_elapsed; }
    if (draft_map == NULL) draft_map = create_puzzle(size); fill_order = create_puzzle(size);
    int current_step = 1, cur_r = 0, cur_c = 0, is_finished = 0, is_draft = 0; undo_ptr = 0; timeout(50);
    while (!is_finished) {
        int elapsed = (int)difftime(time(NULL), start_t); display_board_multi(size, puzzle, num_cages, cages, cur_r, cur_c, hints_left, NULL, mode_flag, -1, draft_map, is_draft, elapsed);
        int ch = getch();
        if (ch != ERR) {
            if ((ch == 'w' || ch == 'W' || ch == KEY_UP) && cur_r > 0) cur_r--; else if ((ch == 's' || ch == 'S' || ch == KEY_DOWN) && cur_r < size - 1) cur_r++; else if ((ch == 'a' || ch == 'A' || ch == KEY_LEFT) && cur_c > 0) cur_c--; else if ((ch == 'd' || ch == 'D' || ch == KEY_RIGHT) && cur_c < size - 1) cur_c++;
            else if (ch == 'm' || ch == 'M') is_draft = !is_draft; else if (ch == 'u' || ch == 'U') { if (undo_ptr > 0) { UndoNode last = undo_stack[--undo_ptr]; puzzle[last.r][last.c] = last.old_v; } }
            else if (ch == 'c' || ch == 'C') { for (int _r=0; _r<size; _r++) for (int _c=0; _c<size; _c++) if (puzzle[_r][_c] != 0 || draft_map[_r][_c] != 0) { push_undo(_r, _c, puzzle[_r][_c], 0); puzzle[_r][_c] = 0; draft_map[_r][_c] = 0; fill_order[_r][_c] = 0; } }
            else if (ch >= '1' && ch <= '9') {
                int val = ch - '0';
                if (val <= size) {
                    if (is_draft) draft_map[cur_r][cur_c] ^= (1 << val);
                    else {
                        if (val == solution[cur_r][cur_c]) { if (puzzle[cur_r][cur_c] != val) { time_t now = time(NULL); if (difftime(now, g_last_correct_time) <= 6) g_combo_count++; else g_combo_count = 1; g_last_correct_time = now; } } else g_combo_count = 0;
                        push_undo(cur_r, cur_c, puzzle[cur_r][cur_c], val); puzzle[cur_r][cur_c] = val; fill_order[cur_r][cur_c] = current_step++; draft_map[cur_r][cur_c] = 0;
                        if (global_enable_animations) { g_flash_r = cur_r; g_flash_c = cur_c; display_board_multi(size, puzzle, num_cages, cages, cur_r, cur_c, hints_left, NULL, mode_flag, -1, draft_map, is_draft, elapsed); napms(35); g_flash_r = -1; g_flash_c = -1; }
                    }
                }
            }
            else if (ch == '0' || ch == ' ' || ch == KEY_BACKSPACE || ch == 127) { push_undo(cur_r, cur_c, puzzle[cur_r][cur_c], 0); puzzle[cur_r][cur_c] = 0; fill_order[cur_r][cur_c] = 0; draft_map[cur_r][cur_c] = 0; }
            else if ((ch == 'h' || ch == 'H') && hints_left > 0) { push_undo(cur_r, cur_c, puzzle[cur_r][cur_c], solution[cur_r][cur_c]); puzzle[cur_r][cur_c] = solution[cur_r][cur_c]; fill_order[cur_r][cur_c] = current_step++; hints_left--; }
            else if (ch == 'q' || ch == 'Q') {
                int q_cursor = 0, q_choice = -1;
                while(1) {
                    int box_y = LINES/2 - 4, box_x = COLS/2 - 16; attron(COLOR_PAIR(CP_CYAN) | A_BOLD); mvprintw(box_y, box_x, "+-------------------------------+"); mvprintw(box_y+1, box_x, "|        SYSTEM PAUSED          |"); mvprintw(box_y+2, box_x, "+-------------------------------+"); for(int i=3; i<=6; i++) mvprintw(box_y+i, box_x, "|                               |"); mvprintw(box_y+6, box_x, "+-------------------------------+"); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD);
                    const char* q_opts[] = {"Direct Quit", "Save and Quit", "Cancel"};
                    for(int i=0; i<3; i++) { if (i == q_cursor) { attron(COLOR_PAIR(CP_REPLAY) | A_BOLD); mvprintw(box_y+3+i, box_x+2, "> %-27s", q_opts[i]); attroff(COLOR_PAIR(CP_REPLAY) | A_BOLD); } else { attron(COLOR_PAIR(CP_WHITE) | A_BOLD); mvprintw(box_y+3+i, box_x+2, "  %-27s", q_opts[i]); attroff(COLOR_PAIR(CP_WHITE) | A_BOLD); } } refresh(); int q_ch = getch();
                    if (q_ch == 'w' || q_ch == 'W' || q_ch == KEY_UP) { q_cursor = (q_cursor > 0) ? q_cursor - 1 : 2; } else if (q_ch == 's' || q_ch == 'S' || q_ch == KEY_DOWN) { q_cursor = (q_cursor < 2) ? q_cursor + 1 : 0; } else if (q_ch == '\n' || q_ch == '\r') { q_choice = q_cursor; break; }
                }
                if (q_choice == 0) break; else if (q_choice == 1) { save_game_to_file(current_seed, size, current_diff, (int)difftime(time(NULL), start_t), hints_left, puzzle, draft_map, current_game_type); break; }
            }
            is_finished = check(size, puzzle, num_cages, cages);
        }
    }
    timeout(-1);
    if (is_finished) {
        remove(LOCAL_SAVE_FILE); int final_elapsed = (int)difftime(time(NULL), start_t); display_board_multi(size, puzzle, num_cages, cages, -1, -1, hints_left, NULL, mode_flag, -1, NULL, 0, final_elapsed); napms(300);
        record_win(current_game_type, size, final_elapsed); if (mode_flag == -3) { record_ladder(LADDER_FOG, size, current_diff, final_elapsed, get_current_username()); } else if (choice == 3 || choice == 1 || choice == 2 || choice == 13) { record_ladder(LADDER_STANDARD, size, current_diff, final_elapsed, get_current_username()); }
        int **replay_map = create_puzzle(size);
        for (int step = 1; step < current_step; step++) { int found_in_this_step = 0; for (int r = 0; r < size; r++) for (int c = 0; c < size; c++) if (fill_order[r][c] == step) { replay_map[r][c] = 1; found_in_this_step = 1; } if (found_in_this_step) { display_board_multi(size, puzzle, num_cages, cages, -1, -1, hints_left, replay_map, mode_flag, -1, NULL, 0, final_elapsed); napms(150); } } free_grid(replay_map, size);
        attron(COLOR_PAIR(CP_GREEN) | A_BOLD | A_BLINK); printw("\n   VICTORY! Time: %02d:%02d\n", final_elapsed/60, final_elapsed%60); attroff(COLOR_PAIR(CP_GREEN) | A_BOLD | A_BLINK); play_victory_music(current_bgm); printw("   Press any key to return..."); refresh(); flushinp(); getch(); play_background_music(current_bgm, global_bgm_volume);
    }
    free_grid(puzzle, size); free_grid(solution, size); free_grid(draft_map, size); free_grid(fill_order, size); free_cages(cages, num_cages);
}

// Menu Handlers
int get_main_menu_choice_scheme2(int bgm) {
    int col = 0; int row[3] = {0, 0, 0}; int max_row[3] = {7, 0, 3};
    const char* col0[] = {"3x3 Standard", "5x5 Advanced", "Random Slot", "Custom Random", "Daily Challenge", "Endless Survival", "Resume Game", "Tutorial"};
    const char* col1[] = {"Join Multiplayer"};
    const char* col2[] = {"Trophies", "Leaderboard", "Settings", "Exit Game"};

    timeout(100);
    while (1) {
        clear(); attron(COLOR_PAIR(CP_BLUE) | A_BOLD); mvprintw(2, 6, "/========================= SELECT YOUR GAME MODE =========================\\"); attroff(COLOR_PAIR(CP_BLUE) | A_BOLD);
        attron(COLOR_PAIR(col == 0 ? CP_CYAN : CP_WHITE) | A_BOLD); mvprintw(4, 5, "+----------------------+"); mvprintw(5, 5, "|     [SOLO PLAY]      |"); mvprintw(6, 5, "|                      |");
        for (int i=0; i<=7; i++) { if (col == 0 && row[0] == i) { attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); mvprintw(7+i, 5, "| > %-18s |", col0[i]); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD); attron(COLOR_PAIR(CP_CYAN) | A_BOLD); } else mvprintw(7+i, 5, "|   %-18s |", col0[i]); }
        mvprintw(15, 5, "+----------------------+"); attroff(COLOR_PAIR(col == 0 ? CP_CYAN : CP_WHITE) | A_BOLD);
        attron(COLOR_PAIR(col == 1 ? CP_RED : CP_WHITE) | A_BOLD); mvprintw(4, 29, "+----------------------+"); mvprintw(5, 29, "|     [NETWORK VS]     |"); mvprintw(6, 29, "|                      |");
        if (col == 1 && row[1] == 0) { attron(COLOR_PAIR(CP_YELLOW) | A_BLINK | A_BOLD); mvprintw(7, 29, "| > %-18s |", col1[0]); attroff(COLOR_PAIR(CP_YELLOW) | A_BLINK | A_BOLD); attron(COLOR_PAIR(CP_RED) | A_BOLD); } else mvprintw(7, 29, "|   %-18s |", col1[0]);
        for(int i=1; i<=7; i++) mvprintw(7+i, 29, "|                      |"); mvprintw(15, 29, "+----------------------+"); attroff(COLOR_PAIR(col == 1 ? CP_RED : CP_WHITE) | A_BOLD);
        attron(COLOR_PAIR(col == 2 ? CP_GREEN : CP_WHITE) | A_BOLD); mvprintw(4, 53, "+----------------------+"); mvprintw(5, 53, "|     [SYSTEM CFG]     |"); mvprintw(6, 53, "|                      |");
        for (int i=0; i<=3; i++) { if (col == 2 && row[2] == i) { attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); mvprintw(7+i, 53, "| > %-18s |", col2[i]); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD); attron(COLOR_PAIR(CP_GREEN) | A_BOLD); } else mvprintw(7+i, 53, "|   %-18s |", col2[i]); }
        mvprintw(11, 53, "|                      |"); mvprintw(12, 53, "|                      |"); mvprintw(13, 53, "|                      |"); mvprintw(14, 53, "|                      |"); mvprintw(15, 53, "+----------------------+"); attroff(COLOR_PAIR(col == 2 ? CP_GREEN : CP_WHITE) | A_BOLD);
        attron(COLOR_PAIR(CP_BLUE) | A_BOLD); mvprintw(17, 6, "\\=========================================================================/"); attroff(COLOR_PAIR(CP_BLUE) | A_BOLD);
        if (global_enable_animations) { char eq[16]; for(int i=0; i<15; i++) eq[i] = (rand()%3==0) ? '|' : (rand()%2==0 ? ':' : '.'); eq[15] = '\0'; attron(COLOR_PAIR(CP_GREEN)); mvprintw(19, 55, "[ %s ]", eq); attroff(COLOR_PAIR(CP_GREEN)); }
        attron(COLOR_PAIR(CP_MAGENTA)); mvprintw(19, 6, "USER: %-10s | BGM: %02d | [W/A/S/D] SELECT", get_current_username(), bgm); attroff(COLOR_PAIR(CP_MAGENTA)); refresh();
        int ch = getch(); if (ch == ERR) continue;
        if (ch == 'w' || ch == 'W' || ch == KEY_UP) row[col] = (row[col] > 0) ? row[col] - 1 : max_row[col];
        else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) row[col] = (row[col] < max_row[col]) ? row[col] + 1 : 0;
        else if (ch == 'a' || ch == 'A' || ch == KEY_LEFT) col = (col > 0) ? col - 1 : 2;
        else if (ch == 'd' || ch == 'D' || ch == KEY_RIGHT) col = (col < 2) ? col + 1 : 0;
        else if (ch == '\n' || ch == '\r') { timeout(-1); if (col == 0) { int map[] = {1, 2, 3, 13, 4, 5, 6, 12}; return map[row[0]]; } if (col == 1) return 9; if (col == 2) { int map[] = {7, 8, 10, 11}; return map[row[2]]; } }
    }
}

int get_main_menu_choice_scheme6(int bgm) {
    int cursor = 0; int map[] = {1, 2, 3, 13, 4, 5, 6, 7, 8, 9, 10, 11, 12};
    const char* options[] = { "01. 3x3 STANDARD TEST", "02. 5x5 ADVANCED TEST", "03. RANDOM SLOT MACHINE", "04. CUSTOM RANDOM", "05. DAILY CHALLENGE", "06. ENDLESS SURVIVAL", "07. RESUME SESSION", "08. TROPHY VAULT", "09. LEADERBOARD", "10. ESTABLISH TCP/IP LINK", "11. SYSTEM SETTINGS", "12. TERMINATE OS", "13. TUTORIAL SIMULATION" };
    const char* descriptions[] = { "Initiate an isolated 3x3 matrix test.\nIdeal for quick cognitive warmups.", "Initiate a 5x5 matrix test.\nStandard difficulty parameters applied.", "Slot Machine randomizer!\nRolls a random Grid Size and Mode.", "Customize your own puzzle.\nSelect specific Grid Size and Difficulty.", "3-Stage progressive challenge.\nHints disabled. Global registry.", "Beat the clock! Solve matrices rapidly\nto earn more time. Scales with size.", "Restore the last suspended session\nfrom local encrypted storage.", "Access local achievement records\nand historical completion metrics.", "Access the global daily rankings\nand competitor analytics.", "Initialize network protocols for\nCoop Relay or 1V1 Duel scenarios.", "Modify BGM, UI Theme, Animations.\nAccess core system configurations.", "Safely terminate KenKen OS\nand return to standard terminal.", "Holo-Deck simulation for new users.\nLearn the basics of KenKen." };
    timeout(100);
    while(1) {
        clear(); attron(COLOR_PAIR(CP_CYAN) | A_BOLD); mvprintw(1, 2, "[ KENKEN OS v2.0 ] //////////////////////////////////////////////////"); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD);
        for (int i=3; i<=20; i++) mvprintw(i, 34, "|"); mvprintw(3, 4, "[ MODULE SELECT ]"); mvprintw(3, 37, "[ TARGET PARAMETERS ]");
        for (int i=0; i<13; i++) { if (i == cursor) { attron(COLOR_PAIR(CP_REPLAY) | A_BOLD); mvprintw(5 + i, 3, "> %-28s", options[i]); attroff(COLOR_PAIR(CP_REPLAY) | A_BOLD); } else { attron(COLOR_PAIR(CP_WHITE)); mvprintw(5 + i, 3, "  %-28s", options[i]); attroff(COLOR_PAIR(CP_WHITE)); } }
        attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); mvprintw(5, 37, "MODULE: %s", options[cursor]); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD);
        attron(COLOR_PAIR(CP_WHITE)); int desc_y = 7; char desc_copy[256]; strcpy(desc_copy, descriptions[cursor]); char *line = strtok(desc_copy, "\n"); while(line != NULL) { mvprintw(desc_y++, 37, "%s", line); line = strtok(NULL, "\n"); } attroff(COLOR_PAIR(CP_WHITE));
        attron(COLOR_PAIR(CP_GREEN) | A_BLINK | A_BOLD); mvprintw(16, 37, ">> PRESS [ENTER] TO INITIATE <<"); attroff(COLOR_PAIR(CP_GREEN) | A_BLINK | A_BOLD);
        attron(COLOR_PAIR(CP_CYAN) | A_BOLD); mvprintw(21, 2, "/////////////////////////////////////////////////////////////////////"); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD);
        if (global_enable_animations) { char eq[16]; for(int i=0; i<15; i++) eq[i] = (rand()%3==0) ? '|' : (rand()%2==0 ? ':' : '.'); eq[15] = '\0'; attron(COLOR_PAIR(CP_GREEN)); mvprintw(22, 52, "EQ:[ %s ]", eq); attroff(COLOR_PAIR(CP_GREEN)); }
        attron(COLOR_PAIR(CP_MAGENTA)); mvprintw(22, 2, " UID: %-10s | BGM TRACK: %02d | STATUS: STANDBY", get_current_username(), bgm); attroff(COLOR_PAIR(CP_MAGENTA)); refresh();
        int ch = getch(); if (ch == ERR) continue;
        if (ch == 'w' || ch == 'W' || ch == KEY_UP) cursor = (cursor > 0) ? cursor - 1 : 12;
        else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) cursor = (cursor < 12) ? cursor + 1 : 0;
        else if (ch == '\n' || ch == '\r') { timeout(-1); return map[cursor]; }
    }
}

void handle_bgm_player(int *current_bgm) {
    int temp_track = *current_bgm;
    while (1) {
        clear(); attron(COLOR_PAIR(CP_BLUE) | A_BOLD); printw("\n=================================================\n                 BGM MUSIC PLAYER                \n=================================================\n\n"); attroff(COLOR_PAIR(CP_BLUE) | A_BOLD);
        int is_playing = (temp_track == *current_bgm); attron(COLOR_PAIR(is_playing ? CP_GREEN : CP_WHITE) | A_BOLD);
        printw("    _________________________________________\n   /                                         \\\n  |    ___________________________________    |\n  |   |                                   |   |\n");
        const char *t_name = track_names[temp_track]; int len = strlen(t_name);
        if (is_playing) { int total_str_len = len + 4; int pad_l = (35 - total_str_len) / 2; int pad_r = 35 - total_str_len - pad_l; printw("  |   |%*s> %s <%*s|   |\n", pad_l, "", t_name, pad_r, ""); } else { int pad_l = (35 - len) / 2; int pad_r = 35 - len - pad_l; printw("  |   |%*s%s%*s|   |\n", pad_l, "", t_name, pad_r, ""); }
        printw("  |   |___________________________________|   |\n  |                                           |\n  |      (O)                         (O)      |\n  |         |_____|_____|_____|_____|         |\n   \\_________________________________________/\n\n"); attroff(COLOR_PAIR(is_playing ? CP_GREEN : CP_WHITE) | A_BOLD);
        if (is_playing) { attron(COLOR_PAIR(CP_GREEN) | A_BLINK | A_BOLD); printw("               [  NOW PLAYING... ]               \n"); attroff(COLOR_PAIR(CP_GREEN) | A_BLINK | A_BOLD); } else printw("\n");
        attron(COLOR_PAIR(CP_CYAN) | A_BOLD); printw("\n                   VOLUME: %.1f                   \n\n", global_bgm_volume); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD);
        attron(COLOR_PAIR(CP_YELLOW)); printw("[Left/Right] Track | [Up/Down] Vol | [Enter] Play | [Q] Quit\n"); attroff(COLOR_PAIR(CP_YELLOW)); refresh();
        int m_key = getch();
        if (m_key == 'a' || m_key == 'A' || m_key == KEY_LEFT) { temp_track = (temp_track > 0) ? temp_track - 1 : 5; } else if (m_key == 'd' || m_key == 'D' || m_key == KEY_RIGHT) { temp_track = (temp_track < 5) ? temp_track + 1 : 0; }
        else if (m_key == 'w' || m_key == 'W' || m_key == KEY_UP) { if (global_bgm_volume < 2.0) global_bgm_volume += 0.2; if (is_playing) play_background_music(*current_bgm, global_bgm_volume); }
        else if (m_key == 's' || m_key == 'S' || m_key == KEY_DOWN) { if (global_bgm_volume > 0.2) global_bgm_volume -= 0.2; if (is_playing) play_background_music(*current_bgm, global_bgm_volume); }
        else if (m_key == '\n' || m_key == '\r') { *current_bgm = temp_track; play_background_music(*current_bgm, global_bgm_volume); } else if (m_key == 'q' || m_key == 'Q') break;
    }
}

void handle_settings_menu(int *current_bgm, int *current_theme) {
    int cursor = 0;
    while(1) {
        clear(); attron(COLOR_PAIR(CP_CYAN) | A_BOLD); mvprintw(5, 15, "=================================================="); mvprintw(6, 15, "              [ SYSTEM CONFIGURATION ]            "); mvprintw(7, 15, "=================================================="); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD);
        const char* opts[] = { "1. Audio Protocol (BGM Setup)", "2. Switch User Identity", "3. Toggle UI Theme", "4. Toggle Entry Animations", "5. Return to Main Menu" };
        for(int i = 0; i < 5; i++) {
            if(i == cursor) { attron(COLOR_PAIR(CP_REPLAY) | A_BOLD); mvprintw(10 + i * 2, 20, "> %-30s", opts[i]); if(i == 2) printw(" [%s]", *current_theme == 6 ? "Tactical HUD" : "Arcade Roster"); if(i == 3) printw(" [%s]", global_enable_animations ? "ON" : "OFF"); attroff(COLOR_PAIR(CP_REPLAY) | A_BOLD); }
            else { attron(COLOR_PAIR(CP_WHITE)); mvprintw(10 + i * 2, 20, "  %-30s", opts[i]); if(i == 2) printw(" [%s]", *current_theme == 6 ? "Tactical HUD" : "Arcade Roster"); if(i == 3) printw(" [%s]", global_enable_animations ? "ON" : "OFF"); attroff(COLOR_PAIR(CP_WHITE)); }
        }
        refresh(); int ch = getch();
        if (ch == 'w' || ch == 'W' || ch == KEY_UP) cursor = (cursor > 0) ? cursor - 1 : 4; else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) cursor = (cursor < 4) ? cursor + 1 : 0;
        else if (ch == '\n' || ch == '\r') {
            if (cursor == 0) handle_bgm_player(current_bgm); else if (cursor == 1) select_user_profile(); else if (cursor == 2) *current_theme = (*current_theme == 6) ? 2 : 6; else if (cursor == 3) global_enable_animations = !global_enable_animations; else if (cursor == 4) break;
        }
    }
}

// main function
int main() {
    initscr(); cbreak(); noecho(); curs_set(0); keypad(stdscr, TRUE); start_color();
    init_pair(CP_CYAN, COLOR_CYAN, COLOR_BLACK); init_pair(CP_YELLOW, COLOR_YELLOW, COLOR_BLACK); init_pair(CP_BLUE, COLOR_BLUE, COLOR_BLACK); init_pair(CP_WHITE, COLOR_WHITE, COLOR_BLACK); init_pair(CP_MAGENTA, COLOR_MAGENTA, COLOR_BLACK); init_pair(CP_GREEN, COLOR_GREEN, COLOR_BLACK); init_pair(CP_CURSOR, COLOR_WHITE, COLOR_BLUE); init_pair(CP_REPLAY, COLOR_BLACK, COLOR_GREEN); init_pair(CP_RED, COLOR_RED, COLOR_BLACK);
    int current_bgm = 1, current_ui_theme = 6;
    play_background_music(current_bgm, global_bgm_volume); select_user_profile();

    while (1) {
        g_combo_count = 0; g_last_correct_time = 0; g_ink_end_time = 0; int choice;
        if (current_ui_theme == 6) choice = get_main_menu_choice_scheme6(current_bgm); else choice = get_main_menu_choice_scheme2(current_bgm);

        if (choice == 11) break;
        if (choice == 10) { handle_settings_menu(&current_bgm, &current_ui_theme); continue; }
        if (choice == 7) { trigger_glitch_transition(); display_stats(); continue; }
        if (choice == 8) { trigger_glitch_transition(); display_ladder_board(); continue; }
        if (choice == 13) {
            trigger_glitch_transition(); int input_diff = 2; int diff_colors[] = {CP_GREEN, CP_YELLOW, CP_RED};
            while(1) {
                clear(); attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); mvprintw(LINES/2 - 4, 10, "=== CUSTOM RANDOM PUZZLE ==="); mvprintw(LINES/2 - 2, 10, "Select Difficulty:"); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD);
                const char* diffs[] = {"Easy", "Normal", "Hard"};
                for(int i = 0; i < 3; i++) { int color = diff_colors[i]; if (i + 1 == input_diff) { attron(COLOR_PAIR(color) | A_BOLD | A_REVERSE); mvprintw(LINES/2 + i, 15, "  > %-8s", diffs[i]); attroff(COLOR_PAIR(color) | A_BOLD | A_REVERSE); } else { attron(COLOR_PAIR(color) | A_BOLD); mvprintw(LINES/2 + i, 15, "    %-8s", diffs[i]); attroff(COLOR_PAIR(color) | A_BOLD); } }
                refresh(); int ch = getch(); if (ch == 'w' || ch == 'W' || ch == KEY_UP) input_diff = (input_diff > 1) ? input_diff - 1 : 3; else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) input_diff = (input_diff < 3) ? input_diff + 1 : 1; else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) break;
            }
            int input_size = 5;
            while(1) {
                clear(); attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); mvprintw(LINES/2 - 6, 10, "=== CUSTOM RANDOM PUZZLE ==="); mvprintw(LINES/2 - 4, 10, "Select Grid Size:"); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD);
                for(int i = 3; i <= 9; i++) { if (i == input_size) { attron(COLOR_PAIR(CP_REPLAY) | A_BOLD); mvprintw(LINES/2 + i - 5, 15, "  > %d x %d  ", i, i); attroff(COLOR_PAIR(CP_REPLAY) | A_BOLD); } else { attron(COLOR_PAIR(CP_WHITE) | A_BOLD); mvprintw(LINES/2 + i - 5, 15, "    %d x %d  ", i, i); attroff(COLOR_PAIR(CP_WHITE) | A_BOLD); } }
                attron(COLOR_PAIR(CP_CYAN) | A_BOLD); int visual_start_y = LINES/2 - 4; int visual_start_x = 35; for (int r = 0; r < input_size; r++) { mvprintw(visual_start_y + r, visual_start_x, ""); for (int c = 0; c < input_size; c++) printw("[ ]"); } attroff(COLOR_PAIR(CP_CYAN) | A_BOLD); refresh();
                int ch = getch(); if (ch == 'w' || ch == 'W' || ch == KEY_UP) input_size = (input_size > 3) ? input_size - 1 : 9; else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) input_size = (input_size < 9) ? input_size + 1 : 3; else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) break;
            }
            int input_mode = 0;
            while(1) {
                clear(); attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); mvprintw(LINES/2 - 6, 10, "=== CUSTOM RANDOM PUZZLE ==="); mvprintw(LINES/2 - 4, 10, "Select Play Mode:"); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD); const char* m_opts[] = {"Standard Vision", "Tactical Fog of War"};
                for(int i = 0; i < 2; i++) { if (i == input_mode) { attron(COLOR_PAIR(CP_REPLAY) | A_BOLD); mvprintw(LINES/2 + i - 2, 15, "  > %s  ", m_opts[i]); attroff(COLOR_PAIR(CP_REPLAY) | A_BOLD); } else { attron(COLOR_PAIR(CP_WHITE) | A_BOLD); mvprintw(LINES/2 + i - 2, 15, "    %s  ", m_opts[i]); attroff(COLOR_PAIR(CP_WHITE) | A_BOLD); } }
                attron(COLOR_PAIR(CP_CYAN)); if (input_mode == 0) mvprintw(LINES/2 + 2, 10, "[INFO] Standard Rules. Full grid visibility."); else mvprintw(LINES/2 + 2, 10, "[INFO] Tactical Fog! Only cells near your cursor are visible."); attroff(COLOR_PAIR(CP_CYAN)); refresh();
                int ch = getch(); if (ch == 'w' || ch == 'W' || ch == KEY_UP) input_mode = (input_mode > 0) ? input_mode - 1 : 1; else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) input_mode = (input_mode < 1) ? input_mode + 1 : 0; else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) break;
            }
            StatType type = (input_diff == 1) ? STAT_RANDOM_EASY : ((input_diff == 2) ? STAT_RANDOM_NORMAL : STAT_RANDOM_HARD);
            run_standard_solo_mode(13, current_bgm, input_diff, time(NULL), input_size, (input_mode == 1 ? -3 : -1), type); continue;
        }

        if (choice == 3) {
            trigger_glitch_transition(); int input_diff = 2; int diff_colors[] = {CP_GREEN, CP_YELLOW, CP_RED};
            while(1) {
                clear(); attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); mvprintw(LINES/2 - 4, 10, "=== RANDOM PUZZLE SLOT ==="); mvprintw(LINES/2 - 2, 10, "Select Difficulty First:"); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD);
                const char* diffs[] = {"Easy", "Normal", "Hard"};
                for(int i = 0; i < 3; i++) { int color = diff_colors[i]; if (i + 1 == input_diff) { attron(COLOR_PAIR(color) | A_BOLD | A_REVERSE); mvprintw(LINES/2 + i, 15, "  > %-8s", diffs[i]); attroff(COLOR_PAIR(color) | A_BOLD | A_REVERSE); } else { attron(COLOR_PAIR(color) | A_BOLD); mvprintw(LINES/2 + i, 15, "    %-8s", diffs[i]); attroff(COLOR_PAIR(color) | A_BOLD); } }
                refresh(); int ch = getch(); if (ch == 'w' || ch == 'W' || ch == KEY_UP) input_diff = (input_diff > 1) ? input_diff - 1 : 3; else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) input_diff = (input_diff < 3) ? input_diff + 1 : 1; else if (ch == '\n' || ch == '\r' || ch == KEY_ENTER) break;
            }
            int final_size = 3, final_mode = 0; const char* modes[] = {"STANDARD  ", "FOG OF WAR", "ENDLESS   "};
            clear(); attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); mvprintw(LINES/2 - 6, COLS/2 - 16, "=== RANDOMIZER INITIATED ==="); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD); attron(COLOR_PAIR(CP_GREEN) | A_BLINK | A_BOLD); mvprintw(LINES/2 + 4, COLS/2 - 12, ">> PRESS ENTER TO SPIN <<"); attroff(COLOR_PAIR(CP_GREEN) | A_BLINK | A_BOLD); attron(COLOR_PAIR(CP_CYAN) | A_BOLD); mvprintw(LINES/2 - 3, COLS/2 - 14, "+---------+--------------+"); mvprintw(LINES/2 - 2, COLS/2 - 14, "|  SIZE   |     MODE     |"); mvprintw(LINES/2 - 1, COLS/2 - 14, "+---------+--------------+"); mvprintw(LINES/2, COLS/2 - 14, "|   ?x?   |  ??????????  |"); mvprintw(LINES/2 + 1, COLS/2 - 14, "+---------+--------------+"); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD); refresh();
            while (1) { int ch = getch(); if (ch == '\n' || ch == '\r') break; }
            move(LINES/2 + 4, 0); clrtoeol(); int delay = 20, size_roll = 5, mode_roll = 0;
            for (int step = 0; step < 90; step++) {
                if (step < 50) size_roll = (rand() % 7) + 3; if (step < 80) mode_roll = rand() % 3;
                attron(COLOR_PAIR(CP_CYAN) | A_BOLD); mvprintw(LINES/2 - 3, COLS/2 - 14, "+---------+--------------+"); mvprintw(LINES/2 - 2, COLS/2 - 14, "|  SIZE   |     MODE     |"); mvprintw(LINES/2 - 1, COLS/2 - 14, "+---------+--------------+");
                if (step < 50) attron(A_DIM); else attron(COLOR_PAIR(CP_GREEN) | A_BOLD); mvprintw(LINES/2, COLS/2 - 14, "|   %dx%d   |", size_roll, size_roll); if (step < 50) attroff(A_DIM); else attroff(COLOR_PAIR(CP_GREEN) | A_BOLD);
                attron(COLOR_PAIR(CP_CYAN) | A_BOLD); if (step < 80) attron(A_DIM); else attron(COLOR_PAIR(CP_GREEN) | A_BOLD); mvprintw(LINES/2, COLS/2 - 3, "  %-10s  |", modes[mode_roll]); if (step < 80) attroff(A_DIM); else attroff(COLOR_PAIR(CP_GREEN) | A_BOLD);
                attron(COLOR_PAIR(CP_CYAN) | A_BOLD); mvprintw(LINES/2 + 1, COLS/2 - 14, "+---------+--------------+"); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD); refresh(); napms(delay); if (step > 40) delay += 3;
            }
            attron(COLOR_PAIR(CP_GREEN) | A_BLINK | A_BOLD); mvprintw(LINES/2 + 4, COLS/2 - 10, ">> TARGET LOCKED <<"); attroff(COLOR_PAIR(CP_GREEN) | A_BLINK | A_BOLD); refresh(); napms(1500);
            if (mode_roll == 2) run_endless_mode(1, size_roll, current_bgm); else { StatType type = (input_diff == 1) ? STAT_RANDOM_EASY : ((input_diff == 2) ? STAT_RANDOM_NORMAL : STAT_RANDOM_HARD); run_standard_solo_mode(3, current_bgm, input_diff, time(NULL), size_roll, (mode_roll == 1 ? -3 : -1), type); }
            continue;
        }
        switch (choice) {
            case 12: run_tutorial_mode(current_bgm); break;
            case 5: run_endless_mode(0, 4, current_bgm); break;
            case 9: run_multiplayer_mode(current_bgm); break;
            case 4: launch_daily_challenge_menu(current_bgm); break;
            case 1: run_standard_solo_mode(1, current_bgm, DIFFICULTY_NORMAL, time(NULL), 3, -1, STAT_TEST_3x3); break;
            case 2: run_standard_solo_mode(2, current_bgm, DIFFICULTY_NORMAL, time(NULL), 5, -1, STAT_TEST_5x5); break;
            case 6: run_standard_solo_mode(6, current_bgm, DIFFICULTY_NORMAL, time(NULL), 0, -1, STAT_TEST_3x3); break;
        }
    }
    stop_background_music(); endwin(); return 0;
}
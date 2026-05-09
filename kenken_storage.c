#include <stdio.h>
#include <string.h>
#include <time.h>
#include <ncurses.h>
#include "kenken.h"

#define STATS_FILE "kenken_profiles.txt"
#define LADDER_FILE "global_ladder.txt"
#define LOCAL_SAVE_FILE "kenken_resume.dat"
#define MAX_USERS 10
#define MAX_NAME_LEN 32

static UserProfile users[MAX_USERS];
static int num_users = 0;
static int current_user_idx = -1;

unsigned int get_today_seed() {
    time_t now = time(NULL);
    struct tm *t = localtime(&now);
    return (t->tm_year + 1900) * 10000 + (t->tm_mon + 1) * 100 + t->tm_mday;
}

unsigned int add_days_to_seed(unsigned int seed, int days) {
    struct tm t;
    memset(&t, 0, sizeof(struct tm));
    t.tm_year = (seed / 10000) - 1900;
    t.tm_mon = ((seed % 10000) / 100) - 1;
    t.tm_mday = seed % 100;
    t.tm_mday += days;
    mktime(&t); 
    return (t.tm_year + 1900) * 10000 + (t.tm_mon + 1) * 100 + t.tm_mday;
}

static int ladder_entry_matches_filter(const LadderEntry *e, LadderMode c_mode, int c_size, int c_diff, unsigned int c_date) {
    if (e->mode != (int)c_mode) return 0;
    if (c_mode == LADDER_DAILY) {
        if (e->size != c_date) return 0; 
        return 1;
    }
    if (c_mode == LADDER_ENDLESS) return e->size == c_size;
    return e->size == c_size && e->difficulty == c_diff;
}

void load_stats() {
    FILE *file = fopen(STATS_FILE, "r");
    num_users = 0;
    if (file) {
        if (fscanf(file, "%d\n", &num_users) == 1) {
            if (num_users > MAX_USERS) num_users = MAX_USERS;
            for (int i = 0; i < num_users; i++) {
                fgets(users[i].name, MAX_NAME_LEN, file);
                users[i].name[strcspn(users[i].name, "\r\n")] = 0;

                if (fscanf(file, "%d %d %d %d %d %d %d\n",
                    &users[i].stats[0], &users[i].stats[1], &users[i].stats[2], &users[i].stats[3],
                    &users[i].stats[4], &users[i].stats[5], &users[i].stats[6]) != 7) {
                    memset(users[i].stats, 0, sizeof(users[i].stats));
                }

                if (fscanf(file, "%u %d %d\n", &users[i].last_daily_seed, &users[i].daily_clears, &users[i].daily_time) != 3) {
                    users[i].last_daily_seed = 0;
                    users[i].daily_clears = 0;
                    users[i].daily_time = 0;
                }

                for (int j = 0; j < 5; j++) {
                    int t_type;
                    if (fscanf(file, "%d %d %d\n", &users[i].top_records[j].time_seconds, &users[i].top_records[j].size, &t_type) == 3) {
                        users[i].top_records[j].type = (StatType)t_type;
                    } else {
                        users[i].top_records[j].time_seconds = 0;
                    }
                }
            }
        }
        fclose(file);
    }
}

void save_stats() {
    FILE *file = fopen(STATS_FILE, "w");
    if (file) {
        fprintf(file, "%d\n", num_users);
        for (int i = 0; i < num_users; i++) {
            fprintf(file, "%s\n", users[i].name);
            fprintf(file, "%d %d %d %d %d %d %d\n",
                    users[i].stats[0], users[i].stats[1], users[i].stats[2], users[i].stats[3],
                    users[i].stats[4], users[i].stats[5], users[i].stats[6]);
            fprintf(file, "%u %d %d\n", users[i].last_daily_seed, users[i].daily_clears, users[i].daily_time);
            for (int j = 0; j < 5; j++) {
                fprintf(file, "%d %d %d\n", users[i].top_records[j].time_seconds, users[i].top_records[j].size, (int)users[i].top_records[j].type);
            }
        }
        fclose(file);
    }
}

static void sync_profile_to_server() {
    if (current_user_idx < 0) return;
    char *server_ip = network_discover_lan_server();
    if (server_ip != NULL) {
        int sock = network_connect(server_ip, DEFAULT_SERVER_PORT);
        if (sock >= 0) {
            NetPacket pkt = { .type = PKT_C2S_SYNC_PROFILE };
            pkt.payload.profile_data = users[current_user_idx];
            network_send(sock, &pkt);
            network_close(sock);
        }
    }
}

void select_user_profile() {
    load_stats();
    int cursor = 0;
    while (1) {
        int max_cursor = num_users;
        if (num_users >= MAX_USERS) max_cursor = MAX_USERS - 1;

        clear();
        attron(COLOR_PAIR(CP_BLUE) | A_BOLD);
        printw("\n=================================================\n");
        printw("              SELECT PLAYER PROFILE\n");
        printw("=================================================\n\n");
        attroff(COLOR_PAIR(CP_BLUE) | A_BOLD);

        for (int i = 0; i < num_users; i++) {
            if (cursor == i) {
                attron(COLOR_PAIR(CP_CURSOR) | A_BOLD); printw("  > Profile %d: %s \n", i + 1, users[i].name); attroff(COLOR_PAIR(CP_CURSOR) | A_BOLD);
            } else {
                attron(COLOR_PAIR(CP_WHITE)); printw("    Profile %d: %s \n", i + 1, users[i].name); attroff(COLOR_PAIR(CP_WHITE));
            }
        }

        if (num_users < MAX_USERS) {
            if (cursor == num_users) { attron(COLOR_PAIR(CP_CURSOR) | A_BOLD); printw("\n  > [ CREATE NEW PROFILE ] \n"); attroff(COLOR_PAIR(CP_CURSOR) | A_BOLD); }
            else { attron(COLOR_PAIR(CP_GREEN) | A_BOLD); printw("\n    [ CREATE NEW PROFILE ] \n"); attroff(COLOR_PAIR(CP_GREEN) | A_BOLD); }
        }

        attron(COLOR_PAIR(CP_YELLOW)); printw("\n\n[W/S/Up/Down] Navigate | [Enter] Select | [X/Del] Delete\n"); attroff(COLOR_PAIR(CP_YELLOW)); refresh();

        int ch = getch();
        if (ch == 'w' || ch == 'W' || ch == KEY_UP) { if (cursor > 0) cursor--; }
        else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) { if (cursor < max_cursor) cursor++; }
        else if (ch == 'x' || ch == 'X' || ch == KEY_BACKSPACE || ch == KEY_DC || ch == 127) {
            if (cursor < num_users) {
                int d_cursor = 0, delete_confirmed = 0;
                while (1) {
                    clear(); attron(COLOR_PAIR(CP_RED) | A_BOLD);
                    mvprintw(LINES/2 - 4, 10, "=================================================");
                    mvprintw(LINES/2 - 3, 10, "                 DELETE PROFILE                  ");
                    mvprintw(LINES/2 - 2, 10, "=================================================");
                    mvprintw(LINES/2, 10, "  Are you sure you want to delete profile: '%s'?", users[cursor].name);
                    mvprintw(LINES/2 + 1, 10, "  This action cannot be undone."); attroff(COLOR_PAIR(CP_RED) | A_BOLD);

                    const char* d_opts[] = {"No, Keep Profile", "Yes, Delete Profile"};
                    for (int i = 0; i < 2; i++) {
                        if (d_cursor == i) { attron(COLOR_PAIR(CP_REPLAY) | A_BOLD); mvprintw(LINES/2 + 3 + i, 12, "  > %-20s", d_opts[i]); attroff(COLOR_PAIR(CP_REPLAY) | A_BOLD); }
                        else { attron(COLOR_PAIR(CP_WHITE) | A_BOLD); mvprintw(LINES/2 + 3 + i, 12, "    %-20s", d_opts[i]); attroff(COLOR_PAIR(CP_WHITE) | A_BOLD); }
                    } refresh();
                    int resp = getch();
                    if (resp == 'w' || resp == 'W' || resp == KEY_UP) { if (d_cursor > 0) d_cursor--; }
                    else if (resp == 's' || resp == 'S' || resp == KEY_DOWN) { if (d_cursor < 1) d_cursor++; }
                    else if (resp == '\n' || resp == '\r' || resp == KEY_ENTER) { if (d_cursor == 1) delete_confirmed = 1; break; }
                }
                if (delete_confirmed) { for (int i = cursor; i < num_users - 1; i++) users[i] = users[i + 1]; num_users--; save_stats(); if (cursor >= num_users && cursor > 0) cursor--; }
            }
        } else if (ch == '\n' || ch == '\r') {
            if (cursor == num_users && num_users < MAX_USERS) {
                clear(); attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); printw("\n  Enter new profile name: "); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD);
                echo(); curs_set(1); char new_name[MAX_NAME_LEN]; getnstr(new_name, MAX_NAME_LEN - 1); curs_set(0); noecho();
                if (strlen(new_name) > 0) {
                    strcpy(users[num_users].name, new_name); memset(users[num_users].stats, 0, sizeof(users[num_users].stats)); memset(users[num_users].top_records, 0, sizeof(users[num_users].top_records));
                    users[num_users].last_daily_seed = 0; users[num_users].daily_clears = 0; users[num_users].daily_time = 0;
                    current_user_idx = num_users; num_users++; save_stats(); break;
                }
            } else if (cursor < num_users) { current_user_idx = cursor; break; }
        }
    }
}

const char* get_current_username() {
    if (current_user_idx >= 0 && current_user_idx < num_users) return users[current_user_idx].name;
    return "Unknown";
}

void record_win(StatType type, int size, int time_seconds) {
    if (type < 0 || type > 6 || current_user_idx < 0) return;
    users[current_user_idx].stats[type]++;
    for (int i = 0; i < 5; i++) {
        if (users[current_user_idx].top_records[i].time_seconds == 0 || time_seconds < users[current_user_idx].top_records[i].time_seconds) {
            for (int j = 4; j > i; j--) users[current_user_idx].top_records[j] = users[current_user_idx].top_records[j-1];
            users[current_user_idx].top_records[i].time_seconds = time_seconds; users[current_user_idx].top_records[i].size = size; users[current_user_idx].top_records[i].type = type;
            break;
        }
    }
    save_stats(); sync_profile_to_server();
}

void record_daily(unsigned int seed, int clears, int time_seconds) {
    if (current_user_idx < 0) return;
    if (users[current_user_idx].last_daily_seed != seed || clears > users[current_user_idx].daily_clears || (clears == users[current_user_idx].daily_clears && time_seconds < users[current_user_idx].daily_time)) {
        users[current_user_idx].last_daily_seed = seed; users[current_user_idx].daily_clears = clears; users[current_user_idx].daily_time = time_seconds;
        save_stats(); sync_profile_to_server();
    }
}

static const char* get_type_name(StatType type) {
    switch(type) {
        case STAT_TEST_3x3: return "3x3 TEST"; case STAT_TEST_5x5: return "5x5 TEST"; case STAT_RANDOM_EASY: return "RND: EASY"; case STAT_RANDOM_NORMAL: return "RND: NORMAL"; case STAT_RANDOM_HARD: return "RND: HARD"; case STAT_MULTI_COOP: return "COOP WIN"; case STAT_MULTI_1V1_WIN: return "1V1 WIN"; default: return "UNKNOWN";
    }
}

void display_stats() {
    if (current_user_idx < 0) return;
    timeout(-1); flushinp(); clear();

    attron(COLOR_PAIR(CP_CYAN) | A_BOLD);
    printw("\n"); printw("  _  __  _____  _   _  _  __  _____  _   _ \n"); printw(" | |/ / | ____|| \\ | || |/ / | ____|| \\ | |\n"); printw(" | ' /  |  _|  |  \\| || ' /  |  _|  |  \\| |\n"); printw(" | . \\  | |___ | |\\  || . \\  | |___ | |\\  |\n"); printw(" |_|\\_\\ |_____||_| \\_||_|\\_\\ |_____||_| \\_|\n"); printw("                                          GAME\n\n");
    attroff(COLOR_PAIR(CP_CYAN) | A_BOLD);

    attron(COLOR_PAIR(CP_MAGENTA) | A_BOLD); printw("[ %s's SINGLEPLAYER CLEARS ]\n", users[current_user_idx].name); attroff(COLOR_PAIR(CP_MAGENTA) | A_BOLD);
    attron(COLOR_PAIR(CP_WHITE)); printw("  - Test Cases: 3x3: %d  |  5x5: %d\n", users[current_user_idx].stats[STAT_TEST_3x3], users[current_user_idx].stats[STAT_TEST_5x5]); printw("  - Random Gen: Easy: %d | Normal: %d | Hard: %d\n\n", users[current_user_idx].stats[STAT_RANDOM_EASY], users[current_user_idx].stats[STAT_RANDOM_NORMAL], users[current_user_idx].stats[STAT_RANDOM_HARD]); attroff(COLOR_PAIR(CP_WHITE));

    attron(COLOR_PAIR(CP_BLUE) | A_BOLD); printw(" [ MULTIPLAYER CLEARS ]\n"); attroff(COLOR_PAIR(CP_BLUE) | A_BOLD);
    attron(COLOR_PAIR(CP_WHITE)); printw("  - COOP Victories: %d    |  1v1 Wins: %d\n\n", users[current_user_idx].stats[STAT_MULTI_COOP], users[current_user_idx].stats[STAT_MULTI_1V1_WIN]); attroff(COLOR_PAIR(CP_WHITE));

    attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); printw(" ==================================================\n"); printw("             >>> TOP 5 FASTEST CLEARS <<<          \n"); printw(" ==================================================\n\n"); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD);

    const char* place_strings[] = {"1ST PLACE", "2ND PLACE", "3RD PLACE", "4TH PLACE", "5TH PLACE"};
    int count = 0;
    for (int i = 0; i < 5; i++) {
        if (users[current_user_idx].top_records[i].time_seconds > 0) {
            refresh(); napms(100);
            if (i == 0) { attron(COLOR_PAIR(CP_YELLOW) | A_BOLD | A_BLINK); printw("  [W] %s - %02d:%02d  (Size: %dx%d, %s)\n", place_strings[i], users[current_user_idx].top_records[i].time_seconds / 60, users[current_user_idx].top_records[i].time_seconds % 60, users[current_user_idx].top_records[i].size, users[current_user_idx].top_records[i].size, get_type_name(users[current_user_idx].top_records[i].type)); attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD | A_BLINK); }
            else { int color = (i == 1) ? CP_WHITE : (i == 2) ? CP_GREEN : CP_CYAN; attron(COLOR_PAIR(color) | A_BOLD); printw("      %s - %02d:%02d  (Size: %dx%d, %s)\n", place_strings[i], users[current_user_idx].top_records[i].time_seconds / 60, users[current_user_idx].top_records[i].time_seconds % 60, users[current_user_idx].top_records[i].size, users[current_user_idx].top_records[i].size, get_type_name(users[current_user_idx].top_records[i].type)); attroff(COLOR_PAIR(color) | A_BOLD); }
            count++;
        }
    }
    if (count == 0) { attron(COLOR_PAIR(CP_WHITE)); printw("  ( NO RECORDS YET. GO PLAY! )\n"); attroff(COLOR_PAIR(CP_WHITE)); }

    printw("\n"); attron(COLOR_PAIR(CP_CYAN)); printw(" ==================================================\n\n"); attroff(COLOR_PAIR(CP_CYAN));
    refresh(); napms(300); attron(COLOR_PAIR(CP_YELLOW) | A_BLINK); printw("           INSERT COIN... (Press any key)\n"); attroff(COLOR_PAIR(CP_YELLOW) | A_BLINK); refresh(); flushinp(); getch();
}

void sync_local_ladder_to_server(int sock) {
    if (sock < 0) return;
    FILE *f = fopen(LADDER_FILE, "rb");
    if (!f) return;
    NetPacket pkt = { .type = PKT_C2S_SYNC_LADDER_BATCH }; pkt.payload.ladder_batch.count = 0;
    LadderEntry entry;
    while(fread(&entry, sizeof(LadderEntry), 1, f) == 1) {
        pkt.payload.ladder_batch.entries[pkt.payload.ladder_batch.count++] = entry;
        if (pkt.payload.ladder_batch.count == 20) { network_send(sock, &pkt); pkt.payload.ladder_batch.count = 0; }
    }
    if (pkt.payload.ladder_batch.count > 0) network_send(sock, &pkt);
    fclose(f);
}

void record_ladder(LadderMode mode, int size, int difficulty, int score, const char* username) {
    FILE *f = fopen(LADDER_FILE, "ab");
    if (f) {
        LadderEntry entry;
        strncpy(entry.name, username, 31); entry.name[31] = '\0'; entry.mode = mode; entry.size = size; entry.difficulty = difficulty; entry.score = score;
        fwrite(&entry, sizeof(LadderEntry), 1, f); fclose(f);
        char *server_ip = network_discover_lan_server();
        if (server_ip != NULL) {
            int sock = network_connect(server_ip, DEFAULT_SERVER_PORT);
            if (sock >= 0) { NetPacket pkt = { .type = PKT_C2S_UPDATE_LADDER }; pkt.payload.ladder_entry = entry; network_send(sock, &pkt); network_close(sock); }
        }
    }
}

void display_ladder_board() {
    int c_mode = LADDER_STANDARD, c_size = 5, c_diff = 2, cursor = 0, is_online = 0, sock = -1;
    unsigned int c_date = get_today_seed(); 

    clear(); attron(COLOR_PAIR(CP_CYAN) | A_BOLD | A_BLINK); mvprintw(LINES/2, COLS/2 - 18, ">> SYNCING WITH GLOBAL DATABASE... <<"); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD | A_BLINK); refresh();

    char *server_ip = network_discover_lan_server();
    if (server_ip != NULL) { sock = network_connect(server_ip, DEFAULT_SERVER_PORT); if (sock >= 0) { is_online = 1; sync_local_ladder_to_server(sock); } }

    const char* modes[] = {"STANDARD RANDOM", "FOG OF WAR", "ENDLESS SURVIVAL", "DAILY CHALLENGE", "COOP MULTIPLAYER", "1V1 DUEL"};
    const char* diffs[] = {"EASY", "NORMAL", "HARD"};
    int filter_changed = 1; LadderEntry mixed[1100]; int m_count = 0;
    timeout(100);
    while(1) {
        if (filter_changed) {
            m_count = 0;
            FILE *f = fopen(LADDER_FILE, "rb");
            if (f) {
                LadderEntry entry;
                while(fread(&entry, sizeof(LadderEntry), 1, f) == 1) {
                    if (ladder_entry_matches_filter(&entry, c_mode, c_size, c_diff, c_date) && m_count < 1000) mixed[m_count++] = entry;
                }
                fclose(f);
            }

            if (is_online) {
                NetPacket req = { .type = PKT_C2S_GET_LADDER }; req.payload.ladder_req.mode = c_mode;
                if (c_mode == LADDER_DAILY) { req.payload.ladder_req.size = (int)c_date; req.payload.ladder_req.diff = 0; }
                else { req.payload.ladder_req.size = c_size; req.payload.ladder_req.diff = c_diff; }
                network_send(sock, &req);

                int wait_ms = 0;
                while (wait_ms < 50) {
                    NetPacket resp; int ret = network_receive(sock, &resp);
                    if (ret == 1 && resp.type == PKT_S2C_LADDER_DATA) {
                        for (int i=0; i < resp.payload.ladder_data.count; i++) {
                            int is_dup = 0;
                            for (int j=0; j < m_count; j++) {
                                if (strcmp(mixed[j].name, resp.payload.ladder_data.entries[i].name) == 0 && mixed[j].score == resp.payload.ladder_data.entries[i].score && mixed[j].mode == resp.payload.ladder_data.entries[i].mode && mixed[j].size == resp.payload.ladder_data.entries[i].size && mixed[j].difficulty == resp.payload.ladder_data.entries[i].difficulty) { is_dup = 1; break; }
                            }
                            if (!is_dup && m_count < 1100) mixed[m_count++] = resp.payload.ladder_data.entries[i];
                        }
                        break;
                    } else if (ret == -1) { is_online = 0; break; }
                    napms(10); wait_ms++;
                }
            }

            for (int i = 0; i < m_count - 1; i++) {
                for (int j = i + 1; j < m_count; j++) {
                    int swap = 0;
                    if (c_mode == LADDER_ENDLESS) {
                        if (mixed[j].score > mixed[i].score) swap = 1;
                    } else if (c_mode == LADDER_DAILY) {
                        if (mixed[j].difficulty > mixed[i].difficulty) swap = 1;
                        else if (mixed[j].difficulty == mixed[i].difficulty && mixed[j].score < mixed[i].score) swap = 1;
                    } else {
                        if (mixed[j].score < mixed[i].score) swap = 1;
                    }
                    if (swap) { LadderEntry temp = mixed[i]; mixed[i] = mixed[j]; mixed[j] = temp; }
                }
            }
            filter_changed = 0;
        }

        clear();
        attron(COLOR_PAIR(CP_CYAN) | A_BOLD); mvprintw(1, 2, "[ GLOBAL LADDER DATABASE ] //////////////////////////////////////////"); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD);
        if (is_online) { attron(COLOR_PAIR(CP_GREEN) | A_BOLD); mvprintw(1, 40, "[ ONLINE SYNC ACTIVE ]"); attroff(COLOR_PAIR(CP_GREEN) | A_BOLD); }
        else { attron(COLOR_PAIR(CP_WHITE) | A_DIM); mvprintw(1, 40, "[ LOCAL RECORDS ONLY ]"); attroff(COLOR_PAIR(CP_WHITE) | A_DIM); }

        for (int i=3; i<=16; i++) mvprintw(i, 34, "|"); mvprintw(3, 4, "[ FILTER PARAMETERS ]"); mvprintw(3, 37, "[ TOP 5 RANKINGS ]");
        mvprintw(6, 4, "%s MODE: %-18s", (cursor==0)?">":" ", modes[c_mode]);

        if (c_mode != LADDER_DAILY) {
            mvprintw(8, 4, "%s SIZE: %d x %d", (cursor==1)?">":" ", c_size, c_size);
        } else {
            mvprintw(8, 4, "%s DATE: < %u >", (cursor==1)?">":" ", c_date);
        }

        if (c_mode == LADDER_STANDARD || c_mode == LADDER_FOG || c_mode == LADDER_COOP || c_mode == LADDER_1V1) {
            mvprintw(10, 4, "%s DIFF: ", (cursor==2)?">":" ");
            int d_color = (c_diff == 1) ? CP_GREEN : (c_diff == 2) ? CP_YELLOW : CP_RED;
            attron(COLOR_PAIR(d_color) | A_BOLD); printw("%-8s", diffs[c_diff-1]); attroff(COLOR_PAIR(d_color) | A_BOLD);
        }
        else { attron(COLOR_PAIR(CP_WHITE) | A_DIM); mvprintw(10, 4, "  DIFF: (Locked)"); attroff(COLOR_PAIR(CP_WHITE) | A_DIM); }

        attron(COLOR_PAIR(CP_YELLOW)); mvprintw(14, 4, "[W/S] Navigate"); mvprintw(15, 4, "[A/D] Adjust Filter"); attroff(COLOR_PAIR(CP_YELLOW));

        if (m_count == 0) { attron(COLOR_PAIR(CP_RED) | A_BOLD); mvprintw(8, 45, "NO RECORDS FOUND."); attroff(COLOR_PAIR(CP_RED) | A_BOLD); }
        else {
            int display_count = (m_count > 5) ? 5 : m_count;
            for (int i = 0; i < display_count; i++) {
                int y_pos = 6 + (i * 2);
                if (i == 0) attron(COLOR_PAIR(CP_YELLOW) | A_BOLD); else attron(COLOR_PAIR(CP_WHITE) | A_BOLD);
                mvprintw(y_pos, 37, "#%d", i + 1); mvprintw(y_pos, 42, "%-12.12s", mixed[i].name);

                if (c_mode == LADDER_ENDLESS) mvprintw(y_pos, 58, "SURVIVED: %d", mixed[i].score);
                else if (c_mode == LADDER_DAILY) mvprintw(y_pos, 58, "STAGES: %d (TIME: %02d:%02d)", mixed[i].difficulty, mixed[i].score / 60, mixed[i].score % 60);
                else mvprintw(y_pos, 58, "TIME: %02d:%02d", mixed[i].score / 60, mixed[i].score % 60);

                if (i == 0) attroff(COLOR_PAIR(CP_YELLOW) | A_BOLD); else attroff(COLOR_PAIR(CP_WHITE) | A_BOLD);
            }
        }
        attron(COLOR_PAIR(CP_CYAN) | A_BOLD); mvprintw(18, 2, "////////////////////////////////////////////////// [Q] TO RETURN //"); attroff(COLOR_PAIR(CP_CYAN) | A_BOLD);
        refresh(); int ch = getch();
        if (ch == 'q' || ch == 'Q') break;
        if (ch == 'w' || ch == 'W' || ch == KEY_UP) { cursor = (cursor > 0) ? cursor - 1 : 2; }
        else if (ch == 's' || ch == 'S' || ch == KEY_DOWN) { cursor = (cursor < 2) ? cursor + 1 : 0; }
        else if (ch == 'a' || ch == 'A' || ch == KEY_LEFT) {
            if (cursor == 0) { c_mode = (c_mode > 0) ? c_mode - 1 : 5; filter_changed = 1; }
            else if (cursor == 1) {
                if (c_mode == LADDER_DAILY) { c_date = add_days_to_seed(c_date, -1); filter_changed = 1; }
                else { c_size = (c_size > 3) ? c_size - 1 : 9; filter_changed = 1; }
            }
            else if (cursor == 2 && c_mode != LADDER_ENDLESS && c_mode != LADDER_DAILY) { c_diff = (c_diff > 1) ? c_diff - 1 : 3; filter_changed = 1; }
        }
        else if (ch == 'd' || ch == 'D' || ch == KEY_RIGHT) {
            if (cursor == 0) { c_mode = (c_mode < 5) ? c_mode + 1 : 0; filter_changed = 1; }
            else if (cursor == 1) {
                if (c_mode == LADDER_DAILY) {
                    if (c_date < get_today_seed()) {
                        c_date = add_days_to_seed(c_date, 1);
                        filter_changed = 1;
                    }
                }
                else { c_size = (c_size < 9) ? c_size + 1 : 3; filter_changed = 1; }
            }
            else if (cursor == 2 && c_mode != LADDER_ENDLESS && c_mode != LADDER_DAILY) { c_diff = (c_diff < 3) ? c_diff + 1 : 1; filter_changed = 1; }
        }
    }
    timeout(-1); if (sock >= 0) network_close(sock);
}

void save_game_to_file(unsigned int seed, int size, int diff, int elapsed, int hints, int **puzzle, int **draft, StatType type) {
    FILE *f = fopen(LOCAL_SAVE_FILE, "wb");
    if (!f) return;
    LocalSave s = { .is_valid = 1, .seed = seed, .size = size, .diff = diff, .elapsed_time = elapsed, .hints_left = hints, .game_type = type };
    for(int i=0; i<size; i++) {
        for(int j=0; j<size; j++) {
            s.puzzle[i][j] = puzzle[i][j];
            s.draft_map[i][j] = draft[i][j];
        }
    }
    fwrite(&s, sizeof(LocalSave), 1, f);
    fclose(f);
}

int load_game_from_file(LocalSave *s) {
    FILE *f = fopen(LOCAL_SAVE_FILE, "rb");
    if (!f) return 0;
    size_t read_bytes = fread(s, sizeof(LocalSave), 1, f);
    fclose(f);
    return (read_bytes == 1 && s->is_valid);
}
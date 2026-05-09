#include "kenken.h"

int check(int size, int **puzzle, int num_cages, Cages *cages) {
    for (int i=0;i<num_cages;i++) {
        int target=0; char operator=cages[i].operator; int n=cages[i].n;
        switch (operator) {
            case '+':
                for (int idx=0; idx<n; idx++) target += puzzle[cages[i].coordinates[idx][0]][cages[i].coordinates[idx][1]];
                break;
            case '-': {
                int num1=puzzle[cages[i].coordinates[0][0]][cages[i].coordinates[0][1]];
                int num2=puzzle[cages[i].coordinates[1][0]][cages[i].coordinates[1][1]];
                target = num2>num1 ? num2-num1 : num1-num2;
            } break;
            case '*':
                target=1;
                for (int idx=0; idx<n; idx++) target *= puzzle[cages[i].coordinates[idx][0]][cages[i].coordinates[idx][1]];
                break;
            case '/': {
                int num1=puzzle[cages[i].coordinates[0][0]][cages[i].coordinates[0][1]];
                int num2=puzzle[cages[i].coordinates[1][0]][cages[i].coordinates[1][1]];
                int max=num1>num2?num1:num2; int min=num1+num2-max;
                if (min*cages[i].target!=max) return 0;
                target=cages[i].target;
            } break;
            default: target=puzzle[cages[i].coordinates[0][0]][cages[i].coordinates[0][1]];
        }
        if (target!=cages[i].target) return 0;
    }
    int frequency[size+1];
    for (int row=0;row<size;row++) {
        memset(frequency, 0, sizeof(frequency));
        for (int col=0;col<size;col++) frequency[puzzle[row][col]]++;
        for (int i=1;i<size+1;i++) if (frequency[i]!=1) return 0;
    }
    for (int col=0;col<size;col++) {
        memset(frequency, 0, sizeof(frequency));
        for (int row=0;row<size;row++) frequency[puzzle[row][col]]++;
        for (int i=1;i<size+1;i++) if (frequency[i]!=1) return 0;
    }
    return 1;
}

static int** create_coordinates(int n) {
    int **coords = (int**)malloc(n * sizeof(int*));
    for (int i = 0; i < n; i++) coords[i] = (int*)malloc(2 * sizeof(int));
    return coords;
}

int** create_puzzle(int size) {
    int **p = (int**)malloc(size * sizeof(int*));
    for(int i = 0; i < size; i++) p[i] = (int*)calloc(size, sizeof(int));
    return p;
}

static int is_safe(int **grid, int row, int col, int num, int size) {
    for (int x = 0; x < size; x++) { if (grid[row][x] == num) return 0; if (grid[x][col] == num) return 0; }
    return 1;
}

static int fill_grid(int **grid, int size) {
    int row = -1, col = -1, empty = 0;
    for (int i = 0; i < size; i++) {
        for (int j = 0; j < size; j++) { if (grid[i][j] == 0) { row = i; col = j; empty = 1; break; } }
        if (empty) break;
    }
    if (!empty) return 1;

    int *nums = (int*)malloc(size * sizeof(int));
    for(int i = 0; i < size; i++) nums[i] = i + 1;
    for(int i = size - 1; i > 0; i--) { int j = rand() % (i + 1); int temp = nums[i]; nums[i] = nums[j]; nums[j] = temp; }

    for (int i = 0; i < size; i++) {
        int num = nums[i];
        if (is_safe(grid, row, col, num, size)) {
            grid[row][col] = num;
            if (fill_grid(grid, size)) { free(nums); return 1; }
            grid[row][col] = 0;
        }
    }
    free(nums); return 0;
}

typedef struct { int r; int c; } Coord;

void generate_puzzle(int size, Difficulty diff, int ***puzzle_ptr, int ***solution_ptr, Cages **cages_ptr, int *num_cages) {
    int **solution = create_puzzle(size);
    fill_grid(solution, size);
    int max_cage_size = (diff == DIFFICULTY_EASY) ? 2 : (diff == DIFFICULTY_NORMAL ? 3 : 4);

    int **cage_map = create_puzzle(size);
    for (int i=0; i<size; i++) for (int j=0; j<size; j++) cage_map[i][j] = -1;

    int max_possible_cages = size * size;
    Coord **temp_cages = (Coord**)malloc(max_possible_cages * sizeof(Coord*));
    for(int i=0; i<max_possible_cages; i++) temp_cages[i] = (Coord*)malloc(max_cage_size * sizeof(Coord));
    int *temp_cage_sizes = (int*)calloc(max_possible_cages, sizeof(int));

    int cage_count = 0; int dirs[4][2] = {{0,1}, {1,0}, {0,-1}, {-1,0}};

    for (int r = 0; r < size; r++) {
        for (int c = 0; c < size; c++) {
            if (cage_map[r][c] == -1) {
                int target_size = (rand() % max_cage_size) + 1; int current_size = 0;
                temp_cages[cage_count][current_size].r = r; temp_cages[cage_count][current_size].c = c;
                cage_map[r][c] = cage_count; current_size++;
                int curr_r = r, curr_c = c;

                while (current_size < target_size) {
                    int added = 0; int start_dir = rand() % 4;
                    for (int d = 0; d < 4; d++) {
                        int dir_idx = (start_dir + d) % 4;
                        int nr = curr_r + dirs[dir_idx][0], nc = curr_c + dirs[dir_idx][1];
                        if (nr >= 0 && nr < size && nc >= 0 && nc < size && cage_map[nr][nc] == -1) {
                            temp_cages[cage_count][current_size].r = nr; temp_cages[cage_count][current_size].c = nc;
                            cage_map[nr][nc] = cage_count; curr_r = nr; curr_c = nc; current_size++; added = 1; break;
                        }
                    }
                    if (!added) break;
                }
                temp_cage_sizes[cage_count] = current_size; cage_count++;
            }
        }
    }

    *num_cages = cage_count;
    *cages_ptr = (Cages*)malloc(cage_count * sizeof(Cages));

    for (int i = 0; i < cage_count; i++) {
        Cages *cg = &((*cages_ptr)[i]);
        cg->n = temp_cage_sizes[i];
        cg->coordinates = create_coordinates(cg->n);
        for (int j = 0; j < cg->n; j++) { cg->coordinates[j][0] = temp_cages[i][j].r; cg->coordinates[j][1] = temp_cages[i][j].c; }

        if (cg->n == 1) { cg->operator = '.'; cg->target = solution[cg->coordinates[0][0]][cg->coordinates[0][1]]; } 
        else if (cg->n == 2) {
            int v1 = solution[cg->coordinates[0][0]][cg->coordinates[0][1]];
            int v2 = solution[cg->coordinates[1][0]][cg->coordinates[1][1]];
            int max_v = v1 > v2 ? v1 : v2; int min_v = v1 < v2 ? v1 : v2;
            char available_ops[4] = {'+', '-', '*', '/'};
            int op_count = (min_v != 0 && max_v % min_v == 0) ? 4 : 3;
            char op = available_ops[rand() % op_count]; cg->operator = op;
            if (op == '+') cg->target = v1 + v2; else if (op == '-') cg->target = max_v - min_v;
            else if (op == '*') cg->target = v1 * v2; else if (op == '/') cg->target = max_v / min_v;
        } else {
            char ops[2] = {'+', '*'}; char op = ops[rand() % 2];
            cg->operator = op; cg->target = (op == '+') ? 0 : 1;
            for (int j = 0; j < cg->n; j++) {
                int v = solution[cg->coordinates[j][0]][cg->coordinates[j][1]];
                if (op == '+') cg->target += v; else cg->target *= v;
            }
        }
    }
    for(int i=0; i<size; i++) free(cage_map[i]); free(cage_map);
    for(int i=0; i<max_possible_cages; i++) free(temp_cages[i]); free(temp_cages);
    free(temp_cage_sizes);
    *solution_ptr = solution; *puzzle_ptr = create_puzzle(size);
}